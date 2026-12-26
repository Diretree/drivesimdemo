"""Сборка исходной сцены Vesta в Blender 4.5. Размеры в метрах, +Y вперёд."""
import bpy
import math
import sys
from math import cos, sin, pi, sqrt, exp
from mathutils import Vector
from pathlib import Path

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).parent))
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'
scene.unit_settings.length_unit = 'MILLIMETERS'
scene.render.engine = 'CYCLES'
scene.cycles.samples = 24
scene.cycles.use_denoising = True
scene.render.resolution_x = 1440
scene.render.resolution_y = 900
scene.render.resolution_percentage = 100
scene.view_settings.view_transform = 'AgX'
scene.view_settings.look = 'AgX - Medium High Contrast'
axle, track, radius = 1.3175, 1.524, .3184
nose, tail, cowl = 1.94, -2.04, .99
arch = .379
car = bpy.data.collections.new('Vesta SW Cross NG')
scene.collection.children.link(car)
car['dimensions_mm'] = [4445,1785,1522]
car['wheelbase_mm'] = 2635
car['track_mm'] = 1524
car['clearance_mm'] = 203
car['mass_kg'] = 1335
car['seats'] = 5
car['cargo_l'] = [480,825]

def group(name):
    global layer
    layer = bpy.data.collections.new(name)
    car.children.link(layer)

