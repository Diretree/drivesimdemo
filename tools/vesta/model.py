"""Сборка исходной сцены Vesta в Blender 4.5. Размеры в метрах, +Y вперёд."""
import bpy
import math
import numpy as np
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
frontLimit, rearLimit = axle+.862, axle+.927
roofHeight, antennaHeight = 1.526, 1.537
nose, tail, cowl = 1.707, -2.04, .903
arch = .382
car = bpy.data.collections.new('Vesta SW Cross NG')
scene.collection.children.link(car)
car['dimensions_mm'] = [round(1000*(frontLimit+rearLimit)),1785,round(1000*roofHeight)]
car['height_with_antenna_mm'] = round(1000*antennaHeight)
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
glass = material('Tint',(.019,.023,.026),.095,.135,.82,'finish')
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

def cubic(a,b,c,d,t):
    # Кривая Безье: a и d — концы, b и c задают направления касательных.
    q = 1-t
    return a*q**3+3*q*q*t*b+3*q*t*t*c+d*t**3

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

def panel_gaps(panel,distances):
    # В игре вместо тонкой кривой на окрашенной детали рисуем зазор
    # по расстоянию в метрах. Знак меняется при переходе через шов.
    data = panel.data
    uv = data.uv_layers.new(name='PanelGap',do_init=False)
    indices = np.empty(len(data.loops),dtype=np.int32)
    data.loops.foreach_get('vertex_index',indices)
    coords = np.zeros((len(indices),2),dtype=np.float32)
    coords[:,0] = distances[indices]
    uv.data.foreach_set('uv',coords.ravel())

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
    return (1.05-.059*y-.009*smooth(0,cowl,y)-.036*t-.048*t*t
            -.043*smooth(-.3,-1.62,y)-.046*smooth(-1.65,tail,y))

def setback(h):
    # Верхний угол фары уходит назад относительно нижнего. Ниже уровня
    # арки оставляем точное положение колеса и кромки подкрылка.
    return .153*smooth(.646,.953,h)

def fender_y(y,h):
    return y-setback(h)*smooth(1.038,nose,y)

def rear_tuck(h):
    # По виду в три четверти: у фонаря убираем по 56 мм с каждой
    # стороны. К основанию стекла и нижней юбке сужение уменьшается.
    return .056-.015*smooth(.976,1.083,h)-.009*smooth(.52,.3,h)

def width(y,h):
    # Изгиб листа под окнами и две встречные выштамповки дверей.
    taper = smooth(1.43,nose,y)*.43 if y>0 else smooth(1.57,-tail,-y)
    ridge = .915-.049*y-.03*taper
    shoulder = min(ridge,belt(y)-.065)
    # Бампер подворачивается к днищу. Вверху крыло переходит в капот
    # по скруглению, ниже плечевой линии сохраняем почти плоскую панель.
    bottom = .052+.031*taper
    x = .862-.053*taper-bottom*smooth(.57,.215,h)-.052*smooth(shoulder,belt(y)+.048,h)
    # По сечениям GLB боковины наиболее полные ниже ручек, а к нижней
    # кромке стекла заметно сходятся внутрь. Затухание до обеих арок.
    x += (.015*smooth(.37,.59,h)-.032*smooth(.638,.962,h))*smooth(1.34,.83,abs(y))
    x -= .024*smooth(1.59,2.025,-y)*smooth(.836,1.103,h)
    x += .012*exp(-((h-shoulder)/.088)**2)+.012*exp(-((abs(y)-axle)/.51)**2)*smooth(1,.75,h)
    # Две пары складок: от вершины вниз к арке и вверх к поясу.
    # У верхнего ребра касательная постепенно становится горизонтальной.
    front = y>0
    d = y-.556 if front else -.613-y
    t = max(0,d)
    tip = .758 if front else .814
    upper = tip + (.143 if front else .158)*(1-exp(-t/.155)) + (-.043 if front else .043)*t
    lower = tip - (.346 if front else .313)*t
    # Плавная вогнутая грань с узким нижним ребром. Глубина убывает
    # к стыку панелей; шов двери не должен повторять глубокую вмятину.
    extent = smooth(-.01,.087,d)*smooth(.582,.206,d)
    slope = smooth(lower-.021,lower+.029,h)*smooth(upper+.019,upper-.112,h)
    x -= .019*extent*slope
    x += .003*extent*exp(-((h-lower+.014)/.021)**2)
    x -= .006*smooth(.015,.23,d)*smooth(1.22,.58,d)*exp(-((h-upper+.025)/.031)**2)
    x += .004*exp(-((h-ridge)/.04)**2)*smooth(.62,.33,d)
    x -= .004*exp(-((h-.424+.024*y)/.042)**2)*smooth(1.05,.74,abs(y))
    # На самом верху крыла единая дуга кромки капота. Если продолжать
    # сюда расширение над колесом, оно даёт волну на линии разъёма.
    if y>cowl:
        edge = cubic(.8207,.822,.819,.802,(y-cowl)/(nose-cowl))
        depth = belt(y)-h
        x = mix(x,edge+.56*depth,smooth(.156,0,depth)*smooth(cowl,cowl+.15,y))
    # Мягкое ограничение ширины без плоских пятен на вершине крыла.
    x = .878 - .003*math.log1p(exp((.878-x)/.003))
    if y < -1.65:
        x -= rear_tuck(h)*((y+1.65)/(tail+1.65))**5
    return x

