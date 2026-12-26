"""Оптика, молдинги и шильдики. Локальные точки: доля полуширины и высота в м."""

def trace(name,mat,points,r,depth,loop=False):
    pts = []
    for (x0,h0),(x1,h1) in zip(points,points[1:]+points[:1] if loop else points[1:]):
        count = 1+int(max(abs(x1-x0),abs(h1-h0))*35)
        for i in range(count):
            pts.append(end(front,s*mix(x0,x1,i/count),mix(h0,h1,i/count),depth))
    if not loop:
        pts.append(end(front,s*points[-1][0],points[-1][1],depth))
    line(name,mat,pts,r,loop)

def strip(name,mat,sections,depth,rows=4):
    # В каждом сечении: левая и правая границы узкой полосы.
    def at(u,v):
        x = u*(len(sections)-1)
        i = min(len(sections)-2,int(x))
        a,b,c,d = [mix(k,l,x-i) for k,l in zip(sections[i],sections[i+1])]
        return end(front,s*mix(a,c,v),mix(b,d,v),depth)
    ob = grid(name,mat,(len(sections)-1)*6,rows,at,(0,1 if front else -1,0))
    if name in ('Rear lamp bezel','Headlamp gasket','Fog surround','Lens','Projector housing'):
        # Замыкаем торцы оптики, видимые в профиль. Смещение вдоль оси кузова
        # сохраняет форму при сильном скруглении угла бампера.
        for edge in (0,1):
            def rim(u,v):
                p = Vector(at(u,edge))
                p.y += (-1 if front else 1)*v*(depth+.002)
                return p
            grid(name+' rim',mat,(len(sections)-1)*6,1,rim,(0,0,1 if edge==0 else -1))
    return ob

group('05 Grille and optics')
front = True
for s in (-1,1):
    # Глянцевая маска с сотами, продольными ламелями и серебристыми скобами.
    strip('Grille',seal,[(0,.253,.66,.253),(0,.31,.674,.31),(0,.453,.498,.453),
          (0,.538,.527,.538),(0,.595,.63,.595),(0,.722,.578,.722),(0,.793,.57,.793)],.009,32)
    for j in range(5):
        z = .508+j*.059
        for i in range(4):
            x = .151*i+(.075 if j%2==0 else .151)
            if x>.525:
                continue
            trace('Honeycomb',trim,[(x-.075,z),(x-.04,z+.028),(x+.04,z+.028),
                 (x+.075,z),(x+.04,z-.028),(x-.04,z-.028)],.007,.018,True)
            trace('Slat',trim,[(x-.046,z),(x+.046,z)],.003,.018)
    for z in (.315,.348,.381):
        trace('Lower intake',trim,[(0,z),(.537,z)],.007,.019)
    strip('Chrome X',silver,[(.72,.628,.67,.584),(.524,.559,.565,.53),
          (.467,.492,.518,.489),(.463,.455,.516,.46),(.66,.302,.698,.343),
          (.76,.292,.782,.329),(.945,.326,.943,.352)],.032)
    trace('Chrome X highlight',chrome,[(.67,.588),(.532,.527),(.502,.476),(.508,.453),
          (.696,.33),(.772,.319),(.935,.344)],.006,.041)
    strip('Front splitter',silver,[(0,.225,.84,.225),(0,.264,.782,.264),
          (0,.287,.61,.287)],.018,16)
    trace('Splitter recess',seal,[(0,.256),(.478,.256),(.537,.27)],.008,.032)
    strip('Fog surround',trim,[(.598,.466,.64,.44),(.748,.51,.79,.41),
          (.85,.54,.868,.398),(.941,.52,.936,.322),(.985,.49,.977,.332)],.014)
    strip('Fog pocket',seal,[(.672,.468,.69,.454),(.844,.507,.86,.411),(.944,.49,.934,.399)],.024)
    oval('Fog light',silver,end(True,s*.867,.451,.04),(.042,.025,.025))
    strip('Headlamp gasket',seal,[(.492,.739,.563,.604),(.572,.782,.719,.608),
          (.758,.813,.888,.626),(1,.818,1,.694)],.015)
    strip('Projector housing',glass,[(.523,.734,.59,.63),(.592,.757,.748,.63),
          (.751,.784,.884,.65),(1,.801,1,.703)],.023)
    for i in range(3):
        x = .661+.099*i
        h = .679+.013*i
        p = end(True,s*x,h,.037)
        box('Optic reflector',chrome,p,(.063,.027,.049),.011).rotation_euler.z = -.37*s
        oval('Projector',glass,end(True,s*x,h,.051),(.023,.011,.021))
    trace('Running light',led,[(.545,.736),(.721,.764),(.994,.79)],.009,.033)
    trace('Lower light guide',silver,[(.613,.626),(.857,.65),(.92,.693)],.008,.04)
    # Продолжения фонарей на крыльях.
    grid('Front lamp return',glass,18,6,lambda u,v:side(mix(1.746,nose+.025,u),
         mix(.819-.127*u,.824+.031*(1-u),v),.007),(s,0,0))
    path('Headlamp corner',silver,lambda t:side(mix(1.783,nose,t),.835-.052*t,.012),.006)

