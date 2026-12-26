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
    return 1.052-.057*y-.026*t-.034*t*t-.087*smooth(-1.65,tail,y)

def width(y,h):
    # Изгиб листа под окнами и две встречные выштамповки дверей.
    taper = smooth(1.57,nose if y>0 else -tail,abs(y))
    ridge = .915-.049*y-.03*taper
    shoulder = min(ridge,belt(y)-.065)
    # Бампер подворачивается к днищу. Вверху крыло переходит в капот
    # по скруглению, ниже плечевой линии сохраняем почти плоскую панель.
    bottom = .052+.031*taper
    x = .862-.053*taper-bottom*smooth(.57,.215,h)-.052*smooth(shoulder,belt(y)+.048,h)
    x -= .017*smooth(cowl,1.3,y)*smooth(belt(y)-.055,belt(y)+.006,h)
    x -= .024*smooth(1.59,2.025,-y)*smooth(.836,1.103,h)
    x += .012*exp(-((h-shoulder)/.088)**2)+.012*exp(-((abs(y)-axle)/.51)**2)*smooth(1,.75,h)
    # Две пары складок: от вершины вниз к арке и вверх к поясу.
    # У верхнего ребра касательная постепенно становится горизонтальной.
    front = y>0
    d = y-.522 if front else -.646-y
    t = max(0,d)
    tip = .755 if front else .806
    upper = tip + (.103 if front else .13)*(1-exp(-t/.119)) + (-.03 if front else .059)*t
    lower = tip - (.37 if front else .31)*t
    extent = smooth(-.012,.052,d)*smooth(.64,.29,d)
    split = upper-.038-.25*max(0,t-.218)
    relief = smooth(lower-.032,lower+.026,h)*smooth(upper+.02,upper-.024,h)
    x -= extent*relief*(.009+.017*smooth(split+.017,split-.055,h))
    x += .005*extent*exp(-((h-lower+.022)/.02)**2)
    # Верхний кант продолжается над колесом и исчезает у оптики.
    x -= .009*smooth(.1,.34,d)*smooth(1.27,.64,d)*exp(-((h-upper+.02)/.022)**2)
    x += .005*exp(-((h-ridge)/.032)**2)*smooth(.62,.33,d)
    # Излом заднего крыла от верхней кромки арки к нижнему краю фонаря.
    x -= .014*smooth(1.46,1.87,-y)*exp(-((h-.72+.32*(y+1.57))/.048)**2)
    x -= .013*exp(-((h-.424+.024*y)/.029)**2)*smooth(1.05,.74,abs(y))
    # Мягкое ограничение ширины без плоских пятен на вершине крыла.
    return .878 - .003*math.log1p(exp((.878-x)/.003))

def side(y,h,extra=0):
    return (s*(width(y,h)+extra),y,h)

def underside(y):
    # Угол съезда: бампер поднимается за задним колесом.
    return .225+.105*smooth(-1.59,-2.16,y)

def end(front,u,h,lift=0):
    # Торец плавно поворачивает в крыло: на краю dx/du = 0. Продлеваем
    # параметр за единицу для оптики, которая заходит на боковую панель.
    y = nose if front else tail
    a = abs(u)
    sign = 1 if front else -1
    if a>1:
        y -= sign*(a-1)*.84
        return (math.copysign(width(y,h)+lift,u),y,h)
    x = u*(1+a**8*(1-a))
    z = h+.026*(1-u*u)*smooth(belt(y)-.075,belt(y),h)
    if front:
        inset = .047+.048*smooth(.65,.902,h)+.044*smooth(.42,.215,h)
        inset += .018*smooth(.79,.88,h)+.017*smooth(.415,.228,h)
        inset -= .019*exp(-((h-.53)/.071)**2)*smooth(.33,.68,a)
        # Выемка под верхнюю решётку и плавный подъём к краям капота.
        z -= .072*(1-smooth(.417,.951,a))*smooth(.71,belt(y),h)
    else:
        inset = .009+.081*smooth(.576,.758,h)+.044*smooth(.46,.22,h)
        # Внешний край накладки под пятой дверью задаёт задний свес.
        inset += .024*smooth(.62,.465,h)+.0051
        inset += .024*smooth(.91,belt(y),h)+.046*smooth(.47,.278,h)
        inset += .014*smooth(.56,.82,h)*smooth(.54,.91,a)
        inset += .026*(1-smooth(.348,.499,a))*smooth(.702,.786,h)*smooth(1,.955,h)
        inset -= .016*exp(-((h-.973)/.019)**2)
    length = ((2.185-y if front else 2.26+y)-inset)*(1-.245*a*a-.755*a**5)
    angle = pi/2*smooth(.56,1,a)
    return (x*width(y,h)+math.copysign(lift*sin(angle),u),y+sign*(length+lift*cos(angle)),z)

