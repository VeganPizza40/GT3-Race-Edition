import numpy as np
from PIL import Image,ImageDraw
Image.MAX_IMAGE_PIXELS=None
class S:
    def __init__(s,c):
        L=open(f's/{c}.txt').read().split('\n'); s.c=c
        h=L[0].split(); s.rows,s.cols,s.lap,s.ah=int(h[1]),int(h[3]),float(h[5]),float(h[7])
        s.slots=np.array([[float(x) for x in l.split()[1:]] for l in L if l.startswith('slot')])
        s.st=np.array([[float(x) for x in l.split()[1:]] for l in L if l.startswith('p ')])
        b=np.fromfile(f's/{c}.bin',np.uint8).reshape(s.rows,s.cols,2)
        s.mat=b[:,:,0]; s.flag=b[:,:,1]&0x7f; s.wall=b[:,:,1]>>7
        s.pic=Image.open(f's/{c}.png').convert('RGB')
        a=np.asarray(s.pic); m=a[s.mat<2]; 
        if len(m) and m.mean()>215: s.pic=Image.fromarray((np.clip((a.astype(float)-150)*1.0,0,105)*2.2).astype(np.uint8))
    def to_strip(s,x,z): # -> distance (m from the start line), lat (left +)
        d=np.hypot(s.st[:,0]-x,s.st[:,2]-z); r=int(d.argmin()); p=s.st[r]
        lat=(x-p[0])*p[4]-(z-p[2])*p[3]
        al=(x-p[0])*p[3]+(z-p[2])*p[4]
        return s.ah-(r+.5)*.1+al,lat
    def world(s,d,lat):
        r=int(np.clip((s.ah-d)/.1,0,s.rows-1)); p=s.st[r]
        return p[0]+p[4]*lat,p[2]-p[3]*lat,p[1],np.arctan2(-p[3],-p[4]) # yaw fixed later
def strip(s,marks,d0,d1,px,half=18):
    # travel to the right; left of the road up
    r0,r1=int((s.ah-d1)*10),int((s.ah-d0)*10); c0,c1=int((25-half)*10),int((25+half)*10)
    a=np.array(s.pic)[r0:r1,c0:c1].astype(float)
    m=s.mat[r0:r1,c0:c1]; w=s.wall[r0:r1,c0:c1]
    off=~np.isin(m,(0,1,7,8,9)); a[off]=a[off]*.6+np.array([90,0,0])*.4
    a[w>0]=[0,255,255]
    im=Image.fromarray(np.clip(a,0,255).astype(np.uint8)).transpose(Image.ROTATE_270).transpose(Image.FLIP_LEFT_RIGHT)
    im=im.transpose(Image.FLIP_LEFT_RIGHT)
    W=int((d1-d0)*px); H=int(2*half*px)
    im=Image.fromarray(np.asarray(im)); im=im.resize((W,H),Image.LANCZOS)
    dr=ImageDraw.Draw(im)
    for (d,l,col,t) in marks:
        x0,x1=(d-4.5-d0)*px,(d-d0)*px; y0,y1=(half-l-.95)*px,(half-l+.95)*px
        dr.rectangle([x0,y0,x1,y1],outline=col)
        if t: dr.text((x0+2,y0-1),t,fill=col)
    x=(0-d0)*px; dr.line([x,0,x,H],fill=(255,0,255))
    return im