def side(y,h,extra=0):
    return (s*(width(y,h)+extra),fender_y(y,h),h)

def underside(y):
    # Угол съезда: бампер поднимается за задним колесом.
    return .225+.105*smooth(-1.59,-2.16,y)

def brow(a):
    # Общая линия стыка капота с решёткой и верхом фары.
    if a>1:
        return belt(nose-.84*(a-1))
    inner = .795+.01*a*a
    return mix(inner,belt(nose),smooth(.366,.933,a))

def fascia(u,h,lift=0):
    # В зоне решётки поперечная координата независима от высоты.
    # За наружным краем сот поперечник плавно разворачивается в крыло.
    a = abs(u)
    if a>1:
        y = nose-.84*(a-1)
        return (math.copysign(width(y,h)+lift,u),fender_y(y,h),h)
    x = .86*a
    if a>.8:
        # У края фары оставляем окрашенную полосу крыла. Сопряжение
        # начинается дальше от оси, чем верхний угол блока оптики.
        x = cubic(.688,.688+.172/3,width(nose,h),width(nose,h),(a-.8)/.2)
    # На виде сбоку пояс под номером выдвинут вперёд относительно
    # верхней решётки. Под фарами бампер образует выпуклую щёку.
    # Плоскость номера вынесена на 31 мм относительно пояса бампера.
    reach = frontLimit-.031-.081*smooth(.552,.718,h)-.019*smooth(.55,.325,h)
    reach -= .029*smooth(.292,.198,h)
    # Площадка знака сопряжена с поясом бампера.
    reach += .01*smooth(.32,.425,h)*smooth(.578,.508,h)*(1-smooth(.2,.44,a))
    turn = .535*a*a+.465*a**5
    # В плане капот и фары раньше огибают крыло, чем пояс бампера.
    turn += .094*smooth(.6,.775,h)*smooth(.57,.84,a)*(1-a**10)
    y = mix(reach,nose,turn)-setback(h)*smooth(.56,.94,a)
    y += .046*exp(-((h-.549)/.165)**2)*smooth(.463,.801,a)*(1-a**9)
    y += .025*smooth(.26,.44,a)*smooth(.75,.565,a)*smooth(.685,.549,h)*smooth(.224,.35,h)
    # Вогнутая площадка противотуманной фары между двумя плечами скобы.
    y -= .024*exp(-((h-.527)/.088)**2)*smooth(.543,.652,a)*smooth(.98,.826,a)
    angle = pi/2*smooth(.59,1,a)
    return (math.copysign(x+lift*sin(angle),u),y+lift*cos(angle),h)

