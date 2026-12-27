"""Маска ветки для M16. R — яркость, A — покрытие, без сторонних библиотек."""
import math
import random
import struct
import zlib
from pathlib import Path

random.seed(1601)
size = 512
pixels = bytearray([155, 155, 155, 0]) * size**2


def stroke(x, y, angle, length, radius, leaf=False):
    dx, dy = math.sin(angle), math.cos(angle)
    a, b = x + length * dx, y + length * dy
    tone = random.randint(118, 236) if leaf else 76
    for j in range(max(0, int(min(y, b)-radius)), min(size, int(max(y, b)+radius+1))):
        for i in range(max(0, int(min(x, a)-radius)), min(size, int(max(x, a)+radius+1))):
            t = ((i-x)*dx + (j-y)*dy) / length
            if not 0 <= t <= 1:
                continue
            side = (i-x)*dy - (j-y)*dx
            width = radius * (math.sin(math.pi*t**0.72)**0.78 if leaf else 1-0.65*t)
            if abs(side) <= width:
                shade = tone + (15 if side > 0 else -12) + (24 if abs(side) < 0.8 else 0)
                k = 4*(j*size+i)
                pixels[k:k+4] = bytes([min(255, shade)]*3 + [255])
    return a, b


stroke(256, 0, 0, 457, 5)
for row in range(13):
    angle = (-1)**row * random.uniform(0.78, 1.24)
    y = 44 + row*32
    length = min(198, 480-y) * random.uniform(0.82, 1)
    stroke(256, y, angle, length, 2.8)
    for n in range(9):
        t = length * (0.08 + n*0.11)
        direction = angle + (-1)**n * random.uniform(0.62, 1.45)
        stroke(256+t*math.sin(angle), y+t*math.cos(angle), direction,
               random.uniform(34, 58), random.uniform(10, 17), True)
stroke(256, 440, 0.12, 65, 20, True)


def chunk(tag, data):
    return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag+data))


raw = b''.join(b'\0'+pixels[i:i+4*size] for i in range(0, len(pixels), 4*size))
target = Path(__file__).resolve().parents[1] / 'assets/city/vegetation/sprig.png'
target.parent.mkdir(exist_ok=True)
target.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', size, size, 8, 6, 0, 0, 0))
                   + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))
