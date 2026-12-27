"""Печать на плоскости 520×112 мм. Все размеры рисунка — в миллиметрах."""
import numpy as np
import struct
import zlib

def print_plate():
    # Рисуем с двойным запасом разрешения, сглаживаем перед сохранением.
    scale = 4
    image = np.full((112*scale,520*scale,3),245,dtype=np.uint8)
    ink = (13,15,18)
    def rect(x,y,w,h,r=0,color=ink):
        i,j = int(x*scale),int(y*scale)
        patch = image[j:round((y+h)*scale),i:round((x+w)*scale)]
        dy,dx = np.ogrid[:patch.shape[0],:patch.shape[1]]
        a = np.maximum(0,abs(dx+.5-w*scale/2)-(w/2-r)*scale)
        b = np.maximum(0,abs(dy+.5-h*scale/2)-(h/2-r)*scale)
        patch[a*a+b*b <= (r*scale)**2] = color

    def glyph(ch,x,y,w,h,t):
        # Штрихи рисуем по осевым кривым в долях ширины и высоты знака.
        # Размер пера в мм одинаков на вертикалях и диагоналях.
        patch = image[y*scale:(y+h)*scale,x*scale:(x+w)*scale]
        iy,ix = np.ogrid[:h*scale,:w*scale]
        px,py = (ix+.5)/scale,(iy+.5)/scale
        def stroke(start,*segments):
            a,b = start
            for segment in segments:
                # Пара координат задаёт отрезок, шесть — кубическую дугу.
                if len(segment)==2:
                    steps = [segment]
                else:
                    c,d,e,f,g,k = segment
                    steps = [(cubic(a,c,e,g,v),cubic(b,d,f,k,v)) for v in np.linspace(0,1,25)[1:]]
                for c,d in steps:
                    dx,dy = (c-a)*w,(d-b)*h
                    u,v = px-a*w,py-b*h
                    along = np.clip((u*dx+v*dy)/(dx*dx+dy*dy),0,1)
                    patch[(u-along*dx)**2+(v-along*dy)**2 <= (t/2)**2] = ink
                    a,b = c,d
        def bowl(top,bottom,margin=0):
            # У восьмёрки верхняя петля чуть уже нижней. Обе округлые.
            rx,ry = w*(.5-margin),h*(bottom-top)/2
            dx,dy = px-w/2,py-h*(top+bottom)/2
            patch[((dx/rx)**2+(dy/ry)**2<=1)&
                  ((dx/(rx-t))**2+(dy/(ry-t))**2>=1)] = ink
        if ch in 'НЕКR':
            rect(x,y,t,h,2 if t>4 else 1)
        if ch=='Н':
            rect(x+w-t,y,t,h,2)
            rect(x+t/2,y+(h-t)/2,w-t,t)
        elif ch=='Е':
            for dy,length in [(0,w),((h-t)/2,w-4),(h-t,w)]:
                rect(x,y+dy,length,t,2)
        elif ch=='К':
            stroke((.14,.5),(.392,.5),(.95,.004))
            stroke((.472,.44),(.96,.994))
        elif ch=='7':
            rect(x,y,w-1,t,2)
            stroke((.867,.085),(.31,1.04))
        elif ch=='8':
            bowl(0,.554,.044)
            bowl(.416,1)
        elif ch=='3':
            stroke((.147,.222),(.26,.003,.834,.03,.834,.256),
                   (.834,.4,.685,.465,.434,.465),
                   (.697,.448,.872,.53,.872,.708),
                   (.872,.966,.271,1.007,.115,.777))
        elif ch=='6':
            stroke((.691,.01),(.418,.172,.124,.458,.124,.702))
            bowl(.397,1)
        elif ch=='R':
            stroke((.11,.09),(.58,.09),(.976,.09,.976,.51,.58,.51),(.11,.51))
            stroke((.46,.51),(.96,.965))
        elif ch=='U':
            stroke((.1,0),(.1,.575),(.1,1.031,.9,1.031,.9,.575),(.9,0))
        elif ch=='S':
            stroke((.878,.21),(.8,.011,.126,.041,.126,.274),
                   (.126,.579,.89,.365,.89,.703),(.89,.959,.24,1.013,.09,.765))

    rect(2,2,516,108,13)
    rect(6,6,508,100,9,245)
    rect(364,4,3,104)
    # Три цифры региона, общий нижний край основной надписи.
    # Круглые крепления печатаются на той же текстуре, что и рамка.
    for x in (24,496):
        rect(x-7,49,14,14,7)
    glyph('Н',43,36,39,56,9)
    for i,c in enumerate('838'):
        glyph(c,96+49*i,20,42,72,10)
    for i,c in enumerate('ЕК'):
        glyph(c,251+51*i,36,40,56,9)
    for i,c in enumerate('763'):
        glyph(c,376+38*i,16,31,52,8)
    for i,c in enumerate('RUS'):
        glyph(c,375+19*i,78,15,17,3)
    rect(435,76,45,21)
    for i,color in enumerate([(255,255,255),(0,56,161),(212,30,44)]):
        rect(436,77+i*6.25,43,6.5,0,color)
    image = image.reshape(224,2,1040,2,3).mean(axis=(1,3)).astype(np.uint8)
    def chunk(tag,data):
        return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data))
    file = root/'assets'/'vesta'/'plate.png'
    file.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>2I5B',1040,224,8,2,0,0,0))+
                     chunk(b'IDAT',zlib.compress(b''.join(b'\0'+row.tobytes() for row in image)))+
                     chunk(b'IEND',b''))
    return file

group('07 Registration')
plate = material('Enamel',(1,1,1),.43,0,0,'plate')
tex = plate.node_tree.nodes.new('ShaderNodeTexImage')
tex.image = bpy.data.images.load(str(print_plate()))
tex.image.pack()
tex.location = (-400,200)
plate.node_tree.links.new(tex.outputs['Color'],plate.node_tree.nodes['Principled BSDF'].inputs['Base Color'])
for front in (False,True):
    sign = -1 if front else 1
    # Знак задаёт край переднего свеса, сзади он на 73 мм глубже бампера.
    y = frontLimit-.011 if front else -rearLimit+.084
    h = .477 if front else .841
    box('Plate holder',seal,(0,y+sign*.012,h),(.544,.042,.134),.008)
    ob = mesh('Н838ЕК 763',[(sign*x,y-sign*.011,h+z) for x,z in
              [(-.26,-.056),(.26,-.056),(.26,.056),(-.26,.056)]],[(0,1,2,3)],plate,False)
    uv = ob.data.uv_layers.new()
    for corner,coord in zip(uv.data,[(0,0),(1,0),(1,1),(0,1)]):
        corner.uv = coord