def end(front,u,h,lift=0):
    # За единицей продолжаем оптику по боковой панели.
    if front:
        return fascia(u,h,lift)
    y = tail
    a = abs(u)
    if a>1:
        y += (a-1)*.84
        return (math.copysign(width(y,h)+lift,u),y,h)
    z = h+.026*(1-u*u)*smooth(belt(y)-.075,belt(y),h)
    inset = .009+.081*smooth(.516,.842,h)+.044*smooth(.46,.22,h)
    # Внешний край накладки под пятой дверью задаёт задний свес.
    inset += .024*smooth(.62,.465,h)+.0051-.00634*smooth(.82,.598,h)
    inset += .024*smooth(.91,belt(y),h)+.046*smooth(.47,.278,h)
    inset += .014*smooth(.56,.82,h)*smooth(.54,.91,a)
    inset += .026*(1-smooth(.348,.499,a))*smooth(.702,.786,h)*smooth(1,.955,h)
    # Ребро под надписью LADA затухает до начала рассеивателя.
    inset -= .016*exp(-((h-.973)/.019)**2)*smooth(.67,.35,a)
    reach = rearLimit+y-inset
    length = reach*(1-.245*a*a-.755*a**5)
    # Чуть выпуклая панель под фонарём распределяет поворот по дуге.
    # На обоих концах добавка и её первая производная равны нулю.
    arc = max(0,(a-.46)/.54)
    length += .007*16*arc**2*(1-arc)**2*smooth(.625,.85,h)
    w = width(y,h)
    span = w+rear_tuck(h)
    x = span*a
    if a>.56:
        # Начало дуги сохраняет ширину проёма двери. У боковины
        # dx/da = (dx/dy)·(dy/da), поэтому блик не ломается на стыке.
        slope = (width(y+.001,h)-w)/.001
        tangent = slope*reach*(2*.245+5*.755)
        x = cubic(span*.56,span*(.56+.44/3),w-tangent*.44/3,w,(a-.56)/.44)
    angle = pi/2*smooth(.62,1,a)
    return (math.copysign(x+lift*sin(angle),u),y-length-lift*cos(angle),z)

def pillar(front,t):
    return (cubic(cowl,.691,.392,.082,t) if front else
            cubic(tail,-1.842,-1.623,-1.414,t))

def roof_edge(y):
    # Сечения Vesta.glb после совмещения осей и нормировки по высоте.
    # Гребень примерно на 390 мм позади середины базы. Дальше к спойлеру
    # дуга переходит в почти прямой скат, спереди — в лобовое стекло.
    dy = y+.403
    drop = .212*dy*dy if dy>0 else .109*dy*dy-.109*min(0,dy+.59)**2
    return roofHeight-.044-drop

def roof_width(y):
    # Полуширина в плоскости крыши. К пятой двери сходятся и рейлинги,
    # и боковины, и кромки спойлера. У стекла сзади остаётся около 1,08 м.
    return .592-.05*smooth(-.57,-1.49,y)-.02*smooth(-.22,.31,y)

def cabin(u,y,t,extra=0):
    # Почти прямая образующая задней стойки, небольшая выпуклость у дверей.
    bow = mix(.065,.036,smooth(-1.26,-1.76,y))
    x = mix(width(y,belt(y)),roof_width(y),t)+bow*t*(1-t)
    blend = t+mix(.69*t**4,.14*t,smooth(-1.35,-1.65,y))*(1-t)
    blend += .19*t*(1-t)*smooth(-.21,.489,y)
    # После стыка с крышей плавно уменьшаем наклон верхней границы
    # сечения, чтобы не получить излом на рамке передней двери.
    start = pillar(True,1)
    along = y if y<=start else start+.088*(1-exp(-(y-start)/.088))
    return (u*(x+extra),y,mix(belt(y),roof_edge(along),blend))

def screen(front,u,t,lift=0):
    y = pillar(front,t)
    x,_,z = cabin(u,y,t)
    shift = ((.202-.074*t)*(1-u*u) if front else
             mix(end(False,u,belt(tail))[1]-tail,-.084*(1-u*u),t))
    if not front:
        x += (end(False,u,belt(tail))[0]-u*width(tail,belt(tail)))*(1-t)
    return (x,y+shift+(lift if front else -lift),z+mix(.026,.044,t)*(1-u*u))

def roof(u,v):
    y = mix(pillar(False,1),pillar(True,1),v)
    return (roof_width(y)*u,mix(screen(False,u,1)[1],screen(True,u,1)[1],v),roof_edge(y)+.044*(1-u*u))

