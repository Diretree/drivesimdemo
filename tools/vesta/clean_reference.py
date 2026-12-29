"""Blender 4.5: -b Vesta.blend -P clean_reference.py -- Vesta.glb результат.blend"""
import math
import sys
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Matrix
from mathutils.bvhtree import BVHTree


source, output = sys.argv[sys.argv.index('--') + 1:]
car = bpy.data.collections['Vesta SW Cross NG']
ref = car.children['Ref_GLB']
plates = car.children['07 Registration']
view = bpy.context.view_layer
for layer in list(car.children):
    if layer.name.startswith('08 Wheel'):
        continue
    for obj in list(layer.objects):
        if layer == plates and obj.active_material.get('effect') == 'plate':
            continue
        bpy.data.objects.remove(obj, do_unlink=True)
    if layer not in (ref, plates):
        bpy.data.collections.remove(layer)

view.active_layer_collection = view.layer_collection
before = set(bpy.data.objects)
bpy.ops.import_scene.gltf(filepath=str(Path(source).resolve()))
view.update()
imported = set(bpy.data.objects) - before
keep = {'body', 'mirrors', 'door handles', 'antenna', 'wipers', 'canards'}
world = {o: Matrix.Rotation(math.pi, 4, 'Z') @ o.matrix_world for o in imported}
mounts = {}
for o in imported:
    if o.name.startswith('plate'):
        corners = np.array([world[o] @ v.co for v in o.data.vertices])
        mounts[math.copysign(1, corners[0, 1])] = (np.ptp(corners[:, 0]), corners[:, 2].min(),
                                                corners[:, 2].max())
for o in imported:
    if o.name not in keep:
        bpy.data.objects.remove(o, do_unlink=True)
        continue
    o.parent = None
    o.data.transform(world[o])
    if world[o].determinant() < 0:
        o.data.flip_normals()
    o.matrix_world = Matrix.Identity(4)
    for layer in list(o.users_collection):
        layer.objects.unlink(o)
    ref.objects.link(o)

assert set(ref.objects.keys()) == keep
body = ref.objects['body']
mapping = dict(paint1='Pearl', paint2='Pearl', paint3='Pearl', dark1='Graphite',
               dark2='Cladding', dark3='Seal', chrome1='Chrome', chrome2='Satin',
               lights='SmokedLens', brakelights='Ruby', tailights='Garnet')


def subdivide(o):
    mesh = o.data
    if mesh.has_custom_normals:
        view.objects.active = o
        bpy.ops.mesh.customdata_custom_splitnormals_clear()
    bm = bmesh.new()
    bm.from_mesh(mesh)
    # В glTF вершины на швах разделены по материалам и нормалям.
    bmesh.ops.remove_doubles(bm, verts=list(bm.verts), dist=1.e-7)
    bm.normal_update()
    crease = bm.edges.layers.float.new('crease_edge')
    names = [m.name for m in mesh.materials]
    original = {f: f.material_index for f in bm.faces}
    for name in ('Obsidian', 'Tint'):
        mesh.materials.append(bpy.data.materials[name])
    for f in bm.faces:
        x, y, z = f.calc_center_median()
        name = names[f.material_index]
        if o.name == 'antenna' or (o == body and name.startswith('paint')
                                   and z > .83 and all(abs(v.co.x) < .375 for v in f.verts)):
            f.material_index = mesh.materials.find('Obsidian')
        elif o == body and name == 'dark3' and z > .61:
            f.material_index = mesh.materials.find('Tint')
    for e in bm.edges:
        angle = math.degrees(e.calc_face_angle(math.pi))
        hard = (not e.is_manifold or angle > 38
                or len({(original[f], f.material_index) for f in e.link_faces}) > 1)
        e.smooth = not hard
        e[crease] = 1.0 if hard else .65 if angle >= 22 else 0
    bm.to_mesh(mesh)
    bm.free()
    for i, name in enumerate(names):
        mesh.materials[i] = bpy.data.materials[mapping[name]]
    view.objects.active = o
    mod = o.modifiers.new('Subdivision', 'SUBSURF')
    mod.levels = mod.render_levels = 2 if o == body else 1
    mod.uv_smooth = 'PRESERVE_CORNERS'
    mod.use_creases = True
    bpy.ops.object.modifier_apply(modifier=mod.name)
    if o == body:
        # Убираем лишние рёбра почти плоских участков после Subdivision.
        bm = bmesh.new()
        bm.from_mesh(mesh)
        bmesh.ops.dissolve_limit(bm, angle_limit=math.radians(.7),
                                 verts=list(bm.verts), edges=list(bm.edges),
                                 delimit={'SHARP', 'MATERIAL'})
        bm.to_mesh(mesh)
        bm.free()
    for f in mesh.polygons:
        f.use_smooth = True
    o.modifiers.new('Weighted Normal', 'WEIGHTED_NORMAL').keep_sharp = True


