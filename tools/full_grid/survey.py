import subprocess,glob,os,sys
from concurrent.futures import ThreadPoolExecutor
H=os.path.expanduser('~'); D=H+'/Library/Application Support/GT3RaceEdition/GT3RaceEdition'
I=H+'/Documents/GT/Gran Turismo 3/GRANTURISMO3.iso'; T=H+'/Documents/GT/GT3-race-edition/build/gt3tool'
G3="akasaka apricot deepforest grandvalley laguna midfield montecarlo r_akasaka r_apricot r_deepforest r_grandvalley r_midfield r_rome r_route11 r_route5 r_route5_dry r_seattle r_slalom80r r_smtnorth r_smtsouth r_tahitidirt r_tahitimaze r_trialmt rome route11 route5 route5_dry seattle slalom80r smtnorth smtsouth super tahitidirt tahitimaze testcourse trialmt".split()
C={c:'courses/US/'+c for c in G3}
for f in glob.glob(D+'/gt4/files/*_gt4'): C[os.path.basename(f)]=f
for f in glob.glob(D+'/mods/*/files/courses/US/*'):
    if not os.path.basename(f)=='seattle': C[os.path.basename(f)]=f
if __name__=='__main__':
    os.makedirs('s',exist_ok=True)
    def go(c):
        r=subprocess.run([T,'grid-survey',I,C[c],'s/'+c,'behind=%d'%(1050 if 'sarthe' in c else 700),'ahead=%d'%(300 if 'fisco' in c or 'suzuka' in c else 60)],capture_output=True,text=True)
        return c,r.returncode,r.stderr[-200:] if r.returncode else ''
    with ThreadPoolExecutor(6) as e: R=list(e.map(go,sorted(C)))
    print(len(R),[r for r in R if r[1]]); open('courses.txt','w').write('\n'.join(sorted(C)))
