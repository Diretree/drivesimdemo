"""GPU-проверка дрожания тени фонаря; запуск вручную, не входит в CTest."""

from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile


WIDTH, HEIGHT = 2560, 1440
FRAME_COUNT = 13
# Тень фонаря перед машиной в контрольном положении на бульваре.
X0, X1, Y0, Y1 = 900, 1050, 580, 615


def Capture(directory, stabilized):
    flags = [
        "--screenshot", "--shadow-series", "--capture-1440", "--sber",
        "--shadow-reference=150", "--sun-hour=13.5",
    ]
    if not stabilized:
        flags.append("--no-stabilize-shadows")
    subprocess.run([str(directory / "dsim.exe"), *flags], cwd=directory,
                   check=True, timeout=120, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)
    frames = []
    for i in range(FRAME_COUNT):
        data = (directory / f"shadow-frame-{i:02}.raw").read_bytes()
        magic, width, height, pitch = struct.unpack_from("<4sIII", data)
        if magic != b"SRAW" or (width, height) != (WIDTH, HEIGHT):
            raise RuntimeError("Неверный формат или размер кадра")
        if len(data) != 16 + pitch * height:
            raise RuntimeError("Неполный кадр")
        # Красный канал достаточен для оценки скачков освещения одной сцены.
        frames.append(bytes(data[16 + y*pitch + 4*x]
                            for y in range(Y0, Y1) for x in range(X0, X1)))
    return frames


def SecondDifference(frames):
    total = sum(abs(a - 2*b + c)
                for before, current, after in zip(frames, frames[1:], frames[2:])
                for a, b, c in zip(before, current, after))
    return total / ((FRAME_COUNT - 2) * len(frames[0]))


if __name__ == "__main__":
    source = Path(sys.argv[1] if len(sys.argv) > 1 else "build/Release").resolve()
    approvedTemp = Path.home() / "AppData" / "Local" / "Temp" / "opencode"
    tempDir = str(approvedTemp) if approvedTemp.is_dir() else None
    with tempfile.TemporaryDirectory(prefix="dsim-shadow-stability-", dir=tempDir) as temp:
        target = Path(temp)
        shutil.copy2(source / "dsim.exe", target)
        shutil.copytree(source / "assets", target / "assets")
        shutil.copytree(source / "shaders", target / "shaders")
        without = Capture(target, False)
        withHistory = Capture(target, True)
        original, stable = SecondDifference(without), SecondDifference(withHistory)
        # Отдельно проверяем худший скачок во времени по всему участку.
        def Peak(frames):
            return max(sum(abs(a - 2*b + c) for a, b, c in zip(prev, cur, nxt)) / len(cur)
                       for prev, cur, nxt in zip(frames, frames[1:], frames[2:]))
        peak, filteredPeak = Peak(without), Peak(withHistory)
        print(f"Пиковая вторая разность без/со стабилизацией {peak:.4f}/{filteredPeak:.4f}")
        first = sum(abs(a-b) for a, b in zip(without[0], withHistory[0])) / len(without[0])
        print(f"Тень фонаря: вторая разность без/со стабилизацией {original:.4f}/{stable:.4f}")
        print(f"Средняя разница первого кадра: {first:.4f}")
        if original < 0.2:
            raise RuntimeError("Контрольный участок не содержит ожидаемого мерцания")
        if stable >= original * 0.6 or filteredPeak > peak or first > 1:
            raise RuntimeError("Стабилизация не прошла контрольный сценарий")
