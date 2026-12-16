"""Build the orbital station's bevelled annular decks. Run with Python + Pillow."""
from collections import defaultdict
from io import BytesIO
import json
from math import cos, sin, radians, ceil, hypot
from pathlib import Path
from struct import pack
from PIL import Image

OUT = Path(__file__).resolve().parents[1] / "assets/models/backdrops/rhine_lonetrail"
# Base colour (sRGB), roughness, metalness
FINISH = [
    ("Porcelain", "e3e5e7", 86, 0),
    ("Titanium", "424b60", 108, 166),
    ("Champagne", "e7b875", 63, 215),
    ("Seal", "1b2332", 142, 49),
    ("Pilot light", "96fff2", 76, 0),
    ("Pearl", "a3b3c8", 90, 84),
]
faces = defaultdict(list)


def arc(mat, r, width, y, height, a, b, bevel=0, straight=False):
    """Sweep a closed radial cross-section around Y or along Z."""
    R, Y, k = r+width, y+height, bevel
    profile = [(r,y),(R,y),(R,Y),(r,Y)]
    if k:
        profile = [(r+k,y),(R-k,y),(R,y+k),(R,Y-k),
                   (R-k,Y),(r+k,Y),(r,Y-k),(r,y+k)]
    steps = 1 if straight else ceil((b-a)/2)
    def section(t):
        if straight:
            return [(x,h,t) for x,h in profile]
        return [(x*cos(radians(t)),h,x*sin(radians(t))) for x,h in profile]
    prev = section(a)
    for j in range(1,steps+1):
        cur = section(a+(b-a)*j/steps)
        for i in range(len(cur)):
            faces[mat].append((prev[i-1],prev[i],cur[i],cur[i-1]))
        prev = cur
    if b-a != 360 or straight:
        for cap in (section(a)[::-1],prev):
            for i in range(2,len(cap)):
                faces[mat].append((cap[0],cap[i-1],cap[i]))


def export(name, bottom):
    data = bytearray()
    views, access, images, mats, parts = [],[],[],[],[]
    def blob(raw):
        views.append(dict(buffer=0,byteOffset=len(data),byteLength=len(raw)))
        data.extend(raw)
        data.extend(bytes(-len(data)%4))
        return len(views)-1
    def texture(rgb):
        buf = BytesIO()
        Image.new("RGB",(256,256),rgb).save(buf,format="PNG")
        images.append(dict(bufferView=blob(buf.getvalue()),mimeType="image/png"))
        return dict(index=len(images)-1)
    def attr(rows,kind,integer=False):
        fmt = "<"+str(len(rows[0]))+("I" if integer else "f")
        view = blob(b"".join(pack(fmt,*v) for v in rows))
        access.append(dict(bufferView=view,componentType=5125 if integer else 5126,
                           type=kind,count=len(rows),min=list(map(min,zip(*rows))),
                           max=list(map(max,zip(*rows)))))
        return len(access)-1
    normal = texture((128,128,255))
    for m,polygons in faces.items():
        label,rgb,rough,metal = FINISH[m]
        base = texture("#"+rgb)
        mat = dict(name=label,normalTexture=normal,pbrMetallicRoughness=dict(
            baseColorTexture=base, metallicRoughnessTexture=texture((255,rough,metal))))
        if m == 4:
            mat.update(emissiveTexture=base,emissiveFactor=[0.68,1,0.95])
        mats.append(mat)
        pos,ns,uv,idx = [],[],[],[]
        for f in polygons:
            x,y,z = (b-a for a,b in zip(f[0],f[1]))
            u,v,w = (b-a for a,b in zip(f[0],f[2]))
            n = (y*w-z*v,z*u-x*w,x*v-y*u)
            length = hypot(*n)
            start = len(pos)
            for p,tex in zip(f,[(0,0),(1,0),(1,1),(0,1)]):
                pos.append((p[0],p[1]-bottom,p[2]))
                ns.append(tuple(t/length for t in n))
                uv.append(tex)
            for i in range(2,len(f)):
                idx.extend([(start,),(start+i-1,),(start+i,)])
        parts.append(dict(material=len(mats)-1,indices=attr(idx,"SCALAR",True),
            attributes=dict(POSITION=attr(pos,"VEC3"),NORMAL=attr(ns,"VEC3"),TEXCOORD_0=attr(uv,"VEC2"))))
    doc = dict(asset=dict(version="2.0"),scene=0,scenes=[dict(nodes=[0])],nodes=[dict(mesh=0)],
               meshes=[dict(primitives=parts)],materials=mats,images=images,
               textures=[dict(source=i) for i in range(len(images))],
               accessors=access,bufferViews=views,buffers=[dict(byteLength=len(data))])
    js = json.dumps(doc,separators=(",",":")).encode()
    js += b" "*(-len(js)%4)
    (OUT/(name+".glb")).write_bytes(pack("<4sIII4s",b"glTF",2,28+len(js)+len(data),len(js),b"JSON")
                                    +js+pack("<I4s",len(data),b"BIN\0")+data)
    faces.clear()


