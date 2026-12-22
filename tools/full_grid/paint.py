# follow painted grid boxes back from the first places by matching the paint round each
from lib import *
from scipy.ndimage import uniform_filter
from concurrent.futures import ProcessPoolExecutor
SEED={'spa2013':[(-7.7,-.8),(-16.3,-7.5)],'spa2013_gp':[(-7.3,-1.0),(-15.7,-7.6)]}
def bright(s):
    a=np.asarray(s.pic).astype(float).mean(2); return a-uniform_filter(a,41)
def patch(a,s,d,l):
    r=int(round((s.ah-d)*10)); c=int(round((25-l)*10)); 
    if r-15<0 or r+30>s.rows or c-16<0 or c+16>500: return None
    return a[r-15:r+30,c-16:c+16]
def ncc(p,q):
    p=p-p.mean(); q=q-q.mean(); n=np.sqrt((p*p).sum()*(q*q).sum()); return (p*q).sum()/n if n>0 else 0
def follow(c):
    s=S(c); a=bright(s); q=SEED.get(c) or [s.to_strip(x[0],x[2]) for x in s.slots][:6]
    if len(q)<2: return c,[],[]
    pitch=16.0 if c in SEED else (q[0][0]-q[2][0] if len(q)>2 else 16)
    lanes=[]
    for k in (0,1):
        got=[(q[k][0],q[k][1],1.0)]; t=patch(a,s,*q[k]); vl=0; miss=0
        if t is None: lanes.append(got); continue
        pit=pitch; ref=got[0]
        while len(got)<18:
            d0,l0=got[-1][0]-pit,got[-1][1]+vl; best=(-1,)
            for dd in np.arange(-2.5,2.51,.1):
                for dl in np.arange(-1.2,1.21,.1):
                    p=patch(a,s,d0+dd,l0+dl)
                    if p is None: continue
                    v=ncc(t,p)
                    if v>best[0]: best=(v,d0+dd,l0+dl)
            if best[0]<.45: break
            vl=np.clip(best[2]-got[-1][1],-1.5,1.5); pit=got[-1][0]-best[1]; got.append((best[1],best[2],best[0]))
        lanes.append(got)
    return c,lanes,pitch
if __name__=='__main__':
    import pickle
    cs=open('courses.txt').read().split(); R={}
    with ProcessPoolExecutor(8) as e:
        for c,l,p in e.map(follow,cs):
            R[c]=l
            if l: print(f"{c:25s} pitch {p:5.1f}",' | '.join(f"{len(g)}: "+' '.join('%.0f/%.1f(%.2f)'%x for x in (g[1:4]+g[-1:])) for g in l))
    pickle.dump(R,open('paint.pkl','wb'))
