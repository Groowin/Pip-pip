# SPDX-License-Identifier: MIT
# bank.py part seconds : augmented examples as features (int16, x7281) for train2.py
import sys; P=int(sys.argv[1]); LIMS=float(sys.argv[2])
import numpy as np, torch, pickle, time, glob
from scipy.signal import lfilter
from net import feats, SR, HOP, L
torch.set_num_threads(1); rng=np.random.default_rng(100+P)
M=[];A=[];o=0
for f in sorted(glob.glob('syn*.pkl')):
    m,a=pickle.load(open(f,'rb'))
    for t in m: M.append((*t,o)); o+=t[4]
    A.append(a)
A=np.concatenate(A)
ALL=len(sys.argv)>3   # the last training may hear every voice
held=lambda v,s: not ALL and ((v,s) in (('raya',0),('issai',5),('irina',0)) or (v=='libritts' and s>=800))
pos=[m for m in M if m[3] and not held(m[0],m[1])]; neg=[m for m in M if not m[3] and not held(m[0],m[1])]
S1={"Эдит","Эдит!","Эдит?","Эдит,","Эй, Эдит","Сәлем, Эдит","Эди́т"}
alone=lambda m: m[2] in S1 or m[2][0]=='#' or m[0]=='libritts' and m[2][0]!='+'
solo=[m for m in pos if alone(m)]
follow=[m for m in pos if not alone(m)]
NEG=[np.load(f'{l}_train.npy',mmap_mode='r') for l in ('kk_kz','ru_ru')]
if P==0: print(len(solo),len(follow),len(neg),flush=True)
def real(n):
    a=NEG[int(rng.random()>.65)]; s=int(rng.integers(len(a)-n)); return a[s:s+n].astype(np.float32)
def noise(n):
    k=rng.integers(5); w=rng.normal(size=n)
    if k==0: x=w
    elif k==1: x=lfilter([1],[1,-.97],w)
    elif k==2: x=lfilter([1],[1,-.8],w)
    elif k==3: x=sum(real(n)*rng.uniform(.3,1) for _ in range(4))
    else:
        t=np.arange(n)/SR; x=sum(np.sin(2*np.pi*rng.uniform(80,3000)*t)*(.5+.5*np.sign(np.sin(2*np.pi*rng.uniform(.5,6)*t))) for _ in range(3))+.05*w
    return x/(np.sqrt((x**2).mean())+1e-6)
def reverb(x):
    t=rng.uniform(.05,.5); n=int(t*SR); h=rng.normal(size=n)*np.exp(-6.9*np.arange(n)/n)*rng.uniform(.02,.2); h[0]=1
    m=1<<int(np.ceil(np.log2(len(x)+n))); return np.fft.irfft(np.fft.rfft(x,m)*np.fft.rfft(h,m),m)[:len(x)]
def eq(x):
    g=rng.uniform(-7,7,9)/20; X=np.fft.rfft(x); X*=10**np.interp(np.linspace(0,1,len(X)),np.linspace(0,1,9),g); return np.fft.irfft(X,len(x))
# a hand over the microphone, a pocket, a table: whole ends of the spectrum are gone
def dull(x):
    X=np.fft.rfft(x); f=np.fft.rfftfreq(len(x),1/SR); X/=(1+(f/np.exp(rng.uniform(np.log(500),np.log(4000))))**2)**(rng.uniform(.5,1.2)); return np.fft.irfft(X,len(x))
def thin(x):
    X=np.fft.rfft(x); f=np.fft.rfftfreq(len(x),1/SR)+1; X/=(1+(rng.uniform(150,600)/f)**2)**(rng.uniform(.5,1)); return np.fft.irfft(X,len(x))
def one():
    r=rng.random(); y=0; lo=hi=0
    if r<.5: m=(solo if rng.random()<.75 else follow); m=m[rng.integers(len(m))]; y=1
    elif r<.85: m=neg[rng.integers(len(neg))]
    else: m=None
    z=np.zeros(L,np.float32)
    if not m and rng.random()<.7: z=real(L)
    if m:
        x=A[m[5]:m[5]+m[4]].astype(np.float32); x/=np.abs(x).max()+1e-6
        nz=np.nonzero(np.abs(x)>.03)[0]; x=x[nz[0]:nz[-1]+1]
        if rng.random()<.6: k=rng.uniform(.80,1.25); x=np.interp(np.arange(0,len(x)-1,k),np.arange(len(x)),x)
        x=x[:L-3200]; single=m in soloset if y else False
        s=int(rng.integers(800,max(L-len(x)-2400,801))); z[s:s+len(x)]=x
        # where the name ends: the whole clip, or about its first half second
        end=s+len(x) if single else s+min(len(x),9000)
        if y: lo=max((end-2400)//HOP,0); hi=min(end//HOP+(10 if single else 14),L//HOP-1)
        if rng.random()<.35 and s>4800: q=real(s-1600); z[:s-1600]+=q/(np.abs(q).max()+1)*rng.uniform(.2,1)
    if rng.random()<.45: z=reverb(z)
    if rng.random()<.6: z=eq(z)
    r=rng.random(); z=dull(z) if r<.35 else thin(z) if r<.5 else z
    z=z/(np.abs(z).max()+1e-6); lvl=np.exp(rng.uniform(np.log(500),np.log(26000)))
    x=z*lvl*(np.exp(rng.uniform(.2,1.4)) if rng.random()<.15 else 1)                  # shouted into it: clipped
    x=np.clip(x,-32768,32767)+noise(L)*lvl*10**(-rng.uniform(8,65)/20)+rng.normal(size=L)*np.exp(rng.uniform(np.log(2),np.log(60)))
    return np.clip(x,-32768,32767).astype(np.float32),y,lo,hi
soloset=set(solo); T=time.time(); X=[];Y=[]
while time.time()-T<LIMS:
    b=[one() for _ in range(64)]
    f=feats(torch.tensor(np.stack([i[0] for i in b]))).numpy(); X.append(np.clip(f*7281,-32768,32767).astype(np.int16)); Y+=[i[1:] for i in b]
np.save(f'bank{P}.npy',np.concatenate(X)); np.save(f'bankl{P}.npy',np.array(Y,np.int32)); print(P,len(Y),flush=True)
