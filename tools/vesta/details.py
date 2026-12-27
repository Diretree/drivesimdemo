"""Оптика и накладки. Пары координат: параметр обхода торца и высота в метрах."""

def spline(points,t):
    # Сплайн Катмулла — Рома проходит через опорные точки, с общей
    # касательной на стыках. Сближенные точки задают малый радиус угла.
    x = t*(len(points)-1)
    i = min(len(points)-2,int(x))
    f = x-i
    return tuple(b+.5*f*((c-a)+f*((2*a-5*b+4*c-d)+f*(3*(b-c)+d-a)))
                 for a,b,c,d in zip(points[max(0,i-1)],points[i],points[i+1],
                                    points[min(len(points)-1,i+2)]))

def point(a,h,offset):
    # На торце слой уходит в крыло, чтобы линзы и световоды не выступали
    # ступеньками за габарит. Внутренние грани остаются разнесены.
    offset *= 1-.7*smooth(.71,1.05,abs(a))
    if front:
        # Утопленная окантовка ПТФ лишь немного выступает из бампера.
        offset *= 1-.63*smooth(.553,.636,abs(a))*smooth(.648,.596,h)*smooth(.32,.44,h)
    return end(front,s*a,h,offset)

def trace(name,mat,points,r,depth,rounded=True):
    if rounded:
        path(name,mat,lambda t:point(*spline(points,t),depth),r,6*(len(points)-1))
    else:
        line(name,mat,[point(x,h,depth) for x,h in points],r)

def band(name,mat,sections,depth,crown=.001,rows=4,steps=5,flute=0):
    # Две кривые задают края детали. Между ними — выпуклая поверхность
    # линзы, либо вогнутая чаша отражателя с вертикальными призмами.
    def at(u,v):
        x,z,y,h = spline(sections,u)
        relief = crown*4*v*(1-v)
        if flute:
            relief += .00065*cos(flute*2*pi*u)
        return point(mix(x,y,v),mix(z,h,v),depth+relief)
    count = max(steps*(len(sections)-1),flute*4)
    grid(name,mat,count,rows,at,(0,1 if front else -1,0))

def panel(name,mat,profile,depth,crown=.001,rows=4,steps=5,flute=0):
    band(name,mat,[(x,top,x,low) for x,top,low in profile],depth,crown,rows,steps,flute)

def edge(name,mat,points,depth):
    # Замыкаем зазор между наружной кромкой блока и нишей кузова.
    grid(name,mat,6*(len(points)-1),1,lambda u,v:point(*spline(points,u),v*depth),
         (0,0,-1))

def moulding(name,mat,sections,depth,crown):
    # Торцы закрывают просвет под накладкой при взгляде вдоль бампера.
    # По обеим кромкам повторяем шаг сетки лицевой стороны.
    band(name,mat,sections,depth,crown,10,10)
    for k in (0,2):
        def wall(u,v):
            a,h = spline(sections,u)[k:k+2]
            return point(a,h,depth*v)
        grid(name+' return',mat,10*(len(sections)-1),1,wall,(0,0,1 if k else -1))
    for i in (0,-1):
        x,z,y,h = sections[i]
        grid(name+' cap',mat,10,1,lambda u,v:point(mix(x,y,u),mix(z,h,u),
             v*(depth+crown*4*u*(1-u))),(s,0,0))

reflector = material('Reflector',(.72,.79,.85),.2,.29,.48,'finish')
smoke = material('SmokedLens',(.04,.055,.071),.105,.37,.8,'finish')
garnet = material('Garnet',(.19,.002,.006),.115,.21,.78,'finish')
satin = material('Satin',(.81,.825,.85),.22,.28,.43,'finish')
graphite = material('Graphite',(.013,.015,.017),.345,.1,.07)
polished = material('Parabola',(.8,.85,.92),.128,.84,.16,'finish')
beam = material('LowBeam',(.83,.94,1),.18,.15,.25,'lowbeam',.25)

def mouth(h):
    # Полуширина решётки спереди. Та же граница обрезает крайние соты.
    if h>.703:
        return .489+.099*smooth(.77,.703,h)
    if h>.54:
        return .381+.055*smooth(.54,.656,h)+.152*smooth(.638,.703,h)
    return .381+.222*smooth(.54,.312,h)

