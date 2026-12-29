"""M11.7. Blender 4.5: -b Vesta.blend -P finish_joints.py -- результат.blend"""
import math
import sys
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree


car = bpy.data.collections['Vesta SW Cross NG']
body = bpy.data.objects['body']
mirrors = bpy.data.objects['mirrors']
front = car.children['05 Grille and optics']
rear = car.children['06 Rear optics']
assert not body.get('joints_117'), 'Нужна исходная модель M11.6'
axle = car['wheelbase_mm'] / 2000
hub = bpy.data.objects['Wheel_FR'].location.z


def objects(layer, prefixes):
    return [o for o in layer.objects if o.name.startswith(prefixes)]


def bounds():
    graph = bpy.context.evaluated_depsgraph_get()
    points = np.array([o.matrix_world @ v.co for layer in car.children
                       if not layer.name.startswith('08 Wheel') for o in layer.objects
                       if o.type == 'MESH' for v in o.evaluated_get(graph).data.vertices])
    return np.array([points.min(axis=0), points.max(axis=0)])


def tree(parts):
    vertices, faces = [], []
    for o in parts:
        start = len(vertices)
        vertices.extend(o.matrix_world @ v.co for v in o.data.vertices)
        faces.extend([start+i for i in f.vertices] for f in o.data.polygons)
    return BVHTree.FromPolygons(vertices, faces)


def depth(surface, x, z, sign):
    p = surface.ray_cast((x, sign*3, z), (0, -sign, 0))[0]
    return sign*p.y if p else 0


def ease(t):
    t = min(1., max(0., t))
    return t*t*(3-2*t)


def smooth(o):
    for f in o.data.polygons:
        f.use_smooth = True
    o.data.update()
    o.modifiers.new('Weighted Normal', 'WEIGHTED_NORMAL').keep_sharp = True


def arches():
    bm = bmesh.new()
    bm.from_mesh(body.data)
    slots = body.data.materials
    black, paint = slots.find('Cladding'), slots.find('Pearl')
    rubber, seal = slots.find('Rubber'), slots.find('Seal')
    roof = slots.find('Obsidian')
    # Полоски старых швов GLB пересекают молдинг и дублируют стык крыла.
    for f in bm.faces:
        x, y, z = f.calc_center_median()
        if (f.material_index == paint and z > 1.35
                and all(abs(v.co.x) < .57 for v in f.verts)):
            f.material_index = roof
        if y < -2 and z < .48 and slots[f.material_index].name in ('Ruby', 'Chrome', 'Satin'):
            f.material_index = black
        if y < -1.97 and .58 < abs(x) < .79 and .30 < z < .5:
            f.material_index = paint
        if abs(x) < .78 or f.material_index not in (rubber, seal):
            continue
        if -1.96 < y < -1.52 and .66 < z < .85 and abs(f.normal.x) > .85:
            f.material_index = paint
        if .57 < z < .67 and .37 < math.hypot(abs(y)-axle, z-hub) < .414 and abs(f.normal.x) > .8:
            f.material_index = black

    # Три контура: внутренняя кромка, гребень фаски и стык с краской.
    # Делим общие рёбра один раз, интерполируя угол и радиус вместо хорды.
    angle = bm.verts.layers.float.new('theta')
    radius = bm.verts.layers.float.new('radius')
    ring = []
    for v in bm.verts:
        x, y, z = v.co
        d = abs(y)-axle
        r = math.hypot(d, z-hub)
        mats = {f.material_index for f in v.link_faces}
        if abs(x) < .79 or z < .28 or not .35 < r < .43 or black not in mats:
            continue
        target = .416 if paint in mats else (.374 if r < .39 else .410)
        v[angle] = math.atan2(d, z-hub)
        v[radius] = r + (target-r)*ease((z-.31)/.24)
        ring.append(v)
    bmesh.ops.remove_doubles(bm, verts=ring, dist=.00005)
    arcs = [e for e in bm.edges if all(v[radius] > 0 for v in e.verts)
            and abs(e.verts[0][angle]-e.verts[1][angle]) > .09]
    bmesh.ops.subdivide_edges(bm, edges=arcs, cuts=3, use_grid_fill=True)
    for v in bm.verts:
        if v[radius] > .34:
            v.co.y = math.copysign(axle + v[radius]*math.sin(v[angle]), v.co.y)
            v.co.z = hub + v[radius]*math.cos(v[angle])
    bm.normal_update()
    # Сглаживаем только окрашенные панели капота между заводскими сгибами.
    hood = [e for e in bm.edges if e.is_manifold and
            all(v.co.y > 1.08 and v.co.z > .79 and abs(v.co.x) < .78 for v in e.verts)
            and all(f.material_index == paint for f in e.link_faces)
            and e.calc_face_angle() < math.radians(22)]
    bmesh.ops.subdivide_edges(bm, edges=hood, cuts=1, smooth=.12, use_grid_fill=True)
    bm.normal_update()
    # Фаска только на границе подкрылка, без скругления дверных швов.
    lip = [e for e in bm.edges if all(.35 < v[radius] < .39 for v in e.verts)
           and {f.material_index for f in e.link_faces} == {black, rubber}]
    if lip:
        bmesh.ops.bevel(bm, geom=lip, offset=.0015, segments=2, clamp_overlap=True)
    bm.verts.layers.float.remove(angle)
    bm.verts.layers.float.remove(radius)
    bm.normal_update()
    for e in bm.edges:
        x, y, z = e.verts[0].co
        if abs(x) > .78 and abs(abs(y)-axle) < .65 and .28 < z < .85:
            e.smooth = e.calc_face_angle(math.pi) < math.radians(42)
    bm.to_mesh(body.data)
    bm.free()
    body.data.update()
    for o in objects(front, 'Skid plate'):
        for v in o.data.vertices:
            p = v.co
            t = ease((abs(p.x)-.65)/.147)
            p.z += t*(.28-p.z)*.45
            p.y -= t*.012
        o.data.update()