def pillar(front,t):
    return cowl-.65*t-.254*t*t if front else tail+.414*t+.119*t*t

def roof_edge(y):
    return 1.478-.037*(y+.487)**2

def cabin(u,y,t,extra=0):
    x = mix(width(y,belt(y)),.608,t)+.15*t*(1-t)
    blend = t+.78*t**3*(1-t)
    return (u*(x+extra),y,mix(belt(y),roof_edge(y),blend))

def screen(front,u,t,lift=0):
    y = pillar(front,t)
    x,_,z = cabin(u,y,t)
    shift = ((.166-.038*t)*(1-u*u) if front else
             mix(end(False,u,belt(tail))[1]-tail,-.121*(1-u*u),t))
    if not front:
        x += (end(False,u,belt(tail))[0]-u*width(tail,belt(tail)))*(1-t)
    return (x,y+shift+(lift if front else -lift),z+mix(.026,.044,t)*(1-u*u))

def roof(u,v):
    y = mix(pillar(False,1),pillar(True,1),v)
    return (.608*u,mix(screen(False,u,1)[1],screen(True,u,1)[1],v),roof_edge(y)+.044*(1-u*u))

def hood(u,v):
    y = mix(cowl,nose,v)
    ridge = (.018*exp(-((abs(u)-.73)/.093)**2)+.012*(1-u*u))*sin(v*pi)
    ridge += .017*(1-abs(u)**14)*sin(pi*v)**2
    tip = end(True,u,belt(nose))
    lip = tip[2]-belt(nose)-.026*(1-u*u)
    return (u*width(y,belt(y))+v*(tip[0]-u*width(nose,belt(nose))),
            mix(screen(True,u,0)[1],tip[1],v)+.24*v**8*(1-v)*(1-u*u),
            belt(y)+.026*(1-u*u)+ridge+lip*v**3+.026*v**3*(1-v**9)*(1-u*u))

group('01 Body')
grid('Hood',pearl,56,20,lambda u,v:hood(2*u-1,v),(0,0,1),1)
grid('Black roof',black,30,22,lambda u,v:roof(2*u-1,v),(0,0,1),1)
box('Undertray',seal,(0,.151,.243),(1.24,3.722,.08),.035)
for front in (True,False):
    out = (0,1 if front else -1,0)
    y = nose if front else tail
    grid('Front fascia' if front else 'Tailgate',pearl,72,37,
         lambda u,v:end(front,2*u-1,mix(underside(y)+.008,belt(y),v)),out,1)
    def skirt(u,v):
        a = abs(2*u-1)
        top = (.345+.174*smooth(.72,.49,a)-.021*smooth(.86,1,a) if front else
               .557+.017*smooth(.432,.67,a)-.128*smooth(.666,1,a))
        return end(front,2*u-1,mix(underside(y)-.004,top,v),.009)
    grid('Lower valance',trim,108,16,skirt,out)
    def apron(u,v):
        x,y1,z = skirt(u,0)
        return (x*(1-.18*v),mix(y1,1.94 if front else -1.684,v),mix(z,.225,v))
    grid('Bumper underside',seal,108,2,apron,(0,0,-1))
    grid('Glazing frit',black,64,24,lambda u,v:screen(front,2*u-1,v),out)
    grid('Windshield' if front else 'Rear glass',glass,64,26,
         lambda u,v:screen(front,(2*u-1)*(.956-.053*(2*v-1)**8),mix(.045,.852,v),.004),out)
    for s in (-1,1):
        grid('Screen surround',pearl,6,36,lambda u,v:screen(front,s*mix(.96-.018*v,1,u),
             v,.006*(1-u)),out)
        if not front:
            grid('Spoiler return',black,10,5,lambda u,v:screen(False,s*mix(.912,1,u),
                 .69+.145*v,.009),out)

