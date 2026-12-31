# SPDX-License-Identifier: MIT
# ev.py model.pt : held-out voices and hours of real held-out speech
import sys,pickle,numpy as np,torch
from net import *
net=Net(); net.load_state_dict(torch.load(sys.argv[1])); net.eval(); r=np.random.default_rng(5)
def smooth(z): return np.convolve(z,np.ones(3)/3,'full')[:len(z)]
@torch.no_grad()
def score(x): return smooth(net(feats(torch.tensor(np.asarray(x,np.float32))[None]))[0].numpy())
held=lambda v,s: (v,s) in (('raya',0),('issai',5),('irina',0)) or (v=='libritts' and s>=800)
P=[];N=[]
for p in range(3):
    m,a=pickle.load(open(f'syn{p}.pkl','rb')); o=0
    for t in m:
        if held(t[0],t[1]):
            for amp,sn in ((8000,0),(1200,60),(1200,150)):
                x=np.concatenate([np.zeros(12800),a[o:o+t[4]].astype(np.float32)*amp,np.zeros(9600)]); x=x+r.normal(size=len(x))*(sn+10)
                (P if t[3] else N).append((score(x)[30:].max(),t[0],t[2],amp,sn))
        o+=t[4]
FA=[]; H=0
for f in ('kk_kz_test','ru_ru_test','kk_kz_dev'):
    a=np.load(f+'.npy',mmap_mode='r'); H+=len(a)/SR/3600; z=[]
    for s in range(0,len(a),SR*300): z.append(score(a[s:s+SR*300+3200]))
    FA.append(np.concatenate(z))
def fa(th):
    n=[]
    for z in FA:
        i=np.nonzero(z>th)[0]; n.append(0 if not len(i) else 1+(np.diff(i)>50).sum())
    return n
ps=np.array([p[0] for p in P]); ns=np.array([p[0] for p in N]); kk=np.array([p[1]!='libritts' for p in P])
print('pos',len(P),'lookalikes',len(N),'real hours',round(H,1))
for th in (-1,0,1,2,3,4,5,6): print(th,'hit %.3f (kk/ru %.3f) lookalike %.3f false/h %.2f'%((ps>th).mean(),(ps[kk]>th).mean(),(ns>th).mean(),sum(fa(th))/H),fa(th))
for c in ((8000,0),(1200,60),(1200,150)): print(c,round((ps[[p[3:]==c for p in P]]>2).mean(),3))
from collections import Counter; print(Counter(p[2] for p in P if p[0]<2).most_common(8)); print(Counter(p[2] for p in N if p[0]>2).most_common(10))
