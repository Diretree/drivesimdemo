"""Профили колеса в плоскости (ширина, радиус). Общие данные для четырёх колёс."""
group('08 Wheel FR')
brake = material('Rotor',(.17,.18,.19),.39,.66,.12,'finish')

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

lathe('205-50 R17',rubber,[(-.086,.208),(-.1025,.26),(-.101,.29),(-.094,.308),
      (-.08,.316),(-.07,radius),(-.054,radius),(-.052,.314),(-.049,.314),(-.047,radius),
      (-.021,radius),(-.019,.314),(-.016,.314),(-.014,radius),(.014,radius),(.016,.314),
      (.019,.314),(.021,radius),(.047,radius),(.049,.314),(.052,.314),(.054,radius),
      (.07,radius),(.08,.316),(.094,.308),(.101,.29),(.1025,.262),(.099,.242),(.088,.214)])
lathe('Bead',seal,[(.098,.246),(.101,.24),(.099,.233),(.095,.23)])
lathe('Rim',black,[(-.082,.218),(.089,.218),(.096,.215),(.096,.201),(.089,.195),(-.082,.195)])
lathe('Machined lip',silver,[(.096,.216),(.098,.213),(.098,.207),(.096,.204)])
lathe('Brake disc',brake,[(.027,.001),(.027,.151),(.045,.151),(.045,.001)])
lathe('Bell',trim,[(.046,.082),(.062,.074),(.062,.001)])
lathe('Hub',black,[(.056,.058),(.081,.057),(.09,.048),(.09,.001)])
lathe('Cap',chrome,[(.09,.025),(.094,.023),(.094,.021),(.09,.019)])
for i in range(5):
    a = 2*pi*i/5
    for sign in (-1,1):
        def spoke(u,v):
            r = mix(.044,.212,v)
            angle = a+sign*(.144+.236*v)+(u-.5)*(.37-.052*v)
            return wheel(.092+.012*sin(pi*v)-.006*(2*u-1)**6,r,angle)
        ob = grid('Diamond-cut spoke',silver,5,12,spoke,(1,0,0))
        mod = ob.modifiers.new('Cast depth','SOLIDIFY')
        mod.thickness = .024
        mod.material_offset = mod.material_offset_rim = 1
        ob.data.materials.append(black)
        grid('Inset',black,4,10,lambda u,v:Vector(spoke(.205+.59*u,.22+.62*v))+Vector((.002,0,0)),(1,0,0))
    oval('Lug',chrome,wheel(.091,.036,a),(.006,.007,.007),10)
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
