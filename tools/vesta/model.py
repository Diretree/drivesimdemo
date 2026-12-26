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
nose, tail, cowl = 1.94, -2.04, .877
arch = .382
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
    return 1.052-.057*y-.038*t-.064*t*t-.087*smooth(-1.65,tail,y)

def width(y,h):
    # Изгиб листа под окнами и две встречные выштамповки дверей.
    taper = smooth(1.57,nose if y>0 else -tail,abs(y))
    ridge = .915-.049*y-.03*taper
    shoulder = min(ridge,belt(y)-.065)
    x = .862-.053*taper-.052*smooth(.57,.215,h)-.052*smooth(shoulder,belt(y)+.048,h)
    x += .012*exp(-((h-shoulder)/.088)**2)+.012*exp(-((abs(y)-axle)/.51)**2)*smooth(1,.75,h)
    # Две пары складок: от вершины вниз к арке и вверх к поясу.
    # У верхнего ребра касательная постепенно становится горизонтальной.
    front = y>0
    d = y-.522 if front else -.646-y
    t = max(0,d)
    tip = .755 if front else .806
    upper = tip + (.096 if front else .135)*(1-exp(-t/.106)) + (.021 if front else .041)*t
    lower = tip - (.37 if front else .29)*t
    extent = smooth(-.015,.046,d)*smooth(.62,.27,d)
    split = tip + .012 + .215*t
    relief = smooth(lower-.03,lower+.02,h)*smooth(upper+.019,upper-.023,h)
    x -= extent*relief*(.012+.019*smooth(split+.012,split-.042,h))
    x += .006*extent*exp(-((h-lower+.022)/.018)**2)
    x += .006*exp(-((h-ridge)/.026)**2)*smooth(.62,.33,d)
    x -= .013*exp(-((h-.424+.024*y)/.029)**2)*smooth(1.05,.74,abs(y))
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
    return cowl-.65*t-.254*t*t if front else tail+.414*t+.119*t*t

def roof_edge(y):
    return 1.478-.037*(y+.487)**2

def cabin(u,y,t,extra=0):
    x = mix(width(y,belt(y)),.608,t)+.15*t*(1-t)
    blend = t+.69*t**4*(1-t)
    return (u*(x+extra),y,mix(belt(y),roof_edge(y),blend))

def screen(front,u,t,lift=0):
    y = pillar(front,t)
    x,_,z = cabin(u,y,t)
    shift = ((.166-.038*t)*(1-u*u) if front else
             mix(end(False,u,belt(tail))[1]-tail,-.121*(1-u*u),t))
    return (x,y+shift+(lift if front else -lift),z+mix(.026,.044,t)*(1-u*u))

def roof(u,v):
    y = mix(pillar(False,1),pillar(True,1),v)
    return (.608*u,mix(screen(False,u,1)[1],screen(True,u,1)[1],v),roof_edge(y)+.044*(1-u*u))

def hood(u,v):
    y = mix(cowl,nose,v)
    ridge = (.015*exp(-((abs(u)-.73)/.083)**2)+.012*(1-u*u))*sin(v*pi)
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
    grid('Glazing frit',black,64,24,lambda u,v:screen(front,2*u-1,v),out)
    grid('Windshield' if front else 'Rear glass',glass,64,26,
         lambda u,v:screen(front,(2*u-1)*(.956-.053*(2*v-1)**8),mix(.045,.852,v),.004),out)
    for s in (-1,1):
        grid('Screen surround',pearl,6,36,lambda u,v:screen(front,s*mix(.96-.018*v,1,u),
             v,.006*(1-u)),out)

