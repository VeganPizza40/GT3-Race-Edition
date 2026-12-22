# 32 places on every course: painted boxes first, then two columns on behind along the road
from lib import *
import pickle,sys,json,os
from scipy.ndimage import uniform_filter1d, median_filter
from concurrent.futures import ProcessPoolExecutor
PAINT=pickle.load(open('paint.pkl','rb'))
LONG='adelaide2011 fisco_gt4 fisco_old_gt4 grandvalley_east_gt4 new_fisco_gt4 new_fisco_gt_gt4 r_grandvalley_east_gt4 spa2013 spa2013_gp suzuka_east_gt4 suzuka_gt4 mini_gt4'.split()
# painted boxes read off the pictures: front of box (m from the line), across (m, left +); cars between them (fill)
HAND={'hongkong_gt4':([(-8.0,-4.5),(-25.1,5.4),(-41.1,-.4),(-58.2,8.8)],3),
      'r_hongkong_gt4':([(-41.2,2.4),(-59.3,-3.5),(-74.8,5.1),(-91.2,-1.7),(-108.4,6.7)],3)}
MORE={'adelaide2011':[(-180.25, -8.35), (-180.6, -2.39), (-198.83, -7.36), (-197.19, -1.45), (-214.73, -1.16), (-212.27, 4.04)]} # (past what the matching followed)
HAND['interlagos']=([(-5.04, 2.26), (-10.6, 10.93), (-20.42, 2.62), (-26.13, 10.93), (-35.69, 2.78), (-41.45, 10.99), (-51.06, 2.52), (-57.04, 10.57), (-66.49, 2.15), (-72.57, 10.31), (-82.01, 1.43), (-88.09, 9.69), (-97.34, 0.96), (-103.52, 8.86), (-112.77, 0.18), (-119.0, 8.02), (-128.09, -0.75), (-134.27, 7.14), (-142.53, -1.79), (-148.51, 6.0), (-156.75, -2.63), (-162.36, 5.58), (-170.88, -3.4), (-176.44, 4.91), (-184.75, -4.44), (-190.52, 4.28), (-198.73, -5.48), (-204.65, 3.35)],1)
FRESH='assisi_gt4 r_assisi_gt4 capri_gt4 r_capri_gt4 grandcanyon_gt4 r_grandcanyon_gt4 paris_rally_gt4 r_paris_rally_gt4 nursnow_gt4 r_nursnow_gt4 icerace_gt4 r_icerace_gt4 yosemite_dirt_gt4 r_yosemite_dirt_gt4 yosemite_dirt_short_gt4 r_yosemite_dirt_short_gt4 smtnorth r_smtnorth'.split()
KEEP={'smtnorth':2,'r_smtnorth':2}
OPT={}
PITCH={'montecarlo_gt4':26} # painted at the course's own spacing: so many places
if __name__!='__main__' or True:
    try: OPT=json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'opt.json')))
    except Exception: pass
