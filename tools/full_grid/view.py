import sys,pickle
from sheets import *
R=pickle.load(open('grid.pkl','rb')); LOOK=330
def one(c,L=LOOK,W=1540,half=12,top=None):
    x=R[c]; s=S(c); la=x[6]; top=la[0][0]+8 if top is None else top
    px=W/L
    if px<6:
        a=np.array(s.pic); s.pic=Image.fromarray(np.stack([maximum_filter(a[:,:,k],3) for k in range(3)],2))
    global HALF
    med=float(np.median([a[1] for a in la])); r=int(round(med*10))
    s.mat=np.roll(s.mat,r,1); s.wall=np.roll(s.wall,r,1); s.pic=Image.fromarray(np.roll(np.array(s.pic),r,1))
    a=np.array(s.pic).astype(int); f=np.roll(s.flag,r,1); a[(f&1)>0]=a[(f&1)>0]//2+np.array([0,0,110]); a[(f&64)>0]=a[(f&64)>0]//2+np.array([90,0,90]); s.pic=Image.fromarray(a.clip(0,255).astype(np.uint8))
    im=strip(s,[],top-L,top,px,half); d=ImageDraw.Draw(im)
    for n,(P,(dd,l)) in enumerate(zip(x[5],la)):
        X,Z,fx,fz=P; pts=[]
        for a,b in ((-4.5,-1),(-4.5,1),(.2,1),(.2,-1)):
            wx,wz=X+fx*a+fz*b,Z+fz*a-fx*b; D=np.hypot(s.st[:,0]-wx,s.st[:,2]-wz); k=int(D.argmin()); p=s.st[k]
            al=(wx-p[0])*p[3]+(wz-p[2])*p[4]; lt=(wx-p[0])*p[4]-(wz-p[2])*p[3]
            pts.append(((s.ah-(k+.5)*.1+al-top+L)*px,(half-(lt-med))*px))
        d.polygon(pts,outline=(255,255,0) if n%2==0 else (0,255,0))
        if px>=4.5 : d.text((pts[0][0]+2,min(p[1] for p in pts)-1),str(n+1),fill=(255,255,255))
    for m in range(int(top-L)//50*50+50,int(top),50): d.line([((m-top+L)*px,0),((m-top+L)*px,5)],fill=(255,80,80)); d.text(((m-top+L)*px+2,0),str(m),fill=(255,120,120))
    for l in range(-10,11,5): d.text((W-28,(half-l)*px-5),'%.0f'%(l+med),fill=(255,120,120))
    return im
if __name__=='__main__':
    from concurrent.futures import ProcessPoolExecutor
    cs=open('courses.txt').read().split() if sys.argv[1]=='all' else sys.argv[2].split(',')
    n=10
    with ProcessPoolExecutor(8) as e: I=list(e.map(one,cs))
    for k in range(0,len(cs),n):
        ims=list(zip(cs[k:k+n],I[k:k+n])); H=sum(i.height+12 for _,i in ims); o=Image.new('RGB',(1540,H)); d=ImageDraw.Draw(o); y=0
        for c,i in ims: d.text((2,y),f'{c}   {R[c][1]}  last {R[c][6][-1][0]:.0f} m',fill=(255,255,255)); o.paste(i,(0,y+12)); y+=i.height+12
        o.save(f'g{k//n:02d}.png' if sys.argv[1]=='all' else sys.argv[1])