oval('Grille badge',black,(0,2.144,.674),(.149,.025,.074))
line('Badge rim',chrome,[(.136*cos(i*pi/40),2.168,.674+.061*sin(i*pi/40)) for i in range(80)],.008,True)
line('Boat',chrome,[(x,2.171,h) for x,h in [(.058,.633),(.025,.652),(.02,.71),
     (-.009,.721),(-.052,.684),(-.012,.678),(.012,.664),(-.006,.645),(-.082,.66)]],.008)

group('06 Rear optics')
front = False
for s in (-1,1):
    trace('Fifth door',seal,[(.816,1.109),(.788,.91),(.736,.723),(.709,.689),(.66,.68),(0,.68)],.004,.012)
    trace('Tailgate crease',pearl,[(0,.724),(.692,.724)],.011,.008)
    trace('Plate brow',silver,[(0,.955),(.452,.955),(.757,.981)],.008,.01)
    strip('Rear lamp bezel',seal,[(.383,.954,.425,.915),(.59,.972,.547,.846),
          (.79,1.007,.79,.836),(1,1.024,1,.844)],.016)
    strip('Lens',red,[(.422,.947,.445,.918),(.593,.958,.559,.862),
          (.787,.989,.79,.849),(1,1.005,1,.859)],.022)
    strip('Clear lens',silver,[(.512,.922,.545,.904),(.769,.956,.773,.911),
          (.955,.979,.938,.923)],.029)
    trace('Brake ribbon',stop,[(.45,.935),(.536,.883),(.787,.881),(.926,.893),(.965,.925)],.011,.032)
    trace('LED brow',stop,[(.47,.943),(.788,.972),(.949,.99)],.006,.032)
    trace('Lamp split',seal,[(.79,.843),(.79,1.002)],.006,.042)
    grid('Red return',red,18,8,lambda u,v:side(mix(tail-.023,-1.84,u),
         mix(.845+.115*u,1.022-.055*u,v),.006),(s,0,0))
    path('Lamp tip',stop,lambda t:side(mix(tail,-1.856,t),.899+.06*t,.012),.008)
    strip('Rear skid plate',silver,[(0,.326,0,.235),(.411,.326,.403,.24),
          (.53,.368,.557,.228),(.808,.37,.904,.236),(.87,.341,.932,.239)],.017)
    strip('Exhaust inset',seal,[(.469,.321,.505,.297),(.542,.352,.604,.269),
          (.768,.347,.847,.263),(.814,.316,.858,.266)],.029)
    trace('Exhaust bezel',chrome,[(.474,.314),(.55,.348),(.763,.344),
          (.802,.327),(.848,.27),(.602,.277)],.006,.038,True)
    trace('Rear reflector',red,[(0,.303),(.138,.303),(.169,.315)],.011,.031)
    for u in (.34,.90):
        oval('Park sensor',trim,end(False,s*u,.575,.004),(.012,.006,.012),12)