def grille():
    # Стенки каждой соты образуют замкнутое кольцо с фаской, без трубок
    # и дублирующихся рёбер. Вложенные контуры задают глубину отливки.
    def base(u,v):
        h = mix(.292,.795,v)
        return fascia((2*u-1)*(mouth(h)+.006),h,.008)
    grid('Radiator',seal,72,48,base,(0,1,0))
    for row,h in enumerate([.763,.705,.647,.589,.388,.33]):
        for i in range(-3,4):
            x = .202*(i+.5*(row%2))
            if abs(x)>mouth(h)+.044:
                continue
            def stamp(a,z,depth):
                rim = mouth(z)-.006
                return fascia(max(-rim,min(rim,a)),z,depth)
            for j in range(6):
                def flank(u,v):
                    # Один и тот же шаг во всех рядах. Перемычки имеют
                    # плоскую лицевую грань, скошенную стенку и тёмное дно.
                    w,r,d = [(.100,.0285,.015),(.097,.026,.019),(.092,.022,.019),
                             (.086,.019,.015),(.085,.018,.008)][round(v*4)]
                    corners = [(-w,0),(-w+.036,r),(w-.036,r),(w,0),
                               (w-.036,-r),(-w+.036,-r),(-w,0)]
                    a,b = corners[j],corners[j+1]
                    return stamp(x+mix(a[0],b[0],u),h+mix(a[1],b[1],u),d)
                grid('Grille facet',graphite,5,4,flank,(0,1,0))
            if abs(x)<mouth(h):
                grid('Cell vane',graphite,8,2,lambda u,v:stamp(x+.174*(u-.5),
                     h+.005*(v-.5),.011+.002*sin(v*pi)),(0,1,0))
    grid('Bumper bridge',trim,64,16,lambda u,v:fascia((2*u-1)*mix(.477,.408,v),
         mix(.411+.019*(2*u-1)**6,.556+.009*(2*u-1)**4,v),.017),(0,1,0))

def surround():
    # Внутренний и наружный контуры скобы идут параллельно до поворота.
    # Короткие сегменты у сгибов сохраняют угол без выбросов сплайна.
    band('Intake surround',trim,[(.55,.712,.58,.687),(.482,.664,.53,.657),
         (.415,.615,.451,.608),(.373,.552,.421,.548),(.407,.48,.511,.465),
         (.534,.37,.64,.388),(.638,.272,.708,.37),(.77,.274,.789,.365),
         (.943,.331,.954,.39)],.02,.002,8,10)
    # Непрерывная рамка за хромом закрывает торцы обрезанных сот.
    grid('Grille reveal',graphite,48,6,lambda u,v:point(
         mouth(.308+.403*u)-.011+v*.034,.308+.403*u,.022),(.4*s,1,0))
    # Скоба и вставка в фаре — одна лента. Её светлая фаска
    # сходит на нет у наружного отражателя, не обрываясь у стекла.
    strip = [(.762,.738,.76,.736),(.745,.735,.743,.721),(.694,.719,.695,.698),
         (.638,.702,.641,.678),(.58,.686,.586,.66),(.523,.671,.533,.644),
         (.478,.659,.492,.63),(.452,.647,.473,.615),(.431,.628,.459,.599),
         (.407,.593,.444,.577),(.395,.567,.439,.562),(.398,.548,.445,.55),
         (.416,.528,.464,.537),(.48,.484,.527,.502),
         (.569,.428,.6,.461),(.649,.367,.671,.408),(.675,.352,.686,.4),
         (.699,.349,.701,.397),(.774,.349,.775,.396),(.879,.352,.879,.396)]
    moulding('Bright X moulding',chrome,strip,.031,.004)
    def chamfer(u,v):
        a,h,b,z = spline(strip,u)
        t = v*mix(.4,.13,smooth(.24,.57,u))
        return point(mix(a,b,t),mix(h,z,t),.0316+.016*t*(1-t)+.001*sin(pi*v))
    grid('X polished edge',satin,152,4,chamfer,(s*.3,1,0))
    guard = [(0,.3,.262),(.316,.3,.262),(.445,.299,.26),(.49,.29,.242),
             (.599,.242,.207),(.64,.239,.21),(.79,.255,.222),(.968,.299,.259)]
    panel('Skid plate',silver,guard,.026,.004,5,9)
    edge('Skid plate return',trim,[(x,z) for x,_,z in guard],.026)
    panel('Lower vent',seal,[(0,.26,.218),(.337,.26,.218),(.461,.252,.218),(.542,.227,.221)],.014)
    trace('Vent slat',trim,[(0,.236),(.335,.236),(.461,.233),(.507,.224)],.003,.018)
    for x in [.095,.19,.285,.38,.454]:
        trace('Vent partition',black,[(x,.221),(x-.014,.261)],.003,.019,False)

