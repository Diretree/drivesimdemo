"""Blender 4.5: -b Vesta.blend -P fit_reference.py -- Vesta.glb результат.blend"""
import math
import sys
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree


source, output = sys.argv[sys.argv.index('--') + 1:]
car = bpy.data.collections['Vesta SW Cross NG']
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'
scene.unit_settings.scale_length = 1
half_base = car['wheelbase_mm'] / 2000
half_track = car['track_mm'] / 2000
radius = .3184
front, rear = half_base + .862, half_base + .927
assert abs(front + rear - 4.424) < 1e-6
assert 'Ref_GLB' not in bpy.data.collections, 'Нужна исходная сцена M11.5'


def points(obj):
    return np.array([obj.matrix_world @ v.co for v in obj.data.vertices])


def bounds(objects):
    xyz = np.concatenate([points(o) for o in objects])
    return xyz.min(axis=0), xyz.max(axis=0)


ref = bpy.data.collections.new('Ref_GLB')
scene.collection.children.link(ref)
bpy.context.view_layer.active_layer_collection = bpy.context.view_layer.layer_collection.children[ref.name]
original = set(bpy.data.objects)
materials = set(bpy.data.materials)
bpy.ops.import_scene.gltf(filepath=str(Path(source).resolve()))
bpy.context.view_layer.update()
imported = set(bpy.data.objects) - original
keep = {'body', 'mirrors', 'door handles', 'antenna', 'wipers', 'canards', 'metal thing'}
world = {o: o.matrix_world.copy() for o in imported}
assert keep <= {o.name for o in imported}
hub_z = sum(bounds([bpy.data.objects['wheel.001']]))[2] / 2
for o in imported:
    if o.name not in keep:
        bpy.data.objects.remove(o, do_unlink=True)
        continue
    o.parent = None
    o.data.transform(Matrix.Rotation(math.pi, 4, 'Z') @ world[o])
    if world[o].determinant() < 0:
        o.data.flip_normals()
    o.matrix_world = Matrix.Identity(4)
    if o.name not in ref.objects:
        ref.objects.link(o)
    for layer in list(o.users_collection):
        if layer != ref:
            layer.objects.unlink(o)
bpy.context.view_layer.update()
body = ref.objects['body']
antenna = ref.objects['antenna']
lo, hi = bounds(ref.objects)
print('Ref_GLB:', lo, hi)
shell = points(body)
# Вершины сводов арок точнее центров устаревших шин GLB.
def arch(sign):
    lip = shell[(shell[:, 0] > .54) & (np.abs(shell[:, 1] - sign * .86) < .15)
                & (shell[:, 2] < .46)]
    return lip[lip[:, 2].argmax(), 1]


y_marks = [lo[1], arch(-1), arch(1), hi[1]]
print('Арки:', y_marks)
width = np.ptp(shell[:, 0])
tip = points(antenna)[:, 2].max()
base = points(antenna)[:, 2].min()
roof = max(shell[i, 2] for f in body.data.polygons
           if body.data.materials[f.material_index].name.startswith('paint') for i in f.vertices)
z_marks = [lo[2], hub_z, roof]
heights = [.203, radius, 1.526]
for o in ref.objects:
    xyz = points(o)
    xyz[:, 0] *= 1.785 / width
    xyz[:, 1] = np.interp(xyz[:, 1], y_marks, [-rear, -half_base, half_base, front])
    if o == antenna:
        xyz[:, 2] = np.interp(xyz[:, 2], [base, tip], [np.interp(base, z_marks, heights), 1.537])
    else:
        # Рейлинги выступают над окрашенной крышей, но остаются ниже антенны.
        xyz[:, 2] = np.interp(xyz[:, 2], z_marks + [hi[2]], heights + [1.536])
    o.data.vertices.foreach_set('co', xyz.astype('f').ravel())
    o.data.update()

# Полностью заменяем unlit-материалы на существующие игровые Principled BSDF.
mapping = dict(paint1='Pearl', paint2='Pearl', paint3='Pearl', chrome1='Chrome',
               chrome2='Satin', dark1='Graphite', dark2='Cladding', dark3='Seal',
               lights='SmokedLens', tailights='Garnet', brakelights='Ruby')
