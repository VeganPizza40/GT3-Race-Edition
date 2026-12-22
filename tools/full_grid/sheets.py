import sys,os
from lib import *
import lib
from scipy.ndimage import maximum_filter
def sh(c,L,px,half,marks=None,pad=15):
    s=S(c); q=[s.to_strip(a[0],a[2]) for a in s.slots][:8]
    a=np.array(s.pic); s.pic=Image.fromarray(np.stack([maximum_filter(a[:,:,k],3) for k in range(3)],2))
    top=max(a[0] for a in q)+pad; mid=float(np.median([a[1] for a in q]))
    # shift columns so the grid is centred
    sh_=int(round(mid*10)); s.mat=np.roll(s.mat,sh_,1); s.wall=np.roll(s.wall,sh_,1); s.pic=Image.fromarray(np.roll(np.array(s.pic),sh_,1))
    mk=[(d,l-mid,(255,255,0),str(i+1)) for i,(d,l) in enumerate(q)] if marks is None else [(d,l-mid,(0,255,0) if i%2 else (255,255,0),str(i+1)) for i,(d,l) in enumerate(marks)]
    return strip(s,mk,top-L,top,px,half),top
if __name__=='__main__':
    cs=open('courses.txt').read().split(); n=7
    for k in range(0,len(cs),n):
        ims=[]
        for c in cs[k:k+n]: i,t=sh(c,220,7,13); ims.append((f'{c}  right end {t:.0f} m from line',i))
        H=sum(i.height+12 for _,i in ims); o=Image.new('RGB',(ims[0][1].width,H)); d=ImageDraw.Draw(o); y=0
        for c,i in ims: d.text((2,y),c,fill=(255,255,255)); o.paste(i,(0,y+12)); y+=i.height+12
        o.save(f'p{k//n:02d}.png')
