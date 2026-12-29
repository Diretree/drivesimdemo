"""M34: blender -b -P tools/generate_trees.py или python tools/generate_trees.py."""
from math import cos, sin, pi, sqrt, hypot
from pathlib import Path
from random import Random
from struct import pack

try:
    import bpy
except ImportError:
    bpy = None

ROOT = Path(__file__).resolve().parents[1] / "assets/city/vegetation"
UP = (0, 1, 0)


def add(a, b, scale=1):
    return tuple(x + y*scale for x, y in zip(a, b))


def cross(a, b):
    x, y, z = a
    u, v, w = b
    return y*w-z*v, z*u-x*w, x*v-y*u


def unit(a):
    length = sqrt(sum(x*x for x in a))
    return tuple(x/length for x in a)


def radial(angle):
    return cos(angle), 0, sin(angle)


def byte(x):
    return round(255*min(1, max(0, x)))


class Mesh:
    def __init__(self):
        self.vertices = []
        self.faces = []

    def quad(self, a, b, c, d):
        self.faces.extend([(a, b, c), (c, b, d)])

    def tube(self, path, sides, phase):
        for i, (p, radius) in enumerate(path):
            axis = unit(add(path[min(i+1, len(path)-1)][0], path[max(i-1, 0)][0], -1))
            right = unit(cross(axis, (0, 0, 1)))
            front = cross(axis, right)
            for j in range(sides+1):
                angle = 2*pi*j/sides
                n = add(tuple(x*cos(angle) for x in right), front, sin(angle))
                k = len(self.vertices)
                self.vertices.append((add(p, n, radius), n, (j/sides, i), phase, 0))
                if i and j:
                    self.quad(k-sides-2, k-sides-1, k-1, k)

    def card(self, base, direction, length, roll, phase, center):
        side = unit(cross(direction, UP))
        normal = cross(direction, side)
        side = add(tuple(x*cos(roll) for x in side), normal, sin(roll))
        for v in (0, .5, 1):
            p = add(add(base, direction, length*v), UP, -.22*length*v*v)
            for u in (0, 1):
                q = add(p, side, (u-.5)*length*.86)
                n = unit(add(unit(add(q, center, -1)), UP, .42))
                self.vertices.append((q, n, (u, v), phase, v))
            k = len(self.vertices)
            if v:
                self.quad(k-4, k-3, k-2, k-1)

    def save(self, name, height, spread):
        data = bytearray(pack("<4sIII", b"DSM1", 1, len(self.vertices), len(self.faces)*3))
        colors = []
        for p, n, (u, v), phase, flutter in self.vertices:
            h = max(0, p[1]/height)
            ao = min(1, .42 + .33*h + .38*hypot(p[0], p[2])/spread)
            colors.append((phase, flutter, ao, h**1.6))
            r, g, b, a = map(byte, colors[-1])
            # Два целых по 24 бита точно представимы в float32. Отрицательный U — метка.
            x = -(1 + byte(u) + 256*r + 65536*g)
            y = byte(v/32 if name.endswith("wood") else v) + 256*b + 65536*a
            data.extend(pack("<8f", *p, *n, x, y))
        for face in self.faces:
            data.extend(pack("<3I", *face))
        (ROOT / (name+".dsmesh")).write_bytes(data)
        if bpy:
            mesh = bpy.data.meshes.new(name)
            mesh.from_pydata([(x, -z, y) for (x, y, z), *_ in self.vertices], [], self.faces)
            mesh.update()
            uv = mesh.uv_layers.new()
            for loop in mesh.loops:
                u, v = self.vertices[loop.vertex_index][2]
                uv.data[loop.index].uv = (u, 1-v)
            attr = mesh.color_attributes.new(name="Wind", type="FLOAT_COLOR", domain="POINT")
            for item, rgba in zip(attr.data, colors):
                item.color = rgba
            mesh.normals_split_custom_set_from_vertices([(x, -z, y) for _, (x, y, z), *_ in self.vertices])
            bpy.context.collection.objects.link(bpy.data.objects.new(name, mesh))


def tree(birch, variant, far):
    wood, leaves = Mesh(), Mesh()
    height, radius = (18, .17) if birch else (25, .45)
    spread = (4.1 if birch else 2.45) * (.88 + .12*variant)
    seed = 3400 + 10*birch + variant
    rng = Random(seed)

    def axis(y):
        t = max(0, (y-.8)/height)
        root = min(1, y/.8)
        sway = (.85 if birch else .32)*t
        return ((.05 if birch else 0)*root + sway*sin(7*t+variant), y,
                (.06 if birch else -.02)*root + sway*cos(5*t+variant))

    wood.tube([(axis(y), radius*max(.04, 1-max(0, y-.8)/height))
               for y in [0, .8]+[height*i/16 for i in range(1, 17)]], 6 if far else 10, 0)
    for i in range(48):
        t = (i+rng.random())/48
        y = height*(.16+.78*t)
        angle = i*2.39996 + rng.uniform(-.32, .32)
        phase = rng.random()
        reach = spread*rng.uniform(.72, 1.07)*(1-t**(2.6 if birch else 1.6))**.61
        rise = min(height-y, rng.uniform(1.7, 3.2) if birch else rng.uniform(3, 5))
        start = axis(y)
        mid = add(add(start, radial(angle), reach*.54), UP, rise*.6)
        tip = add(add(start, radial(angle+.15), reach), UP, rise)
        wood.tube([(start, radius*.31), (mid, .042), (tip, .012)], 3 if far else 5, phase)
        for j in range(4):
            root = add(mid, add(tip, mid, -1), j/3)
            a = angle + (-1)**j*rng.uniform(.48, 1.35)
            end = add(add(root, radial(a), reach*.39), UP, rng.uniform(-.95, .35) if birch else .65)
            wood.tube([(root, .029), (end, .009)], 3, phase)
            cards = Random(seed*1000+i*4+j)
            for k in range(2 if far else 7):
                base = add(root, add(end, root, -1), (1, .45, .2, .65, .85, .35, 1)[k])
                direction = unit(add(radial(a+cards.uniform(-1.65, 1.65)), UP,
                                     cards.uniform(-2, .6) if birch else cards.uniform(.25, 2.6)))
                length = cards.uniform(1.1, 1.85)*(1.46 if far else 1)
                leaves.card(base, direction, length, cards.uniform(-pi, pi), phase, mid)
    top = max(p[1] for mesh in (wood, leaves) for p, *_ in mesh.vertices)
    name = ("birch" if birch else "poplar")+f"-{variant}-lod{2 if far else 1}"
    wood.save(name+"-wood", top, spread)
    leaves.save(name+"-leaves", top, spread)
    print(name, len(wood.faces)+len(leaves.faces))


if __name__ == "__main__":
    ROOT.mkdir(parents=True, exist_ok=True)
    for species in (False, True):
        for index in range(3):
            for lod2 in (False, True):
                tree(species, index, lod2)