for o in ref.objects:
    mesh = o.data
    names = [mesh.materials[f.material_index].name for f in mesh.polygons]
    mesh.materials.clear()
    for name in sorted(set(mapping.values()) | {'Tint', 'Rubber', 'Obsidian'}):
        mesh.materials.append(bpy.data.materials[name])
    for face in mesh.polygons:
        name = names[face.index]
        mat = mapping[name]
        x, y, z = face.center
        if name == 'dark3':
            if z > 1 and o == body:
                mat = 'Tint'
            elif z < .75 and abs(x) > .55:
                mat = 'Rubber'
        if o == body and abs(y) > half_base and z < 1.08:
            if name.startswith('chrome') and y > 0:
                mat = 'Graphite'
            if name in ('brakelights', 'tailights') and z > .75:
                mat = 'Pearl'
            if y < -1.7 and .78 < z < 1.03 and abs(x) > .27:
                mat = 'Pearl'
        if o == body and name.startswith('paint'):
            # Кромка арки и порог уже выделены рёбрами эталона.
            corners = [mesh.vertices[i].co for i in face.vertices]
            if abs(x) > .67 and (max(v.z for v in corners) < .30 or
                    max(math.hypot(abs(v.y) - half_base, max(0, v.z - radius))
                        for v in corners) < .445):
                mat = 'Cladding'
        face.material_index = mesh.materials.find(mat)
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.remove_doubles(bm, verts=list(bm.verts), dist=1.e-6)
    if o == body:
        # Единая граница пластика на порогах без изменения профиля кузова.
        sill = .28
        bmesh.ops.bisect_plane(bm, geom=[*bm.verts, *bm.edges, *bm.faces],
                               plane_co=(0, 0, sill), plane_no=(0, 0, 1), dist=1.e-6)
        for f in bm.faces:
            if f.calc_center_median().z < sill and f.material_index == mesh.materials.find('Pearl'):
                f.material_index = mesh.materials.find('Cladding')
    for face in bm.faces:
        face.smooth = True
    for edge in bm.edges:
        edge.smooth = edge.calc_face_angle(math.pi) <= math.radians(35)
    bm.to_mesh(mesh)
    bm.free()
    bpy.context.view_layer.objects.active = o
    if mesh.has_custom_normals:
        bpy.ops.mesh.customdata_custom_splitnormals_clear()
    o.modifiers.new('Weighted Normal 35°', 'WEIGHTED_NORMAL').keep_sharp = True
for m in set(bpy.data.materials) - materials:
    bpy.data.materials.remove(m, do_unlink=True)

for layer in list(car.children):
    if layer.name[:2] in {'01', '02', '03', '04'}:
        for o in list(layer.objects):
            bpy.data.objects.remove(o, do_unlink=True)
        bpy.data.collections.remove(layer)
    elif layer.name.startswith('08 Wheel'):
        tag = layer.name[-2:]
        hub = bpy.data.objects.new('Wheel_' + tag, None)
        hub.location = (half_track if tag[1] == 'R' else -half_track,
                        half_base if tag[0] == 'F' else -half_base, radius)
        hub.empty_display_size = .05
        for o in layer.objects:
            o.parent = hub
            o.matrix_parent_inverse = Matrix.Translation(-hub.location)
        layer.objects.link(hub)
car.children.link(ref)
scene.collection.children.unlink(ref)
bpy.context.view_layer.update()

# Измеряем и обод шины, и протектор с учётом толщины кривых.
graph = bpy.context.evaluated_depsgraph_get()
outer = 0
for o in car.children['08 Wheel FR'].objects:
    if not o.name.startswith(('205-50 R17', 'Tread')):
        continue
    evaluated = o.evaluated_get(graph)
    for v in evaluated.to_mesh().vertices:
        p = evaluated.matrix_world @ v.co - o.parent.location
        outer = max(outer, math.hypot(p.y, p.z))
    evaluated.to_mesh_clear()
print('Радиус с протектором:', outer, '->', radius)
for layer in car.children:
    if not layer.name.startswith('08 Wheel'):
        continue
    for o in layer.objects:
        if not o.name.startswith(('205-50 R17', 'Tread')):
            continue
        center = o.parent.location
        scale = Matrix.Diagonal((1, radius / outer, radius / outer, 1))
        o.matrix_world = Matrix.Translation(center) @ scale @ Matrix.Translation(-center) @ o.matrix_world