def balcony(a,b,r,y,width,count):
    arc(3,r+0.14,width-0.24,y-1.65,1.39,a,b,0.09)
    arc(5,r+0.06,width-0.16,y-0.73,0.12,a,b)
    arc(2,r-0.015,0.065,y-0.09,0.065,a,b)
    arc(2,r+0.13,0.047,y+0.53,0.046,a,b)
    arc(5,r+0.13,0.025,y+0.19,0.025,a,b)
    for i in range(count):
        start = a+(b-a)*i/count
        end = a+(b-a)*(i+1)/count
        arc(0,r,width,y-0.39,0.39,start+0.05,end-0.05,0.045)
        arc(2,r+0.13,0.04,y,0.55,start,start+0.18)
        arc(1,r+0.18,0.31,y-5.6,4.1,start,start+1.0)
        arc(4,r+0.03,0.06,y-0.59,0.065,start+1,start+4)
        if i%3 == 0:
            for j in range(5):
                arc(3,r+0.44,0.46-j*0.05,y,0.012,start+2+j*0.7,start+2.18+j*0.7)
        arc(2,r+width-0.38,0.045,y,0.014,start,end)


def station():
    balcony(-36,30,10,-0.65,3.35,6)
    balcony(30,150,10,-2.75,3.35,10)
    balcony(150,239,10,-0.65,3.35,8)
    # Service bridges with a dark keel and double edge rails.
    for x in [-10.3,5.95]:
        def beam(m,z,d,y,h):
            arc(m,x,4.35,y,h,z,z+d,straight=True)
        beam(1,-1.62,1.24,-1.23,0.51)
        beam(0,-1.72,1.44,-0.76,0.18)
        for z in (-1.68,-0.36):
            beam(2,z,0.045,-0.15,0.045)
            beam(4,z,0.04,-0.56,0.035)
            for i in range(5):
                arc(2,x+1.06*i,0.04,-0.59,0.46,z,z+0.04,straight=True)
    for a in [30,149]:
        arc(1,10.1,3.15,-6.35,5.55,a,a+1)
        arc(2,10.05,0.11,-4.42,3.5,a,a+1)
    # Recessed arc lamps and radial ties beneath the two raised galleries.
    for a,b in [(-36,30),(150,239)]:
        arc(1,10.4,1.9,-4.32,0.35,a,b,0.06)
        arc(2,10.34,0.08,-4.12,0.06,a,b)
        for t in range(a,b-7,9):
            arc(4,10.31,0.07,-4.27,0.048,t,t+5)
            arc(5,9.32,2.4,-5.8,0.35,t,t+1.5)
    for i in range(24):
        a = 15*i
        arc(1,8.9,1.36,-12.6,6.55,a,a+14.95)
        arc(5,8.62,1.84,-6.41,0.48,a,a+14.95,0.055)
        arc(3,8.64,0.26,-11.9,5.5,a,a+1.2)
        arc(4,8.58,0.15,-6.82,0.08,a+4,a+7)
        arc(2,8.55,0.08,-6.02,0.05,a,a+15)
    export("dawn_observatory",-12.6)
    for a,b in [(-36,30),(150,239)]:
        arc(1,13.32,1.5,-6,5.15,a,b)
        for i in range(8):
            t = a+(b-a)*i/8
            arc(0,13.19,2.92,-0.88,2.01,t+0.09,t+(b-a)/8-0.09,0.14)
            arc(1,15.09,0.12,1.13,0.018,t,t+(b-a)/8)
            arc(2,14.96,0.028,1.13,0.014,t,t+(b-a)/8)
            for j in range(4):
                arc(1,14.67,0.33 if j==0 else 0.15,1.13,0.014,t+1+j*0.6,t+1.12+j*0.6)
            arc(2,13.17,0.055,0.72,0.051,t,t+(b-a)/8)
        export("dawn_east" if a<0 else "dawn_west",-6)
    arc(3,7.6,2.0,-19,7,0,360)
    arc(2,7.45,0.25,-16.8,0.085,0,360)
    for i in range(18):
        a = i*20
        arc(5,6.9,2.4,-12.64,0.65,a,a+19.9,0.08)
        arc(1,6.96,0.72,-18.75,6.2,a,a+2.3)
        arc(4,6.9,0.12,-14.86,0.075,a,a+2.3)
        arc(2,6.81,0.8,-18.1,0.16,a,a+20)
    export("dawn_iris",-19)


if __name__ == "__main__":
    station()
