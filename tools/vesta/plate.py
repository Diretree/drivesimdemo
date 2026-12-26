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
        def bar(a,b,c,d):
            # Плоский штрих с прямыми концами, координаты от 0 до 1.
            a,b,c,d = a*w,b*h,c*w,d*h
            dy,dx = np.ogrid[:h*scale,:w*scale]
            dx,dy = (dx+.5)/scale-a,(dy+.5)/scale-b
            along = dx*(c-a)+dy*(d-b)
            cross = dx*(d-b)-dy*(c-a)
            length2 = (c-a)**2+(d-b)**2
            image[y*scale:(y+h)*scale,x*scale:(x+w)*scale][
                (along>=0)&(along<=length2)&(cross**2<=t*t*length2/4)] = ink
        def loop(top,bottom):
            r = min(w*.35,(bottom-top)*.43)
            rect(x,y+top,w,bottom-top,r)
            rect(x+t,y+top+t,w-2*t,bottom-top-2*t,r-t,245)
        if ch in 'НЕКR':
            rect(x,y,t,h)
        if ch in 'НЕ':
            rect(x,y+(h-t)/2,w if ch=='Н' else w-4,t)
            if ch=='Н':
                rect(x+w-t,y,t,h)
            else:
                rect(x,y,w,t)
                rect(x,y+h-t,w,t)
        elif ch=='К':
            bar(.12,.59,.94,0)
            bar(.41,.44,.94,1)
        elif ch=='7':
            rect(x,y,w,t)
            bar(.9,.08,.23,1)
        elif ch in '836':
            mid = (h-t)/2
            loop(mid,h)
            if ch=='6':
                rect(x,y,w,mid+t,w*.37)
                rect(x+t,y+t,w-2*t,mid,w*.37-t,245)
                rect(x+t,y+t*1.52,w-t,mid+t-t*1.52,0,245)
                loop(mid,h)
                rect(x,y+mid-t,t,t*3)
            else:
                loop(0,mid+t)
            if ch=='3':
                rect(x,y+1.6*t,w*.44,h-3.2*t,0,245)
        elif ch=='R':
            loop(0,h*.6)
            bar(.44,.55,.92,1)
        elif ch=='U':
            loop(0,h)
            rect(x+t,y,w-2*t,h/2,0,245)
            rect(x,y,t,h/2)
            rect(x+w-t,y,t,h/2)
        elif ch=='S':
            loop(0,(h+t)/2)
            loop((h-t)/2,h)
            rect(x+w/2,y+t*1.24,w/2,h/2-t*1.24,0,245)
            rect(x,y+h/2,w/2,h/2-t*1.24,0,245)
            rect(x+t,y+(h-t)/2,w-2*t,t)

    rect(2,2,516,108,8)
    rect(5,5,510,102,5,245)
    rect(366,4,3,104)
    glyph('Н',20,29,39,58,9)
    for i,c in enumerate('838'):
        glyph(c,76+57*i,13,44,78,10)
    for i,c in enumerate('ЕК'):
        glyph(c,250+54*i,29,39,58,9)
    for i,c in enumerate('763'):
        glyph(c,382+44*i,11,34,52,7)
    for i,c in enumerate('RUS'):
        glyph(c,382+19*i,74,15,20,3)
    rect(449,70,48,28)
    for i,color in enumerate([(255,255,255),(0,56,161),(212,30,44)]):
        rect(451,72+i*8,44,8,0,color)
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
    y = 2.174 if front else -2.176
    h = .477 if front else .841
    box('Plate holder',seal,(0,y+sign*.012,h),(.544,.042,.134),.008)
    ob = mesh('Н838ЕК 763',[(sign*x,y-sign*.011,h+z) for x,z in
              [(-.26,-.056),(.26,-.056),(.26,.056),(-.26,.056)]],[(0,1,2,3)],plate,False)
    uv = ob.data.uv_layers.new()
    for corner,coord in zip(uv.data,[(0,0),(1,0),(1,1),(0,1)]):
        corner.uv = coord