L,W=4.7,2.0 # a car: nose 0.2 m past its place
class Road:
    def __init__(r,s,front,mid,opt):
        k=np.arange(int((s.ah-front)*10),min(int((s.ah-front)*10)+4500,s.rows))
        under=s.mat[k][:,236:264].ravel(); under=under[under!=255]
        v,n=np.unique(under,return_counts=True); ok=set(v[n>.04*n.sum()].tolist()); tar=n[np.isin(v,(0,7,8,9))].sum()/n.sum()
        if ok&{0,7,8,9}: ok|={0,7,8,9}
        ok-={1}
        if tar>.8: ok&={0,7,8,9}
        ok|=set(opt.get('ok',[])); r.ok=ok; bad=opt.get('bad',0x41); r.good=np.isin(s.mat,list(ok))&(s.wall==0)&((s.flag&bad)==0); r.s=s
        # holes of a cell or two (triangle seams) closed
        g=r.good; r.good=g|(np.roll(g,1,0)&np.roll(g,-1,0)&(s.wall==0))|(np.roll(g,1,1)&np.roll(g,-1,1)&(s.wall==0))
        r.front=front; r0=int((s.ah-front)*10); cur=int((25-mid)*10); lo=[];hi=[]
        for q in range(r0,min(r0+6000,s.rows)):
            z=r.good[q]; i=np.flatnonzero(z)
            if not len(i): lo.append(lo[-1] if lo else -5); hi.append(hi[-1] if hi else 5); continue
            if not z[cur]: cur=int(i[np.abs(i-cur).argmin()])
            b=np.flatnonzero(~z[:cur]); a=b[-1]+1 if len(b) else 0
            b=np.flatnonzero(~z[cur:]); e=cur+b[0]-1 if len(b) else 499
            hi.append(25-a*.1); lo.append(25-(e+1)*.1); m=(a+e)//2
            cur=int(np.clip(cur,a+20,e-20)) if e-a>60 else m
        r.lo=median_filter(np.array(lo),9); r.hi=median_filter(np.array(hi),9)
    def i(r,d): return int(np.clip((r.front-d)*10,0,len(r.lo)-1))
    def free(r,d,lat): # share of a car box on good road, world exact
        return 0
def centre(r,d0,c0,h,total,mode):
    # the two columns' middle from d0 back: parallel to the road, inside it
    n=len(r.lo); lo,hi=r.lo,r.hi; k0=r.i(d0); c=np.zeros(n); c[:k0+1]=c0; cur=c0
    dl=uniform_filter1d(np.gradient(lo),31); dh=uniform_filter1d(np.gradient(hi),31)
    for k in range(k0+1,n):
        if mode=='mid': t=(lo[k]+hi[k])/2; cur+=np.clip(t-cur,-.02,.02)+(dl[k]+dh[k])/2*0
        else: cur+=dl[k] if abs(dl[k])<abs(dh[k]) else dh[k]
        m=min(h+W/2+.6,(hi[k]-lo[k])/2)
        cur=min(max(cur,lo[k]+m),hi[k]-m); c[k]=cur
    return uniform_filter1d(c,61,mode='nearest')
