import csv,pickle,sys,os,re,numpy as np
R=pickle.load(open('grid.pkl','rb')); cs=open('courses.txt').read().split(); res=[]
for c in cs:
    f=f'run/{c}.csv'
    if not os.path.exists(f) or os.path.getsize(f)<1000: print(c,'NO DATA'); continue
    C={}
    for r in csv.reader(open(f)):
        if r[0]=='car': continue
        C.setdefault(int(r[0]),{})[int(r[1])]=r
    P=R[c][5]; note=[]
    if len(C)!=32: note.append(f'{len(C)} cars')
    s0=min(C[0]); off=[]
    surf0=[]
    for k in C:
        r=C[k][min(C[k])]; x,z=float(r[3]),-float(r[4]); X,Z,fx,fz=P[k]; al=(x-X)*fx+(z-Z)*fz; la=abs((x-X)*fz-(z-Z)*fx)
        if not(-3.5<al<-0.8) or la>.3: off.append((k+1,round(al,1),round(la,1)))
        surf0.append(r[15])
    if off: note.append(f'not on place {off[:4]}')
    odd=[(k+1,s) for k,s in enumerate(surf0) if s!=max(set(surf0),key=surf0.count)]
    if odd: note.append(f'surfaces {odd[:6]} usual {max(set(surf0),key=surf0.count)}')
    S=sorted(C[0]); v=lambda k,t: float(C[k][s0+int(t*60)][5]) if s0+int(t*60) in C[k] else float(C[k][max(C[k])][5])
    a=[v(k,5) for k in C]; b=[max(v(k,t) for t in (8,9,10)) for k in C]
    slow=[(k+1,round(a[k])) for k in range(len(a)) if a[k]<30]; stuck=[(k+1,round(b[k])) for k in range(len(b)) if b[k]<30]
    if slow: note.append(f'slow at 5 s {slow}')
    if stuck: note.append(f'STUCK at 10 s {stuck}')
    res.append((c,min(a),np.median(a),min(b))); 
    print(f'{c:25s} 5s min {min(a):4.0f} med {np.median(a):4.0f}  10s min {min(b):4.0f}  {" | ".join(note)}')
