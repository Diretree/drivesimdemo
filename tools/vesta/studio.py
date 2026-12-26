"""Нейтральная студия и камеры. Студия в игру не экспортируется."""
layer = bpy.data.collections.new('Studio')
scene.collection.children.link(layer)
scene.world = bpy.data.worlds.new('Studio world')
scene.world.use_nodes = True
scene.world.node_tree.nodes.get('Background').inputs[0].default_value = (.31,.35,.42,1)
floor = material('Floor',(.115,.128,.145),.42)
box('Floor',floor,(0,0,-.055),(200,200,.1))
for i,(pos,watts,width,length) in enumerate([
        ((-4,2,5),550,2,6),((3,-3,4),450,2,5),((1,5,3),340,4,1),
        ((0,-5,2.4),180,4,.65),((1,0,6),420,1.2,6)]):
    lamp = bpy.data.lights.new('Softbox','AREA')
    lamp.shape = 'RECTANGLE'
    lamp.energy, lamp.size, lamp.size_y = watts,width,length
    ob = bpy.data.objects.new('Softbox',lamp)
    layer.objects.link(ob)
    ob.location = pos
    ob.rotation_euler = (Vector((0,0,.8))-ob.location).to_track_quat('-Z','Y').to_euler()
for name,pos,lens in [('Rear',(-5,-7.4,2.38),59),('Profile',(-10,0,1.25),70),
                      ('Nose',(0,7,1.32),64),('Front',(-5.65,7,2.36),60)]:
    data = bpy.data.cameras.new(name)
    data.lens = lens
    ob = bpy.data.objects.new(name,data)
    layer.objects.link(ob)
    ob.location = pos
    ob.rotation_euler = (Vector((0,0,.73))-ob.location).to_track_quat('-Z','Y').to_euler()
    scene.camera = ob
layer.hide_select = True
# В Cycles сглаживаем крупные панели ещё на один уровень. Экспортёр
# использует уровни для вьюпорта, оставляя исходные четырёхугольники в сцене.
for ob in car.all_objects:
    if ob.type != 'MESH' or len(ob.data.polygons) < 100:
        continue
    if ob.active_material not in (pearl,black,glass,trim) or ob.name.startswith('Hub'):
        continue
    mod = ob.modifiers.get('Panel smoothing')
    if not mod:
        mod = ob.modifiers.new('Panel smoothing','SUBSURF')
        mod.levels = 0
        mod.boundary_smooth = 'PRESERVE_CORNERS'
    mod.render_levels = mod.levels + (2 if ob.name in ('Hood','Black roof') else 1)
for area in bpy.context.screen.areas:
    if area.type == 'VIEW_3D':
        space = area.spaces.active
        space.region_3d.view_perspective = 'CAMERA'
        space.overlay.show_overlays = False
        space.shading.color_type = 'MATERIAL'
        space.shading.show_cavity = True
        space.shading.cavity_type = 'BOTH'