# Начертание по координатам штрихов. У восьмёрки две замкнутые петли.
letters = {
    'Н':['0009','5059','0454'], 'Е':['50000959','0444'], 'К':['0009','0550','2459'],
    '8':['104051534414030110','144455584919080514'],
    '3':['01104051534424','445558491908'], '7':['005019'],
    '6':['51402011030819495855441404'], 'R':['09004051534404','2459'],
    'U':['000819495850'], 'S':['514010010314445558491908'],
    'L':['000959'],'A':['09203059','1646'],'D':['09003051583909'],
    'V':['00293950'],'E':['50000959','0444'],'T':['0050','2029'],'C':['5140100108194958'],
    'O':['104051584919080110'],
}

def lettering(text,x,y,z,w,h,stroke,mat,sign=1,spacing=1.36):
    for i,ch in enumerate(text):
        left = x + w*((i-(len(text)-1)/2)*spacing-.5)
        for path_data in letters[ch]:
            pts = []
            for a,b in zip(path_data[::2],path_data[1::2]):
                px,pz = sign*(left+w*int(a)/5),z+h*(.5-int(b)/9)
                py = end(False,px/width(tail,pz),pz,stroke)[1] if y is None else y
                pts.append((px,py,pz))
            if y is None:
                line('Letter '+ch,mat,pts,stroke)
            else:
                # Тонкий рельеф знака: объёмный круглый штрих с ребра
                # заслонял соседние цифры при осмотре под острым углом.
                ob = line('Letter '+ch,mat,[(a,0,c) for a,_,c in pts],stroke)
                ob.location.y = y
                ob.scale.y = .15

lettering('LADA',0,None,1.019,.034,.043,.005,chrome,spacing=3.63)
lettering('VESTA',-.394,None,.783,.018,.024,.0027,chrome,spacing=1.62)
lettering('CROSS',.394,None,.783,.018,.024,.0027,chrome,spacing=1.62)
group('07 Registration')
plate = material('Enamel',(.97,.97,.94),.41,0,0,'plate',.22)
blue = material('FlagBlue',(.018,.075,.53),.53)
for front in (False,True):
    # Знак 520×112 мм. При взгляде спереди правая часть таблички идёт к -X.
    sign = -1 if front else 1
    y = 2.159 if front else -2.172
    h = .427 if front else .844
    box('Plate holder',seal,(0,y+sign*.012,h),(.549,.042,.142),.011)
    box('Frame',seal,(0,y-sign*.011,h),(.52,.01,.112),.004)
    box('Н838ЕК 763',plate,(0,y-sign*.017,h),(.511,.004,.103),.0019)
    ink = y-sign*.02
    box('Region rule',seal,(sign*.107,ink,h),(.003,.002,.102))
    lettering('Н',-.22,ink,h-.006,.036,.059,.0054,seal,sign)
    lettering('838',-.104,ink,h,.041,.078,.0059,seal,sign,1.39)
    lettering('ЕК',.047,ink,h-.006,.036,.059,.0054,seal,sign,1.47)
    lettering('763',.181,ink,h+.016,.031,.053,.0044,seal,sign,1.41)
    lettering('RUS',.149,ink,h-.031,.014,.017,.0018,seal,sign,1.44)
    box('Flag border',seal,(sign*.216,ink,h-.031),(.047,.002,.027))
    for j,mat in enumerate((plate,blue,red)):
        box('Tricolour',mat,(sign*.216,ink-sign*.0015,h-.023+j*(-.008)),(.044,.001,.008))