# Накладки и шильдики включают кривые с фасками.
bpy.ops.object.select_all(action='DESELECT')
for layer in car.children:
    if layer.name[:2] in {'05', '06', '07'}:
        for o in layer.objects:
            if o.type in {'CURVE', 'FONT'}:
                o.select_set(True)
                bpy.context.view_layer.objects.active = o
bpy.ops.object.convert(target='MESH')
bpy.context.view_layer.update()

tree = BVHTree.FromPolygons([v.co for v in body.data.vertices],
                            [p.vertices[:] for p in body.data.polygons])


def depth(x, z, sign):
    hit = tree.ray_cast((x, sign * 3, z), (0, -sign, 0))[0]
    return sign * hit.y if hit else 0


# Аппроксимация смещения по опорным поверхностям сохраняет рельеф
# накладок и не копирует отдельные грани исходной низкополигональной сетки.
def basis(x, z):
    return [1, x*x, x**4, z, z*z, z*x*x]


def fit(layer, sign, anchors):
    samples = []
    for o in layer.objects:
        if not o.name.startswith(anchors):
            continue
        for x, y, z in points(o):
            delta = depth(x, z, sign) - sign*y
            if abs(delta) < .12:
                samples.append((*basis(x, z), delta))
    data = np.array(samples)
    coeff = np.linalg.lstsq(data[:, :-1], data[:, -1], rcond=None)[0]
    limit = front if sign > 0 else rear
    for o in layer.objects:
        if o.type != 'MESH':
            continue
        if o.data.users > 1:
            o.data = o.data.copy()
        inv = o.matrix_world.inverted()
        for v in o.data.vertices:
            p = o.matrix_world @ v.co
            offset = np.clip(coeff @ basis(p.x, p.z), -.07, .07)
            allowance = .003 if sign > 0 else 0
            shift = min(offset + .018, (limit - allowance - sign*p.y) * .85)
            p.y += sign * shift
            v.co = inv @ p
        o.data.update()


fit(car.children['05 Grille and optics'], 1, ('Radiator', 'Headlamp gasket', 'Intake surround', 'Skid plate'))
fit(car.children['06 Rear optics'], -1, ('Tail lamp seal', 'Rear skid plate', 'Step pad', 'Hatch trim'))


def seat(layer, sign, names):
    # Освобождаем место под накладками по их фактической глубине.
    vertices, faces = [], []
    for o in layer.objects:
        if o.type == 'MESH' and o.name.startswith(names):
            start = len(vertices)
            vertices.extend(o.matrix_world @ v.co for v in o.data.vertices)
            faces.extend([start+i for i in f.vertices] for f in o.data.polygons)
    mount = BVHTree.FromPolygons(vertices, faces)
    for v in body.data.vertices:
        x, y, z = v.co
        if sign*y < half_base or z > 1.08:
            continue
        hit = mount.ray_cast((x, sign*3, z), (0, -sign, 0))[0]
        if hit and abs(hit.y - y) < .12:
            v.co.y = sign * min(sign*y, sign*hit.y - .012)
    body.data.update()


seat(car.children['05 Grille and optics'], 1,
     ('Radiator', 'Headlamp gasket', 'Intake surround', 'Fog boomerang',
      'Fog recess', 'Bumper bridge', 'Skid plate', 'Bright X moulding'))
seat(car.children['06 Rear optics'], -1, ('Tail lamp seal', 'Rear skid plate'))
for o in car.children['07 Registration'].objects:
    if points(o)[:, 1].mean() < 0:
        o.location.y -= depth(0, .841, -1) + .022 - 2.1715

bpy.context.view_layer.update()
lo, hi = bounds(o for layer in car.children if not layer.name.startswith('08')
                for o in layer.objects if o.type == 'MESH')
paint_top = max(body.data.vertices[i].co.z for f in body.data.polygons
                if body.data.materials[f.material_index].name == 'Pearl' for i in f.vertices)
np.testing.assert_allclose([lo[1], hi[1], lo[2], hi[2], np.ptp(points(body)[:, 0]),
                            paint_top], [-rear, front, .203, 1.537, 1.785, 1.526], atol=1e-6)
print('Кузов:', lo, hi)
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(Path(output).resolve()), compress=True)