def hood(u,v):
    a = abs(u)
    x0,y0,z0 = screen(True,u,0)
    x1,y1,z1 = fascia(u,brow(a),.025*(1-smooth(.591,.86,a)))
    # У передней кромки касательная поворачивает вниз. Пара рёбер
    # расходится к ветровому стеклу и затухает до перегиба капота.
    bow = 1-smooth(.583,.919,a)
    y = mix(y0,y1,v)+(y1-y0)*.77*(1-v)*v**4*bow
    z = cubic(z0,z0-.033,z1+.123,z1,v)
    x = mix(x0,x1,v)
    rail = .676-.124*v
    folds = .018*smooth(rail-.049,rail+.035,a)*(1-smooth(rail+.038,.96,a))
    folds -= .004*exp(-((a-rail+.023)/.034)**2)
    z += folds*smooth(0,.23,v)*smooth(.953,.64,v)
    # Стык с боковиной совпадает по всей длине, включая начало арки.
    f = smooth(.746,1,a)
    along = mix(cowl,nose,v)
    x += u*f*(width(along,belt(along))-mix(width(cowl,belt(cowl)),width(nose,belt(nose)),v))
    y += f*(fender_y(along,belt(along))-mix(cowl,fender_y(nose,belt(nose)),v))
    z += f*(belt(along)-cubic(belt(cowl),belt(cowl)-.033,belt(nose)+.123,belt(nose),v))
    return (x,y,z)

def hood_joint(v):
    return .938-.081*v**1.5-.029*(1-v)**12

group('01 Body')
hoodCols,hoodRows = 96,32
bonnet = grid('Hood',pearl,hoodCols,hoodRows,lambda u,v:hood(2*u-1,v),(0,0,1),1)
panel_gaps(bonnet,np.array([.81*(abs(2*i/hoodCols-1)-hood_joint(j/hoodRows))
            for j in range(hoodRows+1) for i in range(hoodCols+1)]))
def hood_hem(u,v):
    a = 2*u-1
    # Скруглённый нижний подворот капота над фарами и решёткой.
    height = brow(abs(a))-.016*v
    return fascia(a,height,.025*(1-smooth(.591,.86,abs(a)))*(1-v**3))
grid('Hood hem',pearl,128,8,hood_hem,(0,1,-1))
grid('Black roof',black,30,22,lambda u,v:roof(2*u-1,v),(0,0,1),1)
# Передние углы защиты заканчиваются внутри скруглённого бампера.
box('Undertray',seal,(0,.068,.243),(1.24,3.556,.08),.035)
for front in (True,False):
    out = (0,1 if front else -1,0)
    y = nose if front else tail
    grid('Front fascia' if front else 'Tailgate',pearl,72,37,
         lambda u,v:end(front,2*u-1,mix(underside(y)+.008,brow(abs(2*u-1)) if front else belt(y),v)),out,1)
    def skirt(u,v):
        a = abs(2*u-1)
        if front:
            top = .297+.036*smooth(.443,.737,a)
            return fascia(2*u-1,mix(underside(y)-.004,top,v),.009)
        # Один лист от ступеньки до арки. У края глубина и высота
        # совпадают с боковой обшивкой, чтобы не было второго ребра.
        top = .578-.132*smooth(.607,1,a)
        depth = .009+(.005+.003*sin(pi*v))*smooth(1,.74,a)
        low = mix(.303,underside(y)-.004,smooth(.74,1,a))
        return end(False,2*u-1,mix(low,top,v),depth)
    grid('Lower valance',trim,108 if front else 144,16,skirt,out)
    def apron(u,v):
        x,y1,z = skirt(u,0)
        return (x*(1-.28*v),mix(y1,1.704 if front else -1.684,v),mix(z,.225,v))
    grid('Bumper underside',seal,108,2,apron,(0,0,-1))
    grid('Glazing frit',black,64,24,lambda u,v:screen(front,2*u-1,v),out)
    glassWidth = .931 if front else .956
    grid('Windshield' if front else 'Rear glass',glass,64,26,
         lambda u,v:screen(front,(2*u-1)*(glassWidth-.053*(2*v-1)**8),mix(.045,.852,v),.004),out)
    for s in (-1,1):
        grid('Screen surround',pearl,6,36,lambda u,v:screen(front,s*mix(glassWidth+.004-.018*v,1,u),
             v,.006*(1-u)),out)
        if not front:
            grid('Spoiler return',black,10,5,lambda u,v:screen(False,s*mix(.912,1,u),
                 .69+.16*v,.009),out)