def headlamp():
    # За внешней границей блока остаётся видимое в фас плечо крыла.
    # Световод и чаши отражателей укладываются внутрь того же контура.
    rim = [(.48,.769),(.502,.745),(.56,.692),(.58,.683),(.635,.681),
           (.663,.67),(.722,.682),(.801,.712),(.838,.746),(.855,.809),(.857,brow(.857)-.012)]
    def lens(u,v,inset,depth):
        a,h = spline(rim,u)
        height = mix(h,brow(a)-.012,v)
        return point(mix(a,.662,inset),mix(height,.784,inset),
                     depth+.002*sin(pi*v))
    grid('Headlamp gasket',seal,72,12,lambda u,v:lens(u,v,0,.012),(s*.4,1,0))
    edge('Headlamp return',seal,rim,.012)
    grid('Headlamp bezel',smoke,72,12,lambda u,v:lens(u,v,.054,.017),(s*.4,1,0))
    # Внутренний рассеиватель: широкая секция дальнего и три чаши ближнего.
    band('Lamp cavity',black,[(.5,.763,.571,.703),(.579,.78,.606,.711),
         (.697,.809,.681,.73),(.761,.835,.75,.754),(.79,.837,.777,.811)],.021)
    band('High beam reflector',polished,[(.522,.762,.57,.711),(.57,.774,.601,.719),
          (.62,.786,.611,.727)],.029,-.006,8)
    band('Reflector shade',smoke,[(.515,.764,.57,.709),(.544,.75,.579,.71),
          (.593,.722,.589,.718)],.031)
    # Вогнутая чаша даёт меняющийся по углу обзора блик. Внутренние
    # грани направлены по-разному, как на огранённых отражателях блок-фары.
    def bowl(u,v):
        x1 = x+.048*u-.01*v
        h1 = h+.014*u-.059*v
        depth = .033-.009*16*u*(1-u)*v*(1-v)
        depth += .0013*abs(sin(3*pi*u))*(1-v)
        return point(x1,h1,depth)
    for i in range(3):
        x = .615+.05*i
        h = .786+.014*i
        grid('Low beam facets',polished,18,10,bowl,(s*.42,1,0))
        band('Reflector baffle',smoke,[(x-.012,h-.058,x-.005,h-.058),
             (x+.001,h-.029,x+.005,h-.028),(x+.002,h-.002,x+.003,h-.002)],.034)
        trace('Reflector partition',chrome,[(x,h),(x-.012,h-.059)],.0014,.034,False)
        band('Low beam emitter',beam,[(x+.004,h,x+.006,h-.008),
             (x+.022,h+.004,x+.023,h-.015),(x+.046,h+.011,x+.038,h-.005)],.034,-.002)
    trace('Upper reflector edge',chrome,[(.499,.766),(.58,.784),(.674,.811),
          (.747,.831),(.782,.837),(.803,.834)],.0022,.035)
    trace('Lower reflector edge',graphite,[(.505,.758),(.548,.722),(.569,.705),
          (.589,.703),(.678,.729),(.755,.754)],.003,.035)
    panel('Indicator',polished,[(.794,.834,.735),(.813,.842,.747),(.832,.85,.791),
          (.842,.861,.851)],.023,.002,flute=12)
    brow_line = [(.502,.78),(.575,.797),(.677,.824),(.751,.843),(.785,.847),(.801,.844)]
    def led_seat(u,v):
        a,h = spline(brow_line,u)
        return point(a,h+.008*(1-2*v),.016+.012*sin(pi*v))
    grid('Upper LED seat',smoke,30,8,led_seat,(s*.4,1,0))
    band('Upper LED',led,[(a,h+w,a,h-w) for (a,h),w in
         zip(brow_line,[.002,.005,.005,.0045,.003,.0004])],.03,.0015,5,9)
    # Тонкий отражающий кант повторяет нижнюю дугу линзы и загибается
    # вокруг внешней секции. Световод сидит на внутренней стороне канта.
    sweep = [(.657,.682),(.687,.687),(.735,.701),(.769,.715),
             (.786,.734),(.793,.764),(.795,.809),(.795,.836)]
    band('Outer chrome return',chrome,[(a,h,a+d,h-e) for (a,h),d,e in zip(
         sweep,[.009,.008,.007,.009,.012,.012,.009,.002],
         [.002,.006,.007,.008,.007,.003,0,0])],.03,.003,6,9)
    band('Lower light pipe',led,[(a,h,a+d,h-e) for (a,h),d,e in zip(
         sweep,[.002,.002,.002,.003,.004,.004,.003,.001],
         [.0005,.003,.003,.003,.002,.001,0,0])],.033,.001,3,9)
    trace('Lens seam',seal,[(.48,.771),(.513,.738),(.56,.7),(.579,.686)],.002,.029)
    # Шов следует почти прямой линии в профиль. Параметр обхода
    # неоднородный, поэтому высоту интерполируем по длине машины.
    start = point(.802,.714,0)[1]
    finish = point(1.122,.618,0)[1]
    def joint(t):
        a = .802+.32*t
        h = .714-.096*t
        for _ in range(3):
            h = mix(.714,.618,(point(a,h,0)[1]-start)/(finish-start))
        return point(a,h,.002)
    path('Fender joint',seal,joint,.0016,56)

