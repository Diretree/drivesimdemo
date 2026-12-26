"""Проверка теней на GPU в стартовой сцене M5. Нужны Windows и Python 3."""

import ctypes
from ctypes import wintypes
import math
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import time


def Capture(directory, *args):
    """Запускаем копию приложения, чтобы не менять рабочие frame.raw и dsim.log."""
    frame = directory / "frame.raw"
    frame.unlink(missing_ok=True)
    user = ctypes.WinDLL("user32")
    user.FindWindowW.restype = wintypes.HWND
    user.FindWindowW.argtypes = [wintypes.LPCWSTR, wintypes.LPCWSTR]
    user.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
    user.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
    if user.FindWindowW("dsim.WindowClass", None):
        raise RuntimeError("Закройте окно dsim перед запуском проверки")

    with subprocess.Popen([directory / "dsim.exe", "--screenshot", *args], cwd=directory,
                          stdout=subprocess.DEVNULL) as process:
        try:
            deadline = time.monotonic() + 15
            while time.monotonic() < deadline and process.poll() is None:
                try:
                    data = frame.read_bytes()
                except (FileNotFoundError, PermissionError):
                    data = b""
                if len(data) >= 16:
                    magic, width, height, pitch = struct.unpack_from("<4sIII", data)
                    if magic == b"SRAW" and len(data) == 16 + pitch * height:
                        break
                time.sleep(0.05)
            else:
                raise RuntimeError(f"Не удалось получить GPU-кадр: {args}")

            hwnd = user.FindWindowW("dsim.WindowClass", None)
            pid = wintypes.DWORD()
            user.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
            if pid.value != process.pid or not user.PostMessageW(hwnd, 0x10, 0, 0):  # WM_CLOSE
                raise RuntimeError("Не удалось закрыть тестовое окно")
            if process.wait(timeout=10) != 0:
                raise RuntimeError("Ошибка завершения dsim")
            return width, height, b"".join(
                data[16 + y * pitch:16 + y * pitch + 4 * width] for y in range(height))
        finally:
            if process.poll() is None:
                process.terminate()


def CheckGround(directory):
    width, height, normals = Capture(directory, "--normals")
    # Пересечение луча из центра пикселя с плоскостью Y=0. Параметры стартовой
    # орбитальной камеры: высота цели 1, дистанция 10, наклон 0,35, FOV 60°.
    sine, cosine = math.sin(0.35), math.cos(0.35)
    focal = height / (2 * math.tan(1.0472 / 2))
    for model in [(), ("--blinn-phong",)]:
        w, h, lit = Capture(directory, *model, "--no-shadows")
        sw, sh, shaded = Capture(directory, *model)
        if (w, h) != (width, height) or (sw, sh) != (width, height):
            raise RuntimeError("Размер кадра изменился между запусками")
        counts = [0, 0, 0]
        for y in range(height):
            down = sine - cosine * (height / 2 - y - 0.5) / focal
            if down <= 0:
                continue
            depth = (1 + 10 * sine) / down
            # Вне участков смешивания каждый диапазон проверяем независимо.
            if depth < 10.8:
                layer = 0
            elif 12 < depth < 32.4:
                layer = 1
            elif 36 < depth < 97.2:
                layer = 2
            else:
                continue
            for i in range(y * width * 4, (y + 1) * width * 4, 4):
                # F2: нормаль вверх. Порог в 10 градаций исключает шум округления.
                if (normals[i + 1] == 255 and abs(normals[i] - 128) <= 1
                        and abs(normals[i + 2] - 128) <= 1 and lit[i] - shaded[i] > 10):
                    counts[layer] += 1
        print("Blinn-Phong" if model else "PBR", counts)
        # Отдельные пиксели у силуэтов не считаем доказательством работы слоя.
        if min(counts) < 10:
            raise RuntimeError("На одном из расстояний пропали тени")
        # Внизу кадра есть открытый участок земли перед всеми объектами.
        start = (height - height // 20) * width * 4
        if any(abs(a - b) > 1 for a, b in zip(lit[start:], shaded[start:])):
            raise RuntimeError("Изменился цвет контрольной полосы перед объектами")


if __name__ == "__main__":
    source = Path(sys.argv[1] if len(sys.argv) > 1 else "build/Debug")
    with tempfile.TemporaryDirectory(prefix="dsim-shadows-") as temp:
        target = Path(temp)
        shutil.copy2(source / "dsim.exe", target)
        # Геометрия и границы каскадов в CheckGround относятся к демо-сцене
        # M5. В тестовой копии пропускаем городской блок, чтобы загрузилась она.
        shutil.copytree(source / "assets", target / "assets", ignore=shutil.ignore_patterns("block.json"))
        shutil.copytree(source / "shaders", target / "shaders")
        CheckGround(target)