def layout(c):
    s=S(c); o=OPT.get(c,{}); own=[s.to_strip(a[0],a[2]) for a in s.slots][:8]
    place=[]; note=''; fill=1
    if c in HAND: place,fill=HAND[c]; place=list(place); note='painted, filled between' if fill>1 else f'painted {len(place)}'
    elif c in LONG:
        A,B=[list(x) for x in PAINT[c]]
        A=[x[:2] for x in A]; B=[x[:2] for x in B]
        pit=np.median(-np.diff([x[0] for x in (A if len(A)>len(B) else B)]))
        # a lane that stops short: carried on by the other's boxes
        def carry(P,Q,later):
            off=np.median([q[1]-p[1] for p,q in zip(P,Q)]); lag=np.median([q[0]-p[0] for p,q in zip(P,Q)])
            P+= [(q[0]-lag,q[1]-off) for q in Q[len(P):]]
        m=len(A),len(B)
        if len(A)<len(B): carry(A,B,0)
        elif len(B)<len(A): carry(B,A,1)
        for a,b in zip(A,B): place+=[a,b]
        place=(place+MORE.get(c,[]))[:32]; note=f'painted {len(place)}'
    else:
        n=o.get('n',KEEP.get(c,0) if c in FRESH else 6); place=sorted(own[:n],key=lambda p:-p[0]) if c in ('testcourse',) else own[:n]; note=f'own {n}'
    front=o.get('front',place[0][0] if place else own[0][0])
    mid=(place[0][1]+place[1][1])/2 if len(place)>1 else o.get('mid',own[0][1])
    r=Road(s,front,mid,o)
    side=1 if len(place)<2 or place[0][1]>place[1][1] else -1
    if len(place)>2: side=(1 if place[-1][1]<place[-2][1] else -1)*(1 if len(place)%2==0 else -1)
    if o.get('side'): side=o['side']
    # finer spacing between the painted boxes
    if fill>1:
        lag=np.mean(-np.diff([p[0] for p in place]))/fill # (one car every `lag` down each lane... stagger lag/2)
        col=[[p for p in place[0::2]],[p for p in place[1::2]]]; new=[]
        pitch=np.mean(-np.diff([p[0] for p in place]))*2/fill
        A=[(place[0][0]-j*pitch) for j in range(16)]; f0=place[1][0]+np.floor((A[0]-pitch*.2-place[1][0])/pitch)*pitch
        B=[f0-j*pitch for j in range(16)]
        pts=[]
        for P,dq in ((col[0],A),(col[1],B)):
            x=[p[0] for p in P]; y=[p[1] for p in P]; z=np.polyfit(x,y,1) if len(P)<3 else np.polyfit(x,y,1)
            pts.append([(d,float(np.interp(d,x[::-1],y[::-1]) if x[-1]<=d<=x[0] else np.polyval(z,d))) for d in dq if d>=min(x)-pitch*.1])
        place=[]
        for j in range(16):
            for P in pts:
                if j<len(P): place.append(P[j])
        k=min(len(pts[0]),len(pts[1]))*2; place=place[:k]
    h=abs(place[0][1]-place[1][1])/2 if len(place)>1 else o.get('sep',4.6)/2
    if o.get('sep') and len(place)<2: h=o['sep']/2
    if len(place)>2:
        c0=(place[-1][1]+place[-2][1])/2; h=abs(place[-1][1]-place[-2][1])/2; d0=place[-1][0]
        if fill>1: h=min(h,4)
    else: d0,c0=(place[-1][0] if place else front),mid
    if o.get('sep2'): h=o['sep2']/2
    own_step=(place[0][0]-place[-1][0])/(len(place)-1) if len(place)>2 else 8
    step=o.get('step',(min(own_step,8) if c in LONG else own_step) if c in LONG or fill>1 else float(np.clip(own_step,7,8)))
    cc=centre(r,d0,c0,h,0,'mid' if (c in FRESH or o.get('mid_road')) else 'edge')
    if o.get('knots'):
        K=np.array(sorted(o['knots'])); dd=front-np.arange(len(cc))*.1; m=(dd<=K[-1,0]); 
        g=cc.copy(); g[m]=np.interp(dd[m],K[:,0],K[:,1]); cc=uniform_filter1d(g,81,mode='nearest')
    slope=-np.gradient(cc)/.1; slope=uniform_filter1d(slope,41,mode='nearest')
    # the first car behind keeps the pattern: a step behind the last, in the other lane
    out=[]
    def world(d,lat,sl):
        q=np.interp(s.ah-d,(np.arange(s.rows)+.5)*.1,np.arange(s.rows)); k=int(np.clip(q,0,s.rows-1)); p=s.st[k]
        fx,fz=p[3],p[4]; al=d-(s.ah-(k+.5)*.1); x=p[0]+fx*al+fz*lat; z=p[2]+fz*al-fx*lat
        gx,gz=fx+sl*fz,fz-sl*fx; n=np.hypot(gx,gz); return x,z,gx/n,gz/n
    # road frame for the test, about the place
    cells=[(a,b) for a in np.arange(-L+.2,.21+.3,.25) for b in np.arange(-W/2-.2,W/2+.21,.2)]
    A=np.array(cells)
    def clear(P):
        x,z,fx,fz=P; X=x+fx*A[:,0]+fz*A[:,1]; Z=z+fz*A[:,0]-fx*A[:,1]
        d=np.hypot(s.st[:,0]-x,s.st[:,2]-z); k=int(d.argmin()); a,b=max(k-30,0),min(k+90,s.rows); st=s.st[a:b]
        al=(X[:,None]-st[:,0])*st[:,3]+(Z[:,None]-st[:,2])*st[:,4]; j=np.abs(al).argmin(1); t=st[j]
        lat=(X-t[:,0])*t[:,4]-(Z-t[:,2])*t[:,3]; col=np.floor((25-lat)*10).astype(int); ok=(col>=0)&(col<500); g=np.zeros(len(X),bool)
        g[ok]=r.good[(a+j)[ok],col[ok]]; return g.mean()
    def poly(P): 
        x,z,fx,fz=P; a=np.linspace(-L+.2,.2,12); b=np.linspace(-W/2,W/2,5); G=np.array([(u,v) for u in a for v in b])
        return np.c_[x+fx*G[:,0]+fz*G[:,1],z+fz*G[:,0]-fx*G[:,1]]
    def gap(P):
        if not out: return 99
        p=poly(P); return min(np.sqrt(((p[:,None]-poly(q)[None])**2).sum(2)).min() for q in out[-6:])
    moved=[]; lats=[]
    def put(d,lat,sl,n):
        best=None
        for dd in (0,-.5,-1,-1.5,-2,-3,-4):
            for dl in sorted(np.arange(-3,3.01,.25),key=abs):
                cost=abs(dl)+abs(dd)*.6
                if best and cost>=best[0]: continue
                P=world(d+dd,lat+dl,sl)
                if clear(P)>=.999 and gap(P)>=o.get('gap',.9): best=(cost,d+dd,lat+dl,P)
        if best is None: P=world(d,lat,sl); out.append(P); lats.append((d,lat)); moved.append((n,'FAIL',round(clear(P),2),round(gap(P),1))); return d
        out.append(best[3]); lats.append((best[1],best[2]))
        if best[0]>.3: moved.append((n,round(best[1]-d,1),round(best[2]-lat,1)))
        return best[1]
    for n,(d,lat) in enumerate(place[:32]):
        sl=slope[r.i(d0)] if False else None
        # facing: along the lane through the boxes
        same=[p for p in place[n%2::2]]; j=n//2; a=same[max(j-1,0)]; b=same[min(j+1,len(same)-1)]
        sl=(a[1]-b[1])/(a[0]-b[0]) if abs(a[0]-b[0])>3 else (slope[r.i(d-3)])
        if c not in HAND and c not in LONG: # the course's own facing
            q=min(range(len(own)),key=lambda j:abs(own[j][0]-d)+abs(own[j][1]-lat)); y=s.slots[q][3]; p=s.st[int(np.clip((s.ah-d)*10,0,s.rows-1))]
            gx,gz=np.sin(y),np.cos(y)
            if gx*p[3]+gz*p[4]<0: gx,gz=-gx,-gz
            sl=(gx*p[4]-gz*p[3])/(gx*p[3]+gz*p[4])
        put(d,lat,sl,n+1)
    d=lats[-1][0] if lats else front+step
    while len(out)<32:
        n=len(out)+1; d=d-step; k=r.i(d); sd=side if n%2 else -side; kk=r.i(d-2.3)
        if n<=PITCH.get(c,0): d=lats[-2][0]-(own[0][0]-own[4][0])/2; k=r.i(d); kk=r.i(d-2.3)
        d=put(d,cc[kk]+sd*h*1.0 if (r.hi[k]-r.lo[k])/2-W/2-.3>h else cc[kk]+sd*max((r.hi[k]-r.lo[k])/2-W/2-.3,1.1),slope[kk],n)
    return c,note,step,2*h,sorted(r.ok),out,lats,moved
if __name__=='__main__':
    cs=sys.argv[1].split(',') if len(sys.argv)>1 else open('courses.txt').read().split(); R={}
    try: R=pickle.load(open('grid.pkl','rb'))
    except Exception: pass
    with ProcessPoolExecutor(8) as e:
        for x in e.map(layout,cs):
            R[x[0]]=x; print(f"{x[0]:25s} {x[1]:24s} step {x[2]:4.1f} apart {x[3]:4.1f} last {x[6][-1][0]:5.0f} ok{x[4]}  {x[7]}")
    pickle.dump(R,open('grid.pkl','wb'))