def foglamp():
    panel('Fog recess',seal,[(.655,.534,.53),(.701,.539,.514),(.779,.553,.452),
          (.821,.557,.44),(.891,.544,.439),(.912,.517,.444)],.013,.003)
    moulding('Fog boomerang',trim,[(.619,.548,.657,.511),(.718,.58,.725,.521),
         (.831,.609,.821,.537),(.868,.61,.855,.537),(.905,.595,.874,.531),
         (.942,.566,.885,.52),(.952,.54,.886,.506),(.95,.395,.878,.39),
         (.932,.345,.861,.353),(.892,.312,.833,.325)],.023,.005)
    band('Fog channel',seal,[(.636,.544,.659,.521),(.735,.566,.737,.532),
         (.832,.585,.828,.545),(.86,.583,.851,.544),(.901,.551,.876,.532),
         (.908,.523,.889,.51)],.03)
    for z in (.529,.543):
        trace('Fog rib',trim,[(.667,z),(.744,z+.013),(.835,z+.026),
              (.858,z+.024),(.889,z+.006)],.0018,.032)
    panel('Fog lens',smoke,[(.8,.489,.472),(.811,.509,.461),(.856,.516,.46),
          (.868,.504,.47),(.87,.488,.482)],.021,.006,flute=7)
    for a in (.811,.83,.849):
        panel('Fog prism',polished,[(a,.498,.478),(a+.007,.503,.471),
              (a+.016,.497,.474)],.03,-.003)
    trace('Fog reflector',smoke,[(.802,.478),(.817,.466),(.851,.466),(.866,.476)],.004,.031)
    trace('Fog filament',silver,[(.818,.486),(.847,.487)],.0015,.031)
    oval('Parking sensor',trim,point(.973,.53,.003),(.005,.01,.01),12)

group('05 Grille and optics')
front = True
grille()
for s in (-1,1):
    surround()
    headlamp()
    foglamp()