for s in (-1,1):
    group('02 Left side' if s<0 else '03 Right side')
    out = (s,0,0)
    breaks = [tail,-axle-arch,-axle+arch,axle-arch,axle+arch,nose]
    for j,(a,b) in enumerate(zip(breaks,breaks[1:])):
        def sheet(u,v):
            y = mix(a,b,u)
            low = radius+arch*sqrt(4*u*(1-u)) if j%2 else .232
            return side(y,mix(low,belt(y),v))
        panel = grid(['Rear corner','Rear quarter','Doors','Front fender','Front corner'][j],
                     pearl,int((b-a)*83)+6,62,sheet,out)
        # Нормаль берём с непрерывной поверхности. У края арки шаг сетки
        # резко меняет направление, усреднение по граням давало полоску.
        normals = []
        for vert in panel.data.vertices:
            x,y,h = vert.co
            e = .002
            normals.append(Vector((s*2*e,width(y-e,h)-width(y+e,h),
                                   width(y,h-e)-width(y,h+e))).normalized())
        panel.data.normals_split_custom_set_from_vertices(normals)
        if not j%2:
            grid('Rocker',trim,44,10,lambda u,v:side(mix(a,b,u),
                 mix(.222,.39-.034*mix(a,b,u)+.075*smooth(1.71,2.04,-mix(a,b,u)),v),.009+.014*sin(pi*v)),out)
    for front in (False,True):
        y = nose if front else tail
        def corner(u,v):
            low,high = (.222,.324) if front else (.222,.534)
            a = side(y,mix(low,high,v),.009+.014*sin(pi*v))
            b = end(front,s,mix(.23,.367 if front else .531,v),.006)
            return Vector(a).lerp(Vector(b),u)
        grid('Bumper corner',trim,1,16,corner,(s,1 if front else -1,0))
    for wheel_y in (-axle,axle):
        def flare(t,v):
            angle = mix(-.25,pi+.25,t)
            r = arch-.009+.064*v
            y = wheel_y+r*cos(angle)
            h = max(.225,radius+r*sin(angle))
            return (s*min(.8925,width(y,h)+.004+.014*sin(pi*v)+.009*(1-v)),y,h)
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
            t = mix(.004,.845,v) if frame else mix(.047,.808,v)
            a = -1.669+.523*t-.079*sin(pi*t)+.079*(1-v)**12
            b = pillar(True,t)-.062-.038*v**8-.062*(1-v)**8
            if not frame:
                a = [a+.026,-.924+.177*t-.033*sin(pi*t),-.145-.071*t][w]
                b = [-1.052+.263*t-.047*sin(pi*t),-.297-.042*t,b-.027][w]
            y = mix(a,b,u)
            t -= .102*v**3*smooth(-.18,.38,y)+.034*v**4*smooth(-.74,-1.31,y)
            return cabin(s,y,t,.005 if frame else .011)
        grid(['Quarter glass','Rear door glass','Front door glass','B and C pillars'][w],
             seal if w<0 else glass,54,24,window,out)
        if w<0:
            path('Window sill',seal,lambda t:window(t,0),.005)
    grid('Floating roof',black,28,8,lambda u,v:cabin(s,mix(pillar(False,.69+.145*v),-1.11,u),
         .69+.145*v,.006),out)
    for seam in (-1.236,-.205,.832):
        def gap(t):
            y = seam+(.53*(1-t)**1.37-.026*sin(pi*t) if seam < -1 else .022*sin(t*pi))
            return side(y,mix(.389-.034*y,belt(y),t),.001)
        path('Door gap',seal,gap,.0022,70)
    path('B pillar joint',trim,lambda t:cabin(s,-.205-.07*t,t,.008),.0023)
    path('Door frame',seal,lambda t:cabin(s,mix(-.96,.122,t),.908-.14*t**9-.093*(1-t)**9,.002),.002)
    path('Rear pillar joint',seal,lambda t:cabin(s,-1.236+.276*t,.815*t,.009),.002)
    for y in (-1.026,-.005):
        h = belt(y)-.083
        oval('Handle pocket',pearl,side(y,h,.001),(.012,.069,.035))
        oval('Recess shadow',trim,side(y,h-.005,.007),(.009,.051,.021))
        box('Handle',pearl,side(y,h+.003,.019),(.035,.207,.034),.016)
        box('Handle joint',trim,side(y-.071,h+.003,.035),(.003,.003,.025))
    path('Sill insert',trim,lambda t:side(mix(-.885,.881,t),.32-.032*mix(-.885,.881,t),.027),.009)
    if s>0:
        line('Fuel door',trim,[side(-1.41+.101*math.copysign(abs(cos(a))**.45,cos(a)),
             .847+.079*math.copysign(abs(sin(a))**.45,sin(a)),.002) for a in [i*pi/24 for i in range(48)]],.0025,True)
    box('Mirror stalk',black,(s*.855,.638,1.05),(.18,.096,.046),.022)
    def mirror(u,v):
        a = 2*pi*u
        r = 1-.19*v*v
        return (s*(.925+.107*math.copysign(abs(cos(a))**.61,cos(a))*r),
                .56+.138*v-.023*(cos(a)+1),1.116+.066*math.copysign(abs(sin(a))**.7,sin(a))*r)
    grid('Mirror housing',black,48,8,mirror,(-s,0,0))
    for v,mat in [(0,glass),(1,black)]:
        grid('Mirror face',mat,48,8,lambda u,t:Vector(mirror(u,v)).lerp(
            Vector((s*.925,.537+.138*v,1.116)),t)+Vector((0,(2*v-1)*.025*t*(2-t),0)),(0,2*v-1,0))
    path('Mirror repeater',silver,lambda t:Vector(mirror(.995+.015*t,1)).lerp(
         Vector((s*.879,.693,1.103)),t)+Vector((0,.031*sin(pi*t),0)),.006)
    path('Hood shut line',seal,lambda t:Vector(hood(s*(.966-.067*t),t))+Vector((0,0,.001)),.0024)
    def rail(t):
        x,y,h = roof(s*.865,t)
        return (x,y,h+.041*smooth(0,.1,t)*smooth(1,.9,t))
    path('Roof rail',silver,rail,.018)
    path('Wiper',seal,lambda t:screen(True,s*(.04+.76*t),.05+.016*t,.012),.008)

group('04 Tailgate')
oval('Antenna base',black,(0,-1.314,1.496),(.036,.105,.015))
grid('Shark fin',black,32,12,lambda u,v:(.032*cos(2*pi*u)*(1-.86*v),
     -1.31+.092*sin(2*pi*u)*(1-.88*v)-.057*v,1.498+.05*v),(-1,0,0))
def spoiler(u,v):
    a = 2*u-1
    return (.634*a,-1.44-.378*v+.083*a*a,1.478-.042*a*a-.045*v+.009*sin(pi*v))
lip = grid('Roof spoiler',black,54,10,spoiler,(0,0,1))
lip.modifiers.new('Lip thickness','SOLIDIFY').thickness = .026
fillet = lip.modifiers.new('Rounded lip','BEVEL')
fillet.width,fillet.segments = .009,3
path('High mount brake lamp',stop,lambda t:Vector(spoiler(.39+.22*t,1))+Vector((0,-.002,-.013)),.009)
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