def mirror_mounts():
    for v in mirrors.data.vertices:
        x = v.co.x
        v.co.x -= math.copysign(.010*ease((.82-abs(x))/.05), x)
    bevel = mirrors.modifiers.new('Фаска корпуса', 'BEVEL')
    bevel.width = .002
    bevel.segments = 3
    bevel.angle_limit = math.radians(32)
    mirrors.modifiers.move(len(mirrors.modifiers)-1, 0)
    limits = {s: max(s*v.co.x for v in mirrors.data.vertices) for s in (-1, 1)}
    # Фаска отступает от края: контролируем именно экспортируемую ширину.
    for _ in range(4):
        shell = mirrors.evaluated_get(bpy.context.evaluated_depsgraph_get())
        delta = {s: limit - max(s*v.co.x for v in shell.data.vertices)
                 for s, limit in limits.items()}
        if max(map(abs, delta.values())) < 1e-7:
            break
        for v in mirrors.data.vertices:
            if abs(v.co.x) > .91:
                v.co.x += delta[1] if v.co.x > 0 else -delta[-1]
        mirrors.data.update()


def spline(points, count):
    """Кубическая интерполяция по длине хорды с общими касательными."""
    data = np.asarray(points, dtype=float)
    t = np.r_[0, np.cumsum(np.linalg.norm(np.diff(data, axis=0), axis=1))]
    d = np.gradient(data, t, axis=0)
    u = np.linspace(0, t[-1], count)
    i = np.clip(np.searchsorted(t, u)-1, 0, len(t)-2)
    h = (t[i+1]-t[i])[:, None]
    a = (u-t[i])[:, None]/h
    return ((1-a)**2*((1+2*a)*data[i] + a*h*d[i]) +
            a*a*((3-2*a)*data[i+1] - (1-a)*h*d[i+1]))