def material(name, rgb, roughness, metal=0, coat=0, effect='solid', emission=0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    m.diffuse_color = (*rgb,1)
    m['effect'] = effect
    node = m.node_tree.nodes.get('Principled BSDF')
    for key,value in [('Base Color',(*rgb,1)), ('Roughness',roughness), ('Metallic',metal),
                      ('Coat Weight',coat), ('Coat Roughness',.085), ('Emission Color',(*rgb,1)),
                      ('Emission Strength',emission)]:
        node.inputs[key].default_value = value
    return m

pearl = material('Pearl',(.93,.925,.91),.22,.025,.75,'finish')
black = material('Obsidian',(.009,.011,.014),.155,.10,.9,'finish')
trim = material('Cladding',(.033,.037,.043),.59)
rubber = material('Rubber',(.018,.019,.021),.77)
seal = material('Seal',(.005,.007,.009),.74)
glass = material('Tint',(.016,.029,.039),.085,.16,.9,'finish')
silver = material('Alloy',(.62,.65,.69),.27,.52,.25,'finish')
chrome = material('Chrome',(.85,.87,.91),.115,.88,.18,'finish')
red = material('Ruby',(.46,.005,.009),.16,.04,.62,'finish')
stop = material('Stop',(.98,.005,.004),.21,0,.4,'brake',.85)
led = material('Led',(.93,.97,1),.18,0,.3,'lamp',.45)

def mix(a,b,t):
    return a+(b-a)*t

def smooth(a,b,t):
    x = min(1,max(0,(t-a)/(b-a)))
    return x*x*(3-2*x)

def obj(name, data, mat):
    ob = bpy.data.objects.new(name, data)
    layer.objects.link(ob)
    data.materials.append(mat)
    return ob

def mesh(name, points, faces, mat, smooth_shade=True):
    data = bpy.data.meshes.new(name)
    data.from_pydata(points,[],faces)
    data.update()
    if smooth_shade:
        data.polygons.foreach_set('use_smooth',[True]*len(faces))
    return obj(name,data,mat)

def grid(name, mat, n, m, fn, outside, subdiv=0):
    # Четырёхугольники сохраняем в исходнике. Порядок обхода выбирается
    # в центре участка по заданному направлению наружу.
    points = [Vector(fn(i/n,j/m)) for j in range(m+1) for i in range(n+1)]
    k = (m//2)*(n+1)+n//2
    flip = (points[k+1]-points[k]).cross(points[k+n+1]-points[k]).dot(Vector(outside)) < 0
    faces = []
    for j in range(m):
        for i in range(n):
            a = j*(n+1)+i
            q = (a,a+1,a+n+2,a+n+1)
            faces.append(q[::-1] if flip else q)
    ob = mesh(name,points,faces,mat)
    if subdiv:
        mod = ob.modifiers.new('Panel smoothing','SUBSURF')
        mod.levels = mod.render_levels = subdiv
        mod.boundary_smooth = 'PRESERVE_CORNERS'
    return ob

def line(name, mat, points, width, loop=False, rounded=False):
    data = bpy.data.curves.new(name,'CURVE')
    data.dimensions = '3D'
    data.bevel_depth = width
    data.bevel_resolution = 2 if width > .005 else 1
    data.resolution_u = 5
    data.use_fill_caps = not loop
    sp = data.splines.new('BEZIER' if rounded else 'POLY')
    if rounded:
        sp.bezier_points.add(len(points)-1)
        for v,p in zip(sp.bezier_points,points):
            v.co = p
            v.handle_left_type = v.handle_right_type = 'AUTO'
    else:
        sp.points.add(len(points)-1)
        for v,p in zip(sp.points,points):
            v.co = (*p,1)
    sp.use_cyclic_u = loop
    return obj(name,data,mat)

def path(name, mat, fn, width, n=36):
    return line(name,mat,[fn(i/n) for i in range(n+1)],width)

def oval(name, mat, p, size, seg=24):
    ob = grid(name,mat,seg,12,lambda u,v: (
        size[0]*cos(2*pi*u)*sin(pi*v),size[1]*sin(2*pi*u)*sin(pi*v),-size[2]*cos(pi*v)),(-1,0,0))
    ob.location = p
    return ob

def box(name, mat, center, size, bevel=0):
    points = [(a*size[0]/2,b*size[1]/2,c*size[2]/2) for c in (-1,1) for b in (-1,1) for a in (-1,1)]
    faces = [(0,2,3,1),(4,5,7,6),(0,1,5,4),(2,6,7,3),(0,4,6,2),(1,3,7,5)]
    ob = mesh(name,points,faces,mat,False)
    ob.location = center
    if bevel:
        mod = ob.modifiers.new('Edge fillet','BEVEL')
        mod.width = bevel
        mod.segments = 4
        mod.harden_normals = True
    return ob

def belt(y):
    t = max(0,y-cowl)
    return 1.035-.039*y-.065*t-.082*t*t

def width(y,h):
    # Изгиб листа под окнами и две встречные выштамповки дверей.
    end = smooth(1.63,nose if y>0 else -tail,abs(y))
    ridge = .887-.036*y
    x = .86-.074*end-.054*smooth(.52,.20,h)-.045*smooth(ridge,belt(y)+.05,h)
    x += .015*exp(-((h-ridge)/.065)**2)+.014*exp(-((abs(y)-axle)/.46)**2)*smooth(1.02,.74,h)
    d = abs(y+.18)-.59
    lip = .135*sqrt(max(0,1-(1-min(1,max(0,d/.48)))**2))
    x -= .034*smooth(-.015,.09,d)*smooth(.69,.24,d)*smooth(lip+.026,lip-.032,abs(h-.742+.038*y+.115*d))
    return x

def side(y,h,extra=0):
    return (s*(width(y,h)+extra),y,h)

def end(front,u,h,lift=0):
    # Координаты бамперов от центра наружу. Разные свесы передней и задней осей.
    y = nose if front else tail
    z = h+.026*(1-u*u)*smooth(belt(y)-.075,belt(y),h)
    if front:
        inset = .058*smooth(.51,.86,h)+.07*smooth(.41,.21,h)
    else:
        inset = .098*smooth(.53,.76,h)+.055*smooth(.42,.21,h)
    if front:
        # Утопленная маска оставляет место под эмблему и рамку номера.
        inset += .046*smooth(.28,.39,h)*smooth(.81,.72,h)
    if not front:
        # Оставляем место под светоотражатели и накладку бампера.
        inset += .018*smooth(.52,.38,h)+.006*smooth(.64,.52,h)
    length = ((2.185-y if front else 2.26+y)-inset)*(1-.24*u*u-.76*u**4)
    return (u*width(y,h), y+(1 if front else -1)*(length+lift),z)

def pillar(front,t):
    return cowl-.68*t-.13*t*t if front else tail+.40*t+.05*t*t

def roof_edge(y):
    return 1.487-.037*(y+.69)**2

def cabin(u,y,t,extra=0):
    x = mix(width(y,belt(y)),.642,t)+.046*t*(1-t)
    return (u*(x+extra),y,mix(belt(y),roof_edge(y),t))

def screen(front,u,t,lift=0):
    y = pillar(front,t)
    x,_,z = cabin(u,y,t)
    shift = ((.124-.051*t)*(1-u*u) if front else
             mix(end(False,u,belt(tail))[1]-tail,-.052*(1-u*u),t))
    return (x,y+shift+(lift if front else -lift),z+mix(.026,.035,t)*(1-u*u))

def roof(u,v):
    y = mix(pillar(False,1),pillar(True,1),v)
    return (.642*u,mix(screen(False,u,1)[1],screen(True,u,1)[1],v),roof_edge(y)+.035*(1-u*u))

def hood(u,v):
    y = mix(cowl,nose,v)
    ridge = .014*exp(-((abs(u)-.73)/.065)**2)*sin(v*pi)
    return (u*width(y,belt(y)),mix(screen(True,u,0)[1],end(True,u,belt(nose))[1],v),
            belt(y)+.026*(1-u*u)+ridge)

group('01 Body')
grid('Hood',pearl,56,20,lambda u,v:hood(2*u-1,v),(0,0,1),1)
grid('Black roof',black,30,22,lambda u,v:roof(2*u-1,v),(0,0,1),1)
box('Undertray',seal,(0,0,.243),(1.24,4.02,.08),.035)
for front in (True,False):
    out = (0,1 if front else -1,0)
    y = nose if front else tail
    grid('Front fascia' if front else 'Tailgate',pearl,64,26,
         lambda u,v:end(front,2*u-1,mix(.232,belt(y),v)),out,1)
    grid('Lower valance',trim,92,14,lambda u,v:end(front,2*u-1,
         mix(.23,(.306 if front else .47)+.061*(2*u-1)**2,v),.006),out)
    grid('Glazing frit',seal,64,24,lambda u,v:screen(front,2*u-1,v),out)
    grid('Windshield' if front else 'Rear glass',glass,64,26,
         lambda u,v:screen(front,(2*u-1)*(.943-.047*(2*v-1)**8),mix(.046,.935,v),.004),out)

for s in (-1,1):
    group('02 Left side' if s<0 else '03 Right side')
    out = (s,0,0)
    breaks = [tail,-axle-arch,-axle+arch,axle-arch,axle+arch,nose]
    for j,(a,b) in enumerate(zip(breaks,breaks[1:])):
        def sheet(u,v):
            y = mix(a,b,u)
            low = radius+arch*sqrt(4*u*(1-u)) if j%2 else .232
            return side(y,mix(low,belt(y),v))
        grid(['Rear corner','Rear quarter','Doors','Front fender','Front corner'][j],
             pearl,int((b-a)*74)+6,55,sheet,out)
        if not j%2:
            grid('Rocker',trim,44,10,lambda u,v:side(mix(a,b,u),
                 mix(.225,.353+.182*smooth(1.71,2.04,-mix(a,b,u)),v),.009+.014*sin(pi*v)),out)
    for front in (False,True):
        y = nose if front else tail
        def corner(u,v):
            low,high = (.225,.353) if front else (.225,.535)
            a = side(y,mix(low,high,v),.009+.014*sin(pi*v))
            b = end(front,s,mix(.23,.367 if front else .531,v),.006)
            return Vector(a).lerp(Vector(b),u)
        grid('Bumper corner',trim,1,16,corner,(s,1 if front else -1,0))
    for wheel_y in (-axle,axle):
        def flare(t,v):
            angle = mix(-.25,pi+.25,t)
            r = arch-.009+.076*v
            y = wheel_y+r*cos(angle)
            h = max(.225,radius+r*sin(angle))
            return (s*min(.8925,width(y,h)+.008+.015*sin(pi*v)),y,h)
        grid('Cross arch',trim,96,10,flare,out)
        def liner(u,v):
            x,y,z = flare(u,0)
            return (mix(x,s*.612,v),y,z)
        grid('Arch return',rubber,96,2,liner,(0,0,-1))
        grid('Wheel well',seal,60,1,lambda u,v:(s*.612,liner(u,1)[1],mix(.227,liner(u,1)[2],v)),out)
    grid('Pillars',pearl,96,26,lambda u,v:cabin(s,mix(pillar(False,v),pillar(True,v),u),v),out)
    for w in range(-1,3):
        def window(u,v):
            frame = w<0
            t = mix(.008,.905,v) if frame else mix(.052,.857,v)
            corner = .042*(2*v-1)**8
            a,b = pillar(False,t)+.29+corner,pillar(True,t)-.074-corner
            if not frame:
                a = [a+.034,-1.11+.12*t,-.20-.032*t][w]
                b = [-1.207+.116*t,-.309-.03*t,b-.03][w]
            return cabin(s,mix(a,b,u),t,.005 if frame else .011)
        grid(['Quarter glass','Rear door glass','Front door glass','B and C pillars'][w],
             seal if w<0 else glass,54,24,window,out)
    for seam in (-1.08,-.26,.87):
        def gap(t):
            y = seam+(.37*(1-t)**2 if seam < -1 else .018*sin(t*pi))
            return side(y,mix(.355,belt(y),t),.002)
        path('Door gap',seal,gap,.0034,60)
    for y in (-.96,-.105):
        h = belt(y)-.093
        oval('Handle pocket',trim,side(y,h,.003),(.011,.078,.028))
        oval('Handle',pearl,side(y,h+.006,.015),(.021,.096,.017))
    path('Window sill',black,lambda t:cabin(s,mix(-1.697,.872,t),.01,.008),.006)
    path('Sill insert',trim,lambda t:side(mix(-.885,.881,t),.294,.027),.009)
    if s>0:
        line('Fuel door',trim,[side(-1.41+.101*math.copysign(abs(cos(a))**.45,cos(a)),
             .847+.079*math.copysign(abs(sin(a))**.45,sin(a)),.002) for a in [i*pi/24 for i in range(48)]],.0025,True)
    oval('Mirror stalk',black,(s*.855,.69,1.052),(.103,.061,.035))
    oval('Mirror cap',black,(s*.936,.67,1.106),(.115,.081,.064))
    oval('Mirror repeater',silver,(s*.975,.732,1.10),(.073,.015,.007))
    oval('Mirror glass',glass,(s*.94,.607,1.102),(.092,.014,.047))
    path('Hood shut line',seal,lambda t:Vector(hood(s*.855,t))+Vector((0,0,.001)),.003)
    def rail(t):
        x,y,h = roof(s*.865,t)
        return (x,y,h+.034*smooth(0,.1,t)*smooth(1,.9,t))
    path('Roof rail',silver,rail,.018)
    path('Wiper',seal,lambda t:screen(True,s*(.04+.76*t),.05+.016*t,.012),.008)

group('04 Tailgate')
oval('Antenna',black,(0,-1.34,1.512),(.026,.083,.036))
oval('Roof spoiler',black,(0,-1.644,1.443),(.672,.14,.037),48)
oval('High mount brake lamp',stop,(0,-1.777,1.437),(.155,.012,.011))
path('Rear wiper',seal,lambda t:screen(False,.61*t,.17,.028),.012)
oval('Wiper hub',black,screen(False,0,.17,.014),(.032,.035,.025))

# Остальные части сцены используют те же поверхности привязки и материалы.
for module in ('details','plate','wheels','studio'):
    script = Path(__file__).with_name(module+'.py')
    exec(compile(script.read_text('utf-8'),str(script),'exec'))

folder = root/'art'/'vesta'
folder.mkdir(parents=True,exist_ok=True)
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(folder/'Vesta.blend'),compress=True)
