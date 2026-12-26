"""Экспорт открытого Vesta.blend в игровой формат DSM1. Сцену не изменяет."""
import bpy
import json
import struct
from mathutils import Vector
from pathlib import Path

folder = Path(__file__).resolve().parents[2]/'assets'/'vesta'
folder.mkdir(parents=True,exist_ok=True)
car = bpy.data.collections['Vesta SW Cross NG']
graph = bpy.context.evaluated_depsgraph_get()
buffers = {}
for layer in car.children:
    wheel = layer.name.startswith('08 Wheel')
    if wheel and not layer.name.endswith('FR'):
        continue
    for ob in layer.objects:
        if ob.type not in {'MESH','CURVE','FONT'} or ob.hide_render or ob.get('studio_only'):
            continue
        evaluated = ob.evaluated_get(graph)
        data = evaluated.to_mesh()
        matrix = evaluated.matrix_world.copy()
        if wheel:
            matrix.translation -= Vector((car['track_mm']/2000,car['wheelbase_mm']/2000,.3184))
        normal_matrix = matrix.to_3x3().inverted().transposed()
        data.calc_loop_triangles()
        # При перестановке Y/Z меняется ориентация системы координат.
        reverse = matrix.determinant() > 0
        positions = [matrix @ vert.co for vert in data.vertices]
        normals = data.corner_normals
        uv = (data.uv_layers.active if ob.active_material.get('effect') == 'plate'
              else data.uv_layers.get('PanelGap'))
        for tri in data.loop_triangles:
            if tri.area < 1.e-12:
                continue
            mat = data.materials[tri.material_index]
            table,indices = buffers.setdefault((wheel,mat),({},[]))
            for corner in (reversed(tuple(tri.loops)) if reverse else tri.loops):
                p = positions[data.loops[corner].vertex_index]
                n = (normal_matrix @ normals[corner].vector).normalized()
                # В DirectX начало текстурных координат слева вверху.
                u,v = uv.data[corner].uv if uv else (0,1)
                vertex = struct.pack('<8f',p.x,p.z,p.y,n.x,n.z,n.y,u,1-v)
                indices.append(table.setdefault(vertex,len(table)))
        evaluated.to_mesh_clear()

parts = []
total = 0
for (wheel,mat),(table,indices) in buffers.items():
    name = ('Wheel' if wheel else 'Body')+mat.name
    if not name.isalnum() or not name.isascii():
        raise ValueError(name)
    with (folder/(name+'.dsmesh')).open('wb') as out:
        out.write(struct.pack('<4sIII',b'DSM1',1,len(table),len(indices)))
        out.write(b''.join(table))
        out.write(struct.pack(f'<{len(indices)}I',*indices))
    inputs = mat.node_tree.nodes.get('Principled BSDF').inputs
    parts.append(dict(mesh=name,wheel=wheel,effect=mat.get('effect','solid'),
                      color=[round(x,5) for x in inputs['Base Color'].default_value[:3]],
                      roughness=round(inputs['Roughness'].default_value,5),
                      coat=round(inputs['Coat Weight'].default_value,5),
                      metal=round(inputs['Metallic'].default_value,5)))
    total += len(indices)//3 * (4 if wheel else 1)
(folder/'model.json').write_text(json.dumps(parts,indent=2)+'\n',encoding='utf-8')
print(f'Vesta: {total} triangles, {len(parts)} shared meshes')