def fascia():
    # Нижний край фары NG и граница окрашенной вставки эталонного бампера.
    lamp = bpy.data.objects['Headlamp gasket'].data
    edge = sorted((abs(v.co.x), v.co.z) for v in list(lamp.vertices)[:73])
    lower = lambda x: float(np.interp(x, *zip(*edge)))
    seam = [(abs(v.co.x), v.co.z) for v in body.data.vertices
            if .35 < abs(v.co.x) < .4 and v.co.y > 2.13 and .47 < v.co.z < .55]
    waist = min(seam)[1]
    # Переносим верх ниши ПТФ вниз к линии GLB. Все части перемещаются вместе.
    for o in objects(front, ('Fog ', 'Parking sensor')):
        for v in o.data.vertices:
            p = v.co
            t = ease((p.z-.36)/.2)
            p.z -= .042*t
            p.y += .009*t
        o.data.update()
    for o in objects(front, 'Fender joint'):
        bpy.data.objects.remove(o, do_unlink=True)

    # Убираем старую окантовку противотуманных фар под новой вставкой.
    bm = bmesh.new()
    bm.from_mesh(body.data)
    for sign in (-1, 1):
        def inset(f):
            x, y, z = f.calc_center_median()
            return y > 1.80 and .42 < sign*x < .79 and .31 < z < .56

        # Грань разделяем по диагонали вставки: окраска не зависит от
        # того, в какой из треугольников GLB попал центр полигона.
        faces = [f for f in bm.faces if inset(f)]
        edges = {e for f in faces for e in f.edges}
        bmesh.ops.bisect_plane(bm, geom=[*edges, *faces], dist=1.e-6,
                               plane_co=(sign*.42, 0, .454), plane_no=(-sign*.43, 0, 1))
        for f in bm.faces:
            if inset(f):
                x, _, z = f.calc_center_median()
                material = 'Cladding' if z < min(.51, .454+(abs(x)-.42)*.43) else 'Pearl'
                f.material_index = body.data.materials.find(material)
    bm.to_mesh(body.data)
    bm.free()
    fog = tree(objects(front, ('Fog boomerang', 'Fog recess', 'Fog channel')))
    for v in body.data.vertices:
        x, y, z = v.co
        if y > 1.69 and .53 < abs(x) < .845 and .30 < z < .59:
            d = depth(fog, x, z, 1)
            if d > 1.65:
                v.co.y = min(y, d-.015)
    body.data.update()

    # Сетка хрома 11×191 и её торцы получают одну параметризацию.
    # На гребне оставляем выпуклость и скругляем оба перехода в бампер.
    controls = [
        (.717, lower(.717)-.025, .008), (.663, lower(.663)-.021, .022),
        (.59, lower(.59)-.016, .029), (.51, .625, .032),
        (.428, .587, .035), (.381, .55, .038), (.36, waist+.02, .04),
        (.365, waist-.006, .04), (.41, .448, .041), (.51, .37, .042),
        (.574, .337, .044), (.642, .34, .043), (.711, .35, .038), (.765, .368, .025)]
    path = spline(controls, 191)
    tangent = np.gradient(path[:, :2], axis=0)
    tangent /= np.linalg.norm(tangent, axis=1)[:, None]
    normal = np.column_stack((-tangent[:, 1], tangent[:, 0]))
    support = tree([body] + [o for o in front.objects if o.type == 'MESH'
                             and not o.name.startswith(('Bright X', 'X polished'))])
    # Огибающая опор в каждой секции, без повторения граней старого пластика.
    profile = []
    for (x, z, width), n in zip(path, normal):
        profile.append(max(depth(support, x+n[0]*width*t, z+n[1]*width*t, 1)
                           + .92*n[0]*width*t*x for t in np.linspace(-.5, .5, 11)))
    kernel = np.exp(-.5*(np.arange(-12, 13)/4)**2)
    base = np.convolve(np.pad(profile, 12, mode='edge'), kernel/kernel.sum(), mode='valid')
    base = np.maximum(base, np.array(profile)-.001)
    for _ in range(6):
        base[1:-1] = np.maximum(base[1:-1], (base[2:]+base[:-2])*.5)
    # Заменяем старые раздельные заглушки единым профилем с боковинами.
    for o in objects(front, ('Bright X moulding cap', 'Bright X moulding return', 'X polished edge')):
        bpy.data.objects.remove(o, do_unlink=True)
    for name in ('Bright X moulding', 'Bright X moulding.001'):
        o = bpy.data.objects[name]
        side = math.copysign(1, o.data.vertices[0].co.x)
        verts, faces = [], []
        section = [(-.496, -.022), (-.50, 0), (-.48, .002), (-.42, .0035),
                   (-.28, .0045), (0, .005), (.28, .0045), (.42, .0035),
                   (.48, .002), (.50, 0), (.496, -.022)]
        stride = len(section)
        for i, ((x, z, width), n) in enumerate(zip(path, normal)):
            for j, (u, relief) in enumerate(section):
                px, pz = x+u*width*n[0], z+u*width*n[1]
                y = base[i]+.004 - .92*(px-x)*x
                if y > 2.155:
                    y = 2.155 + .018*math.tanh((y-2.155)/.018)
                y += relief
                verts.append((side*px, y, pz))
                if i and j:
                    k = len(verts)-1
                    faces.append((k-stride-1, k-1, k, k-stride))
        faces.extend([tuple(range(stride)), tuple(reversed(range(len(verts)-stride, len(verts))))])
        mesh = o.data
        mesh.clear_geometry()
        mesh.from_pydata(verts, [], [f[::-1] if side > 0 else f for f in faces])
        mesh.update()
        smooth(o)