def emblem():
    # Опорные точки сняты с крупного плана № 8, начало координат слева
    # сверху. При взгляде спереди +X Blender направлен влево на фото.
    def at(x,z,relief):
        h = .681+(79-z)*.00085
        return ((188-x)*.00081,fascia(0,h)[1]+relief,h)

    def oval_ring(u,v,outer,inner,depth,crown):
        a = 2*pi*u
        rx = mix(outer[0],inner[0],v)
        rz = mix(outer[1],inner[1],v)
        return at(188+rx*cos(a),79+rz*sin(a),depth+crown*sin(pi*v))

    # У обода боковые участки шире верхнего и нижнего. Фаска
    # и плоская центральная вставка дают разные блики при повороте.
    grid('Badge base',seal,96,10,lambda u,v:oval_ring(u,v,(166,72),(0,0),.023,.001),(0,1,0))
    grid('Badge bevel',graphite,96,4,lambda u,v:oval_ring(u,v,(169,75),(158,68),.009+.016*v,0),(0,1,0))
    grid('Badge surround',chrome,96,10,lambda u,v:oval_ring(u,v,(150,60),(123,50),.025,.005),(0,1,0))

    def facet(name,sections,depth,crown):
        def surface(u,v,t=1):
            x1,z1,x2,z2 = spline(sections,u)
            return at(mix(x1,x2,v),mix(z1,z2,v),mix(.022,depth+crown*sin(pi*v),t))
        count = 8*(len(sections)-1)
        grid(name,chrome,count,8,surface,(0,1,0))
        # Возвращаем грани рельефа к подложке, чтобы при взгляде
        # вдоль решётки между парусом и эмалью не было просвета.
        center = Vector(surface(.5,.5))
        for side in (0,1):
            grid(name+' side',silver,count,1,lambda u,t:surface(u,side,t),
                 Vector(surface(.5,side))-center)
            grid(name+' end',silver,8,1,lambda v,t:surface(side,v,t),
                 Vector(surface(side,.5))-center)

    # Узкая мачта ограничивает треугольный просвет слева от паруса.
    facet('Mast',[(147,28,155,28),(132,61,141,61),(117,97,128,95)],.029,.002)
    facet('Sail',[(151,26,239,24),(165,48,232,51),(165,64,211,74),
          (151,80,183,91),(126,90,151,98),(118,92,118,98)],.029,.004)
    # Между парусом и корпусом остаётся видна чёрная подложка.
    facet('Hull',[(114,108,109,124),(159,109,158,132),(194,106,197,132),
          (222,94,224,131),(234,92,249,127)],.03,.004)
    facet('Prow',[(216,88,228,104),(218,80,234,96),(230,75,235,85),
          (259,75,257,84)],.031,.002)

emblem()

def tail_light():
    # Две части фонаря разделены швом пятой двери. Световод идёт
    # по периметру белой секции, а под ним — отдельная гребёнка диодов.
    # На боковине верхняя кромка поднимается к вершине, нижняя
    # продолжается до шва бампера. Весь блок огибает крыло по end().
    tip = 1.335
    seam = 1.211
    outline = [(.358,.982,.979),(.414,.986,.931),(.49,.992,.885),(.605,1.002,.866),
               (.806,1.018,.856),(.959,1.032,.854),(1.095,1.044,.86),
               (seam,1.05,.878),(1.262,1.044,.917),(tip,1.018,1.009)]
    panel('Tail lamp seal',seal,outline,.006,.003,steps=8)
    edge('Tail lamp return',garnet,[(x,z) for x,_,z in outline],.009)
    panel('Ruby lens',garnet,[(.373,.977,.975),(.422,.98,.93),(.497,.986,.89),
           (.613,.995,.873),(.806,1.011,.864),(.959,1.025,.862),(1.095,1.037,.868),
           (seam,1.043,.887),(1.257,1.037,.922),(tip-.012,1.016,1.01)],.011,.006,steps=8)
    panel('Prismatic reflector',red,[(.416,.963,.955),(.53,.967,.909),(.783,.977,.895),
           (.966,.987,.898),(1.107,.995,.915),(1.226,1.01,.987)],.018,.002,flute=36)
    panel('Clear centre',reflector,[(.444,.958,.956),(.538,.959,.933),(.765,.97,.928),
           (.953,.979,.933),(1.105,.99,.951),(1.226,1.002,.999)],.024,.003,flute=50)
    trace('Lens divider',chrome,[(.495,.951),(.558,.946),(.775,.946),(.987,.956),(1.157,.981)],.002,.028)
    trace('LED brow',stop,[(.411,.971),(.598,.978),(.84,.992),(1.063,1.009),(1.218,1.022)],.004,.026)
    trace('LED perimeter',stop,[(.41,.969),(.467,.929),(.525,.911),(.603,.905),
          (.781,.899),(.968,.902),(1.065,.914)],.006,.027)
    for i in range(13):
        x = .5+i*.032
        h = .88+.015*((x-.829)/.329)**2
        trace('Lens prism',red,[(x,h),(x+.024,h)],.004,.021,False)
    # Шов уходит внутрь корпуса с обоих торцов, не висит над стеклом.
    bottom,top = (.717,.858),(.739,1.014)
    x0,x1 = point(*bottom,0)[0],point(*top,0)[0]
    def split(t,v):
        a,h = mix(bottom[0],top[0],t),mix(bottom[1],top[1],t)
        # Рассеиватель и световоды имеют разную глубину. Накрываем
        # самый выступающий диод и закругляем концы за пределами ленты.
        depth = .036*smooth(.858,.879,h)*smooth(1.014,1.003,h)*v
        return (mix(x0,x1,t),point(a,h,0)[1]-depth,h)
    path('Lamp split',seal,lambda t:split(t,1),.0036)
    grid('Lamp split return',seal,36,2,split,(s,0,0))
    trace('Tailgate gap',seal,[(.747,1.082),top,bottom,(.679,.732),
          (.65,.689),(.594,.68),(.44,.68),(0,.68)],.003,.003)
    trace('Hatch trim',chrome,[(0,.975),(.255,.975),(.367,.98)],.006,.008)
    path('Bumper quarter seam',seal,lambda t:side(mix(tail+.84*(seam-1),-1.545,t),
         .878-.199*t,.0015),.00145)