for s in (-1,1):
    group('02 Left side' if s<0 else '03 Right side')
    out = (s,0,0)
    breaks = [tail,-axle-arch,-axle+arch,axle-arch,axle+arch,nose]
    for j,(a,b) in enumerate(zip(breaks,breaks[1:])):
        def sheet(u,v):
            y = mix(a,b,u)
            low = radius+arch*sqrt(4*u*(1-u)) if j%2 else underside(y)+.007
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
            def rocker(u,v):
                y = mix(a,b,u)
                high = .39-.034*y-.013*smooth(1.65,2.04,-y)
                return side(y,mix(underside(y)-.003,high,v),.007+.009*sin(pi*v))
            grid('Rocker',trim,44,10,rocker,out)
    for front in (False,True):
        y = nose if front else tail
        def corner(u,v):
            low,high = underside(y)-.003,.324 if front else .446
            a = side(y,mix(low,high,v),.007+.009*sin(pi*v))
            b = end(front,s,mix(low-.001,high,v),.009)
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
            b = pillar(True,t)-.062-.122*v**6-.062*(1-v)**8
            if not frame:
                a = [a+.026,-1.052+.24*t-.041*sin(pi*t),-.145-.071*t][w]
                b = [-1.211+.358*t-.048*sin(pi*t),-.297-.042*t,b-.027][w]
            y = mix(a,b,u)
            t -= .094*v**3*smooth(-.165,.42,y)+.056*v**4*smooth(-.74,-1.31,y)
            return cabin(s,y,t,.005 if frame else .011)
        grid(['Quarter glass','Rear door glass','Front door glass','B and C pillars'][w],
             seal if w<0 else glass,54,24,window,out)
        if w<0:
            path('Window sill',seal,lambda t:window(t,0),.005)
    grid('Floating roof',black,28,8,lambda u,v:cabin(s,mix(pillar(False,.69+.145*v),-1.11,u),
         .69+.145*v-.038*u*v,.006),out)
    for seam in (-1.194,-.205,.832):
        def gap(t):
            y = seam+(.53*(1-t)**1.37-.026*sin(pi*t) if seam < -1 else .022*sin(t*pi))
            return side(y,mix(.389-.034*y,belt(y),t),.0016)
        path('Door gap',seal,gap,.0022,102)
    path('B pillar joint',trim,lambda t:cabin(s,-.205-.07*t,t,.008),.0023)
    # Верхний стык плавно поворачивает вниз и идёт вдоль передней стойки.
    path('Door frame',seal,lambda t:cabin(s,mix(-.874,.015,t),.908-.023*t**7-.093*(1-t)**9,.002),.0024)
    def pillar_joint(t):
        y = pillar(True,t)
        # Аналогичный загиб у переднего верхнего угла окна.
        y -= .045+.042*(t/.885)**8
        return cabin(s,y,t,.002)
    path('A pillar joint',seal,lambda t:pillar_joint(.885*t),.0024)
    path('Rear pillar joint',seal,lambda t:cabin(s,-1.194+.32*t,.815*t,.013),.002)
    for y in (-1.026,-.005):
        h = belt(y)-.083
        oval('Handle pocket',pearl,side(y,h,.001),(.012,.069,.035))
        oval('Recess shadow',trim,side(y,h-.005,.007),(.009,.051,.021))
        box('Handle',pearl,side(y,h+.003,.016),(.031,.207,.034),.015)
        box('Handle joint',trim,side(y-.071,h+.003,.0308),(.003,.003,.025))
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
    oval('Washer nozzle',seal,hood(s*.44,.114),(.009,.013,.006),12)
    def rail(t):
        x,y,h = roof(s*.865,t)
        return (x,y,h+.0408*smooth(0,.1,t)*smooth(1,.9,t))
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