def lamps():
    # Под линзами остались выступы от старых фонарей. Восстанавливаем
    # образующие крыла между сечениями выше и ниже этого рельефа.
    surface = tree([body])
    for v in body.data.vertices:
        p = v.co
        if not (.27 < abs(p.x) and p.y < -1.78 and .75 < p.z < .94):
            continue
        radial = Vector((p.x, p.y+1, 0))
        direction = radial.normalized()
        samples = []
        for z in (.745, .945):
            origin = Vector((0, -1, z)) + 2*direction
            hit = surface.ray_cast(origin, -direction)[0]
            if hit:
                samples.append((hit-Vector((0, -1, z))).length)
        if len(samples) == 2:
            target = np.interp(p.z, [.745, .945], samples)
            weight = ease((abs(p.x)-.27)/.12)*ease((-p.y-1.78)/.14)
            weight *= ease((p.z-.75)/.045)*ease((.94-p.z)/.06)
            v.co += direction * (min(.009, target-radial.length)*weight)
    for f in body.data.polygons:
        x, y, z = f.center
        if .25 < abs(x) < .75 and y < -2 and .65 < z < 1.075:
            f.material_index = body.data.materials.find('Pearl')
            f.use_smooth = True
    for e in body.data.edges:
        x, y, z = body.data.vertices[e.vertices[0]].co
        if .29 < abs(x) < .81 and y < -1.91 and .76 < z < .91:
            e.use_edge_sharp = False
    body.data.update()
    # Линза непрерывна. Накладной шов должен лежать на наружном стекле.
    lens = tree(objects(rear, ('Ruby lens', 'Prismatic reflector', 'Clear centre',
                               'Lens divider', 'LED brow', 'LED perimeter', 'Lens prism')))
    for o in objects(rear, 'Lamp split'):
        for v in o.data.vertices:
            p = v.co
            p.x = math.copysign(.59 + (abs(p.x)-.59)*.63, p.x)
            surface = depth(lens, p.x, p.z, -1)
            if surface > 2:
                p.y = -surface - .002 + .05*(p.y+surface)
        smooth(o)
    for o in objects(rear, 'Bumper quarter seam'):
        bpy.data.objects.remove(o, do_unlink=True)


def diffuser():
    # Закругляем стык бокового торца с окрашенным углом бампера.
    for v in body.data.vertices:
        x, y, z = v.co
        if .66 < abs(x) < .77 and y < -1.97 and .32 < z < .46:
            weight = ease((abs(x)-.66)/.05)*ease((.77-abs(x))/.04)
            v.co.y += weight*.016*ease((.46-z)/.1)
    body.data.update()
    surface = tree([body])
    # Одинаковое поле смещений для рамок, вставок и насадок выхлопа.
    samples = []
    for o in objects(rear, 'Rear skid plate'):
        for v in o.data.vertices:
            x, y, z = v.co
            gap = -y-depth(surface, x, z, -1)
            if 0 < gap < .09:
                samples.append((abs(x), z, gap))
    xs, zs, gaps = np.array(samples).T
    for o in objects(rear, ('Rear skid plate', 'Exhaust', 'Rear fog')):
        for v in o.data.vertices:
            p = v.co
            weights = np.exp(-((xs-abs(p.x))/.065)**2-((zs-p.z)/.04)**2)
            local = gaps[weights > weights.max()*.45]
            shift = min(float(weights @ gaps / weights.sum()) - .009,
                        float(np.min(local)) - .006)
            side = ease((abs(p.x)-.61)/.11)
            p.y += max(0, shift) + .004*side
            p.z += .006*side + .003*ease((.38-p.z)/.08)
        smooth(o)
    # Чёрная кромка повторяет верхний контур серебристой детали.
    # Последнее сечение уходит в бампер, без треугольника от старой ниши.
    for o in objects(rear, 'Rear skid plate'):
        if 'return' in o.name:
            continue
        edge = np.array([v.co for v in list(o.data.vertices)[:91]])
        sign = np.sign(edge[-1, 0])
        curve = spline(edge[::3], 90)
        verts, faces = [], []
        for i, (x, y, z) in enumerate(curve):
            roll = ease((abs(x)-.64)/.073)
            dx = sign*.015*roll
            dz = .019*(1-roll)
            outer = min(y-.002, -depth(surface, x+dx, z+dz, -1)-.003)
            verts.extend([(x, y-.001, z-.002), (x+dx, outer, z+dz),
                          (x+dx, y+.042, z+dz)])
            for j in range(2):
                if i:
                    k = i*3+j
                    faces.append((k-3, k, k+1, k-2))
        mesh = bpy.data.meshes.new('Diffuser surround')
        mesh.from_pydata(verts, [], [f if sign > 0 else f[::-1] for f in faces])
        mesh.materials.append(bpy.data.materials['Cladding'])
        trim = bpy.data.objects.new(mesh.name, mesh)
        rear.objects.link(trim)
        smooth(trim)


initial = bounds()
arches()
antenna = bpy.data.objects['antenna'].data
for f in antenna.polygons:
    f.material_index = antenna.materials.find('Obsidian')
mirror_mounts()
fascia()
lamps()
diffuser()
body['joints_117'] = True
bpy.context.view_layer.update()
np.testing.assert_allclose(bounds(), initial, atol=1e-6)
print('M11.7:', bounds())
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(Path(sys.argv[-1]).resolve()), compress=True)
