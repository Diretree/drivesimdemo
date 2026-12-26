"""Профили колеса в плоскости (ширина, радиус). Общие данные для четырёх колёс."""
group('08 Wheel FR')
brake = material('Rotor',(.062,.065,.069),.43,.57,.07,'finish')

def wheel(x,r,a):
    return (x,r*cos(a),r*sin(a))

def lathe(name,mat,profile,count=96):
    points = [wheel(x,r,i*2*pi/count) for x,r in profile for i in range(count)]
    faces = []
    for j in range(len(profile)-1):
        for i in range(count):
            a,b = j*count+i,j*count+(i+1)%count
            faces.append((a,b,b+count,a+count))
    return mesh(name,points,faces,mat)

# 17 дюймов — посадочный диаметр. Видимая закраина выступает выше
# посадки, на боковом фото её диаметр составляет около 74% колеса.
lipRadius = .235
lathe('205-50 R17',rubber,[(-.086,.208),(-.1025,.26),(-.101,.29),(-.094,.308),
      (-.08,.316),(-.07,radius),(-.054,radius),(-.052,.314),(-.049,.314),(-.047,radius),
      (-.021,radius),(-.019,.314),(-.016,.314),(-.014,radius),(.014,radius),(.016,.314),
      (.019,.314),(.021,radius),(.047,radius),(.049,.314),(.052,.314),(.054,radius),
      (.07,radius),(.08,.316),(.094,.308),(.101,.29),(.1025,.271),(.101,.251),(.094,.232),(.088,.216)])
lathe('Bead',seal,[(.099,.244),(.1,.24),(.097,.236),(.095,.232)])
lathe('Rim',black,[(-.082,.218),(.085,.218),(.094,.235),(.098,.236),(.098,.221),(.087,.205),(-.082,.205)])
lathe('Machined lip',silver,[(.098,.235),(.1,.234),(.1,.232),(.098,.231)])
lathe('Brake disc',brake,[(.027,.001),(.027,.151),(.045,.151),(.045,.001)])
lathe('Bell',trim,[(.046,.082),(.062,.074),(.062,.001)])
lathe('Hub',black,[(.052,.073),(.076,.071),(.089,.057),(.09,.001)])
line('Hub badge',chrome,[(.094,.019*cos(i*pi/16),.009*sin(i*pi/16)) for i in range(32)],.0013,True)
line('Hub emblem',silver,[(.095,y,z) for y,z in [(-.01,-.004),(-.003,0),(-.003,.006),(.006,0),(0,0),(.008,-.004)]],.0012)
for i in range(4):
    a = pi/4+i*pi/2
    oval('Bolt socket',seal,wheel(.09,.043,a),(.005,.013,.013),14)
    oval('Lug',silver,wheel(.095,.043,a),(.005,.007,.007),6)
for i in range(5):
    a = 2*pi*i/5+pi/2
    # Каждая пара проточенных граней соединяется у ступицы. Ширина
    # проточки увеличивается около обода, углубление остаётся чёрным.
    def blade(u,v):
        r = mix(.064,lipRadius-.002,v)
        edge = .107+.106*smooth(0,.53,v)-.055*smooth(.735,.819,v)
        angle = a+sign*mix(edge,.36-.034*v-.04*(1-v)**8,u)
        return wheel(.092+.006*sin(pi*v)+.008*v,r,angle)
    for sign in (-1,1):
        ob = grid('Diamond-cut spoke',silver,4,16,blade,(1,0,0))
        mod = ob.modifiers.new('Cast depth','SOLIDIFY')
        mod.thickness = .029
        mod.material_offset = mod.material_offset_rim = 1
        ob.data.materials.append(black)
        grid('Cast flank',black,3,14,lambda u,v:wheel(.09+.006*sin(pi*v)+.005*v-.012*u,
             mix(.059,.232,v),a+sign*(.32+.20*u)),(1,0,0))
        grid('Inner lip',black,3,14,lambda u,v:wheel(.087+.005*v-.01*u,
             mix(.072,.232,v),a+sign*(.178-.104*u)),(1,0,0))
    grid('Fork',silver,8,4,lambda u,v:wheel(.092+.002*v,mix(.064,.077,v),
         a+(2*u-1)*mix(.32,.147,v)),(1,0,0))
    grid('Spoke end',silver,12,3,lambda u,v:wheel(.1,mix(.212,.233,v),
         a+pi/5+(2*u-1)*mix(.126,.196,v)),(1,0,0))
for i in range(72):
    a = i*2*pi/72
    for sign in (-1,1):
        line('Tread',seal,[wheel(sign*x,r,a+shift) for x,r,shift in (
            (.026,.318,0),(.077,.316,.025),(.092,.31,.033),(.1,.294,.038))],.0017)

# В исходнике все колёса можно править совместно. В движок вывозим одно,
# остальные три экземпляра получат независимые трансформы подвески PhysX.
prototype = layer
for side_id,y in [('FL',axle),('RL',-axle),('RR',-axle)]:
    group('08 Wheel '+side_id)
    for original in prototype.objects:
        ob = original.copy()
        layer.objects.link(ob)
        if side_id.endswith('L'):
            ob.rotation_euler.z = pi
            ob.location.x *= -1
            ob.location.y *= -1
        ob.location += Vector((track/2 if side_id.endswith('R') else -track/2,y,radius))
for ob in prototype.objects:
    ob.location += Vector((track/2,axle,radius))
