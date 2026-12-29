"""M34: линейные карты веточки и нормали с шероховатостью в альфе."""
import math
import random
import struct
import zlib
from pathlib import Path

random.seed(1601)
size = 512
pixels = bytearray([155, 155, 155, 0]) * size**2
detail = bytearray([128, 128, 255, 215]) * size**2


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
            if leaf:
                width *= 1 + .055*math.sin(82*t)
            if abs(side) <= width:
                vein = abs(side) < .85 or (t*7-abs(side)*.09) % 1 < .08
                shade = tone + (15 if side > 0 else -12) + (24 if vein else 0)
                k = 4*(j*size+i)
                pixels[k:k+4] = bytes([min(255, shade)]*3 + [255])
                slope = .32*side/radius + (.12 if side > 0 else -.12)
                nx, ny = slope*dy+.15*t*dx, -slope*dx+.15*t*dy
                detail[k:k+4] = bytes([round(128+127*nx), round(128+127*ny),
                                       round(128+127*math.sqrt(1-nx*nx-ny*ny)),
                                       224 if vein else 204+int(16*t)])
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


# Продолжаем цвет за контур без изменения покрытия при генерации mip.
from collections import deque
queue = deque(i for i, a in enumerate(pixels[3::4]) if a)
seen = pixels[3::4]
while queue:
    i = queue.popleft()
    for j in (i-size, i+size, i-1, i+1):
        if 0 <= j < size*size and not seen[j] and abs(i%size-j%size) <= 1:
            pixels[4*j:4*j+3] = pixels[4*i:4*i+3]
            seen[j] = 1
            queue.append(j)


def save(name, data):
    raw = b''.join(b'\0'+data[i:i+4*size] for i in range(0, len(data), 4*size))
    target = Path(__file__).resolve().parents[1] / 'assets/city/vegetation' / name
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', size, size, 8, 6, 0, 0, 0))
                       + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))


save("sprig.png", pixels)
save("sprig-detail.png", detail)
