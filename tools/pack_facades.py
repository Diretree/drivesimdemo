"""После generate_facades.py: python tools/pack_facades.py путь/к/texconv.exe."""
import os
import subprocess
import sys
from pathlib import Path
import cv2
import numpy as np
from PIL import Image
from generate_facades import PROMPTS

TEMP = Path(os.environ['TEMP']) / 'opencode'
OUT = Path(__file__).resolve().parents[1] / 'assets/city/materials/facades'
OUT.mkdir(parents=True, exist_ok=True)
COLORS = [(197, 191, 176), (198, 194, 180), (208, 161, 96), (190, 182, 165), (102, 102, 99)]


def periodic(a):
    # Переносим стык в центр, замещаем его полосой исходной карты.
    for axis in (0, 1):
        t = np.linspace(-1, 1, len(a), dtype=np.float32)
        mask = np.clip(2 - 9 * abs(t), 0, 1)
        mask = mask * mask * (3 - 2 * mask)
        mask = mask.reshape((-1, 1, 1) if axis == 0 else (1, -1, 1))
        a = np.roll(a, len(a)//2, axis) * (1-mask) + a * mask
    return a


def pack(name, kind, pixels, fmt):
    src = TEMP / f'facade_{name}_{kind}.png'
    Image.fromarray(np.clip(pixels, 0, 255).astype('uint8')).save(src)
    subprocess.run([sys.argv[1], '-nologo', '-y', '-dx10', '-l', '-m', '0', '-f', fmt,
                    *(['-srgb'] if kind == 'albedo' else []), '-o', OUT, src], check=True)
    file = OUT / (src.stem + '.dds')
    header = np.fromfile(file, dtype='<u4', count=37)
    assert tuple(header[[3, 4, 7, 32]]) == (2048, 2048, 12, {'albedo':99, 'normal':83, 'arm':98}[kind])
    assert file.stat().st_size == 148 + sum(max(1, 512 >> j)**2 * 16 for j in range(12))


for i, name in enumerate(PROMPTS):
    rng = np.random.default_rng(954 + i)
    brick = name.startswith('brick')
    grid = np.load(TEMP / (name + '.npy'))[[0, 2, 2, 2, 1][i]].astype('f')
    # Галерея MatFuse: сверху diffuse и roughness, снизу normal и specular.
    sample = periodic(np.dstack((grid[:512, :512, :3], grid[:512, 512:, 0], grid[512:, :512, :2])))
    # Периодическая интерполяция с полями для бикубического фильтра.
    tile = np.dstack([cv2.resize(np.pad(channel, 2, mode='wrap'), (1032, 1032),
                                 interpolation=cv2.INTER_CUBIC)[4:-4, 4:-4]
                      for channel in cv2.split(sample)])
    maps = np.tile(tile, (2, 2, 1))
    color = maps[:, :, :3]
    color += np.array(COLORS[i]) - np.median(color, axis=(0, 1))
    rough = maps[:, :, 3]
    rough += 200 - rough.mean()
    normal = (maps[:, :, 4:] - 127.5) / 127.5
    normal[:, :, 1] *= -1  # OpenGL -> DirectX, V направлена вниз
    normal -= normal.mean(axis=(0, 1))
    grain = rng.standard_normal(rough.shape, dtype=np.float32)
    macro = cv2.resize(rng.standard_normal((18, 18), dtype=np.float32), rough.shape,
                       interpolation=cv2.INTER_CUBIC)
    macro = periodic(macro[:, :, None])[:, :, 0]
    color += (macro * 4 + grain * (6 if i == 0 else 3))[:, :, None]
    rough += grain * 4 + macro * 3
    # Рельеф раствора и пор: локальные впадины темнее, градиент усиливает нормаль.
    height = color.mean(axis=2)
    height = (height - height.mean()) / max(height.std(), 1)
    cavity = np.zeros_like(height)
    for radius in (3, 12, 32):
        avg = cv2.blur(np.pad(height, radius, mode='wrap'), (2*radius+1,)*2)
        cavity += np.maximum(avg[radius:-radius, radius:-radius] - height, 0)
    for channel, axis in enumerate((1, 0)):
        normal[:, :, channel] += (np.roll(height, 1, axis) - np.roll(height, -1, axis)) * 0.045
    normal /= np.sqrt(1 + (normal**2).sum(axis=2, keepdims=True))
    pack(name, 'albedo', color, 'BC7_UNORM_SRGB')
    pack(name, 'normal', np.dstack((127.5 + 127.5*normal, np.full_like(height, 255))), 'BC5_UNORM')
    pack(name, 'arm', np.dstack((np.maximum(150, 255 - 9*cavity), np.clip(rough, 130, 244),
                                 np.zeros_like(height))), 'BC7_UNORM')