for obj in ref.objects:
    subdivide(obj)


def points(obj):
    return np.array([v.co for v in obj.data.vertices])


shell = points(body)
lo, hi = shell.min(0), shell.max(0)
roof = max(shell[i, 2] for f in body.data.polygons
           if body.data.materials[f.material_index].name == 'Obsidian' for i in f.vertices)
# Передний номер добавляет миллиметр к длине.
scale = np.array([1.785, 4.423, 1.526-.203]) / (np.array([*hi[:2], roof])-lo)
offset = np.array([-.8925, -2.2445, .203])-lo*scale
for obj in ref.objects:
    xyz = points(obj)*scale + offset
    if obj.name == 'antenna':
        xyz[:, 2] = np.interp(xyz[:, 2], [xyz[:, 2].min(), xyz[:, 2].max()],
                              [xyz[:, 2].min(), 1.537])
    obj.data.vertices.foreach_set('co', xyz.astype('f').ravel())
    obj.data.update()


# Фиксируем диагонали больших полигонов до экспорта и посадки номеров.
bm = bmesh.new()
bm.from_mesh(body.data)
bmesh.ops.triangulate(bm, faces=[f for f in bm.faces if len(f.verts) > 4],
                      ngon_method='BEAUTY')
bm.to_mesh(body.data)
bm.free()
body.data.update()
triangles = [tuple(sorted(t.vertices)) for t in body.data.loop_triangles]
assert len(triangles) == len(set(triangles))
surface = BVHTree.FromPolygons(points(body), [t.vertices[:] for t in body.data.loop_triangles],
                               all_triangles=True)
assert len(plates.objects) == 2
for plate in plates.objects:
    assert len(plate.data.vertices) == 4, 'Нужны плоские номера M11.7'
    sign = math.copysign(1, plate.data.vertices[0].co.y)
    width, low, high = mounts[sign]
    ratio = width*scale[0]/.520
    center = (low+high)*.5*scale[2]+offset[2]
    old_center = points(plate)[:, 2].mean()
    view.objects.active = plate
    mod = plate.modifiers.new('Subdivision', 'SUBSURF')
    mod.subdivision_type = 'SIMPLE'
    mod.levels = 4
    bpy.ops.object.modifier_apply(modifier=mod.name)
    for v in plate.data.vertices:
        x, _, z = v.co
        x *= ratio
        z = center + (z-old_center)*ratio
        hit = surface.ray_cast((x, sign*3, z), (0, -sign, 0))[0]
        assert hit and sign*hit.y > 2.1
        v.co = (x, hit.y+sign*.001, z)
    if sign > 0:
        delta = 2.1795 - max(v.co.y for v in plate.data.vertices)
        for v in plate.data.vertices:
            v.co.y += delta
    plate.data.update()
    gaps = []
    for tri in plate.data.loop_triangles:
        a, b, c = [plate.data.vertices[i].co for i in tri.vertices]
        for p in ((a+b+c)/3, (a+b)/2, (b+c)/2, (c+a)/2):
            hit = surface.ray_cast((p.x, sign*3, p.z), (0, -sign, 0))[0]
            gaps.append(sign*(p.y-hit.y))
    print(plate.name, 'мм:', min(gaps)*1000, max(gaps)*1000)
    assert 0 < min(gaps) <= max(gaps) <= .002

view.objects.active = body
view.update()
for obj in ref.objects:
    if obj.name != 'mirrors':
        assert np.abs(points(obj)[:, 0]).max() <= .892501
bpy.data.orphans_purge(do_recursive=True)
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(Path(output).resolve()))