def diffuser():
    panel('Step pad',graphite,[(0,.575,.519),(.325,.575,.52),(.481,.569,.552)],.019)
    for h in (.501,.511,.521):
        trace('Step rib',seal,[(0,h),(.311,h),(.425,h+.014)],.002,.021)
    guard = [(0,.459,.331),(.372,.458,.33),(.479,.486,.311),(.648,.482,.306),
             (.778,.461,.304),(.916,.402,.304),(.97,.369,.307),(.995,.352,.311),
             (1.006,.342,.316),(1.01,.335,.322),(1.011,.33,.327)]
    panel('Rear skid plate',satin,guard,.023,.008,8,9)
    edge('Rear skid plate return',trim,[(x,z) for x,_,z in guard],.023)
    panel('Exhaust inset',seal,[(.464,.42,.412),(.53,.453,.373),(.645,.454,.355),
          (.806,.425,.353),(.928,.35,.34)],.034,.002)
    trace('Exhaust bezel',chrome,[(.482,.414),(.55,.437),(.69,.432),(.796,.41),
          (.888,.36),(.775,.366),(.611,.37),(.555,.376),(.482,.414)],.006,.039)
    panel('Rear fog surround',seal,[(0,.425,.38),(.127,.425,.385),(.18,.425,.417)],.033)
    panel('Rear fog lens',red,[(0,.414,.391),(.12,.414,.395),(.151,.414,.412)],.037)
    for u in (.34,.88):
        oval('Park sensor',trim,point(u,.62,.004),(.012,.006,.012),12)

group('06 Rear optics')
front = False
for s in (-1,1):
    tail_light()
    diffuser()

letters = {
    'R':['09004051534404','2459'], 'S':['514010010314445558491908'],
    'L':['000959'],'A':['09203059','1646'],'D':['09003051583909'],
    'V':['00293950'],'E':['50000959','0444'],'T':['0050','2029'],'C':['5140100108194958'],
    'O':['104051584919080110'],
}

def lettering(text,x,z,w,h,stroke,mat,spacing=1.36):
    for i,ch in enumerate(text):
        left = x + w*((i-(len(text)-1)/2)*spacing-.5)
        for path_data in letters[ch]:
            pts = []
            for a,b in zip(path_data[::2],path_data[1::2]):
                px,pz = left+w*int(a)/5,z+h*(.5-int(b)/9)
                py = end(False,px/(width(tail,pz)+rear_tuck(pz)),pz,stroke+.002)[1]
                pts.append((px,py,pz))
            line('Letter '+ch,mat,pts,stroke)

lettering('LADA',0,1.022,.034,.04,.005,chrome,spacing=4.02)
lettering('VESTA',-.416,.803,.018,.021,.0027,chrome,spacing=1.62)
lettering('CROSS',-.416,.776,.017,.016,.0024,red,spacing=1.62)