for s in (-1,1):
    group('02 Left side' if s<0 else '03 Right side')
    out = (s,0,0)
    doors = []
    breaks = [tail,-axle-arch,-axle+arch,axle-arch,axle+arch,nose]
    for j,(a,b) in enumerate(zip(breaks,breaks[1:])):
        def sheet(u,v):
            # Равномерный угловой шаг на дуге уменьшает вытягивание
            # треугольников у вертикальных концов арки.
            if j%2:
                u = .5-.5*cos(pi*u)
            y = mix(a,b,u)
            # Совпадающие ряды вершин по обе стороны стыка устраняют
            # светлые щели на крыльях, особенно заметные на выштамповке.
            low = radius+arch*sqrt(4*u*(1-u)) if j%2 else radius
            return side(y,mix(low,belt(y),v))
        columns = int((b-a)*83)+6
        panel = grid(['Rear corner','Rear quarter','Doors','Front fender','Front corner'][j],
                     pearl,columns,62,sheet,out)
        # Нормаль берём с непрерывной поверхности. У края арки шаг сетки
        # резко меняет направление, усреднение по граням давало полоску.
        normals = []
        for vert in panel.data.vertices:
            x,_,h = vert.co
            u = (vert.index%(columns+1))/columns
            y = mix(a,b,.5-.5*cos(pi*u) if j%2 else u)
            e = .002
            dy = Vector(side(y+e,h))-Vector(side(y-e,h))
            dz = Vector(side(y,h+e))-Vector(side(y,h-e))
            normals.append(s*dy.cross(dz).normalized())
        panel.data.normals_split_custom_set_from_vertices(normals)
        if j in (1,2,3):
            doors.append(panel)
        if not j%2:
            def rocker(u,v):
                y = mix(a,b,u)
                join = smooth(-1.78,tail,y)
                high = mix(.397-.034*y,.446,join)
                depth = mix(.007+.009*sin(pi*v),.009,join)
                return side(y,mix(underside(y)-.003-.001*join,high,v),depth)
            grid('Rocker',trim,44,16 if j==0 else 10,rocker,out)
    # Сзади юбка и боковая накладка теперь сходятся по одной кромке.
    def corner(u,v):
        low = underside(nose)-.003
        a = side(nose,mix(low,.324,v),.007+.009*sin(pi*v))
        b = fascia(s,mix(low-.001,.324,v),.009)
        return Vector(a).lerp(Vector(b),u)
    grid('Bumper corner',trim,1,16,corner,(s,1,0))
    for wheel_y in (-axle,axle):
        def flare(t,v):
            angle = mix(-.25,pi+.25,t)
            r = arch-.009+(.072 if wheel_y<0 else .064)*v
            y = wheel_y+r*cos(angle)
            h = max(.225,radius+r*sin(angle))
            return (s*min(.8925,width(y,h)+.004+.014*sin(pi*v)+.009*(1-v)),y,h)
        grid('Cross arch',trim,96,10,flare,out)
        def liner(u,v):
            x,y,z = flare(u,0)
            return (mix(x,s*.612,v),y,z)
        grid('Arch return',rubber,96,2,liner,(0,0,-1))
        grid('Wheel well',seal,60,1,lambda u,v:(s*.612,liner(u,1)[1],mix(.227,liner(u,1)[2],v)),out)
    pillars = grid('Pillars',pearl,128,40,lambda u,v:cabin(
        s,mix(pillar(False,v),pillar(True,v),u),v),out)
    for w in range(-1,3):
        def window(u,v):
            frame = w<0
            t = mix(.003,.815,v) if frame else mix(.036,.784,v)
            a = -1.688+.457*t+.108*(1-v)**12
            # Сначала задаём высоту стекла, затем берём на этой же
            # высоте точку стойки. Вверху дуга плавно переходит в крышу.
            # В конце дуги скорость подъёма падает до нуля, иначе
            # в месте выхода на горизонталь получается острый угол.
            rounded = v+v**10*(1-v)
            top = mix(.003,.815,rounded) if frame else mix(.036,.784,rounded)
            b = pillar(True,top)-.105-.042*v**4-.034*v**14-.03*(1-v)**8
            if not frame:
                a = [a+.024,-1.002+.131*v**2.6,-.097-.068*t][w]
                b = [-1.177+.304*t,-.265-.028*t,b-.024][w]
            y = mix(a,b,u)
            t = mix(t,top,smooth(-.32,-.115,y))
            t -= .019*v**4*smooth(-.7,-1.28,y)
            return cabin(s,y,t,.005 if frame else .011)
        grid(['Quarter glass','Rear door glass','Front door glass','B and C pillars'][w],
             seal if w<0 else glass,54,24,window,out)
        if w<0:
            path('Window sill',seal,lambda t:window(t,0),.005)
    grid('Floating roof',black,28,8,lambda u,v:cabin(s,mix(pillar(False,.69+.145*v),-1.175,u),
         .69+.145*v-.055*u*v,.006),out)
    # Профиль с фото справа: центры осей x≈372 и 1587 при базе 2635 мм.
    # Задняя дверь уходит за арку, огибает её и замыкается на пороге.
    def door_joint(t,door):
        if door==0:
            if t<.44:
                q = t/.44
                y = cubic(-1.167,-1.277,-1.233,-1.08,q)
                h = cubic(belt(-1.167),1.032,.897,.737,q)
            else:
                q = (t-.44)/.56
                y = cubic(-1.08,-.891,-.746,-.618,q)
                h = cubic(.737,.541,.334,.334,q)
        else:
            a,b = (-.184,-.144) if door==1 else (cowl-.045,.849)
            y = cubic(a,a+.037,b+.036,b,t)
            h = mix(belt(a),.324-.018*b,t)
        # Шов следует и по чёрной накладке ниже окрашенного листа.
        high,low = .397-.034*y,underside(y)-.003
        cover = (.007+.009*sin(pi*(h-low)/(high-low)))*smooth(high+.004,high-.004,h)
        return side(y,h,.0017+cover)
    seams = []
    for door in range(3):
        points = [door_joint(i/160,door) for i in range(161)]
        cut = next(i for i,(_,y,h) in enumerate(points) if h < .397-.034*y)
        line('Door gap',seal,points[:cut+1],.002)['studio_only'] = True
        line('Rocker gap',seal,points[cut-1:],.002)
        seams.append(np.array(points[:cut+1][::-1]))
    for panel in doors:
        _,ys,hs = np.array([v.co[:] for v in panel.data.vertices]).T
        # Знак чередуется, чтобы между соседними дверями не возникало
        # ложного нуля. Поправка за наклон сохраняет толщину на диагонали.
        gaps = []
        for i,curve in enumerate(seams):
            _,y,h = curve.T
            scale = np.hypot(1,np.gradient(y,h))
            gaps.append((-1)**i*(ys-np.interp(hs,h,y))/np.interp(hs,h,scale))
        closest = np.argmin(np.abs(gaps),axis=0)
        panel_gaps(panel,np.choose(closest,gaps))
    path('B pillar joint',trim,lambda t:cabin(s,-.184-.055*t,t*.889,.009),.002)
    def pillar_joint(t):
        y = pillar(True,t)
        # Аналогичный загиб у переднего верхнего угла окна.
        y -= .045+.046*(t/.848)**5
        return cabin(s,y,t,.002)
    # Обвод двери идёт по возрастанию Y от задней стойки к передней.
    frame = [cabin(s,-1.167+.253*t,.817*t,.01) for t in np.linspace(0,1,37)]
    frame += [cabin(s,mix(-.914,pillar_joint(.848)[1],t),
                    .889-.041*t**5-.072*(1-t)**9,.002) for t in np.linspace(0,1,65)[1:]]
    frame += [pillar_joint(t) for t in np.linspace(.848,0,65)[1:]]
    line('Door frame',seal,frame,.002)['studio_only'] = True
    _,y,h = np.array(frame).T
    _,ys,hs = np.array([v.co[:] for v in pillars.data.vertices]).T
    slope = np.interp(ys,y,np.gradient(h,y))
    # За концами продолжаем касательную ниже поясной линии.
    extra = ys-np.clip(ys,y[0],y[-1])
    panel_gaps(pillars,(hs-np.interp(ys,y,h)-extra*slope)/np.hypot(1,slope))
    for y in (-.997,.021):
        h = belt(y)-.108
        oval('Handle pocket',pearl,side(y,h,.001),(.012,.069,.035))
        oval('Recess shadow',trim,side(y,h-.005,.007),(.009,.051,.021))
        box('Handle',pearl,side(y,h+.003,.006),(.031,.207,.034),.015)
        box('Handle joint',trim,side(y-.071,h+.003,.0208),(.003,.003,.025))
    path('Sill insert',seal,lambda t:side(mix(-.618,.849,t),.324-.018*mix(-.618,.849,t),.016),.002)
    if s>0:
        line('Fuel door',trim,[side(-1.49+.111*math.copysign(abs(cos(a))**.35,cos(a)),
             .884+.082*math.copysign(abs(sin(a))**.35,sin(a)),.001) for a in [i*pi/24 for i in range(48)]],.0018,True)
    # Положение корпусов по стойке и ширина с зеркалами около 1,96 м.
    oval('Mirror stalk',black,(s*.814,.638,1.03),(.098,.069,.026))
    def mirror(u,v):
        a = 2*pi*u
        r = 1-.19*v*v
        return (s*(.887+.092*math.copysign(abs(cos(a))**.61,cos(a))*r),
                .552+.153*v-.023*(cos(a)+1),1.086+.06*math.copysign(abs(sin(a))**.81,sin(a))*r)
    grid('Mirror housing',black,48,8,mirror,(-s,0,0))
    for v,mat in [(0,glass),(1,black)]:
        grid('Mirror face',mat,48,8,lambda u,t:Vector(mirror(u,v)).lerp(
            Vector((s*.887,.529+.153*v,1.086)),t)+Vector((0,(2*v-1)*.033*t*(2-t),0)),(0,2*v-1,0))
    path('Mirror repeater',silver,lambda t:Vector(mirror(.995+.015*t,1)).lerp(
         Vector((s*.86,.691,1.079)),t)+Vector((0,.029*sin(pi*t),0)),.005)
    path('Hood shut line',seal,lambda t:Vector(hood(s*hood_joint(t),t))+
         Vector((0,0,.0015)),.0023,80)['studio_only'] = True
    oval('Washer nozzle',seal,hood(s*.44,.114),(.009,.013,.006),12)
    def rail(t):
        x,y,h = roof(s*.865,t)
        return (x,y,h+.029*smooth(0,.153,t)*smooth(1,.804,t))
    path('Roof rail',silver,rail,.012,64)
    path('Wiper',seal,lambda t:screen(True,s*(.04+.76*t),.05+.016*t,.012),.008)

group('04 Tailgate')
def crown(y):
    # На продольной оси крыши стекло сдвигает оба края сетки по Y.
    a,b = pillar(False,1),pillar(True,1)
    return roof_edge(mix(a,b,(y-a+.084)/(b+.128-a+.084)))+.044
base = oval('Antenna base',black,(0,-1.314,crown(-1.314)),(.036,.105,.012))
base.rotation_euler.x = math.atan((crown(-1.209)-crown(-1.419))/.21)
def fin(u,v):
    y = -1.31+.092*sin(2*pi*u)*(1-.88*v)-.057*v
    return (.032*cos(2*pi*u)*(1-.86*v),y,mix(crown(y)-.004,antennaHeight,v))
grid('Shark fin',black,32,12,fin,(-1,0,0))
def spoiler(u,v):
    a = 2*u-1
    y = mix(pillar(False,1),-1.683,v)
    return (roof_width(y)*a*(1-.022*v*v),y-(.084+.01*v)*(1-a*a),
            roof_edge(y)+.044*(1-a*a)-.006*v**4)
lip = grid('Roof spoiler',black,54,10,spoiler,(0,0,1))
lip.modifiers.new('Lip thickness','SOLIDIFY').thickness = .038
fillet = lip.modifiers.new('Rounded lip','BEVEL')
fillet.width,fillet.segments = .009,3
for s in (-1,1):
    def support(u,v):
        # Чёрная полоса от форточки к стеклу и боковая опора спойлера.
        t = .69+.31*u
        a = Vector(cabin(s,pillar(False,t),t,.002))
        b = Vector(spoiler(.5+s*.497,1-u))
        b.z -= .033-.028*u
        p = a.lerp(b,v)
        p.x -= s*.026*v*(1-v)
        return p
    grid('D pillar cap',black,18,6,support,(s,0,0))
    # Под торцом спойлера закрываем и боковую грань до стекла.
    grid('D pillar return',seal,12,4,lambda u,v:support(0,u).lerp(
        Vector(screen(False,s*(.998-.148*u),.69,.006)),v),(0,-1,0))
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
