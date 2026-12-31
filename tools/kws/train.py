# SPDX-License-Identifier: MIT
# train.py seconds out.pt [init.pt] : trains on bank*.npy, real speech straight from its features, hard parts mined again and again
import sys; LIM=float(sys.argv[1]); OUT=sys.argv[2]; INIT=sys.argv[3] if len(sys.argv)>3 else None
import numpy as np, torch, torch.nn.functional as F, time, math, glob, os
from net import Net, feats, SR, HOP, WIN, NM
torch.set_num_threads(4); torch.manual_seed(0); g=np.random.default_rng(3); T0=time.time()
fs=sorted(glob.glob('bank[0-9]*.npy')); X=np.concatenate([np.load(f) for f in fs]); Y=np.concatenate([np.load(f.replace('bank','bankl')) for f in fs])
ip=np.nonzero(Y[:,0]==1)[0]; inn=np.nonzero(Y[:,0]==0)[0]; W=X.shape[2]; print(X.shape,len(ip),len(inn),flush=True)
if not os.path.exists('real.npy'):
    R=[]
    for l in ('kk_kz','ru_ru'):
        a=np.load(f'{l}_train.npy',mmap_mode='r')
        for s in range(0,len(a)-SR*60,SR*60): R.append(np.clip(feats(torch.tensor(np.array(a[s:s+SR*60],np.float32))[None])[0].numpy()*7281,-32768,32767).astype(np.int16))
    np.save('real.npy',np.stack(R))
R=np.load('real.npy',mmap_mode='r'); R=np.array(R); print('real',R.shape,round(time.time()-T0),flush=True)
RT=R.shape[2]; hard=[]
net=Net()
if INIT: net.load_state_dict(torch.load(INIT))
LR=4e-3 if not INIT else 1.5e-3
opt=torch.optim.AdamW(net.parameters(),LR,weight_decay=1e-2); it=0; run=[]; last=T1=time.time()
def mine():
    net.eval(); hard.clear()
    with torch.no_grad():
        for k in range(0,len(R),16):
            z=net(torch.tensor(R[k:k+16].astype(np.float32))/7281).numpy()
            for j in range(len(z)):
                q=z[j].copy()
                for _ in range(3):
                    t=int(q.argmax())
                    if q[t]<-3: break
                    hard.append((q[t],k+j,t)); q[max(t-25,0):t+25]=-99
    hard.sort(reverse=True); del hard[4000:]; net.train()
while time.time()-T1<LIM:
    fr=(time.time()-T1)/LIM
    for p in opt.param_groups: p['lr']=LR*min(1,(it+1)/200)*(.5+.5*math.cos(math.pi*fr))+2e-5
    a=ip[g.integers(len(ip),size=64)]; b=inn[g.integers(len(inn),size=32)]; x=[X[a],X[b]]; y=np.concatenate([Y[a],Y[b],np.zeros((64,3),np.int32)])
    rr=np.empty((64,NM,W),np.int16)
    for i in range(64):
        if hard and i<40: _,m,t=hard[int(len(hard)*g.random()**1.5)]; s=int(np.clip(t-g.integers(40,W-3),0,RT-W))
        else: m=int(g.integers(len(R))); s=int(g.integers(RT-W))
        rr[i]=R[m,:,s:s+W]
    x=torch.tensor(np.concatenate(x+[rr]).astype(np.float32)/7281)
    x=x+torch.randn(len(x),1,1)*.12                                                        # louder, quieter
    n=len(x); mid=torch.tensor(np.where(y[:,0]==1,(y[:,1]+y[:,2])/2,W/2),dtype=torch.float32)      # another throat, another pace
    on=lambda: (torch.rand(n)<.6).float(); fk=1+on()*(torch.rand(n)*.26-.13); tk=1+on()*(torch.rand(n)*.36-.18)
    gy=(torch.arange(NM)[None]*fk[:,None]+on()[:,None]*(torch.rand(n,1)*3-1.5))/(NM-1)*2-1; gx=((torch.arange(W)[None]-mid[:,None])*tk[:,None]+mid[:,None])/(W-1)*2-1
    x=F.grid_sample(x[:,None],torch.stack([gx[:,None,:].expand(-1,NM,-1),gy[:,:,None].expand(-1,-1,W)],3),padding_mode='border',align_corners=True)[:,0]
    for _ in range(2):                                                                      # a band or a moment is missing
        c=torch.randint(NM-6,(len(x),1)); w=torch.randint(1,6,(len(x),1)); k=torch.arange(NM)[None]; m=(k>=c)&(k<c+w); x=torch.where(m[:,:,None]&(torch.rand(len(x),1,1)<.5),x.mean((1,2),keepdim=True),x)
    y=torch.tensor(y); lab,lo,hi=y[:,0].float(),y[:,1:2],y[:,2:3]; t=torch.arange(W)[None]
    z=net(x); z=(z+F.pad(z,(1,0))[:,:-1]+F.pad(z,(2,0))[:,:-2])/3; z=z[:,8:]; t=t[:,8:]
    ins=(t>=lo)&(t<=hi); mx=torch.where(ins,z,torch.full_like(z,-1e4)).max(1).values
    p=torch.sigmoid(mx); lp=F.softplus(-mx)*lab
    ln=(F.softplus(z.max(1).values))*(1-lab); early=(F.softplus(torch.where(t<lo-5,z,torch.full_like(z,-1e4)).max(1).values))*lab
    loss=(lp*1.2+ln*1.4+early*.5).mean(); opt.zero_grad(); loss.backward(); torch.nn.utils.clip_grad_norm_(net.parameters(),2); opt.step(); it+=1; run.append((loss.item(),(lp.sum()/lab.sum()).item(),(ln[96:].mean()).item()))
    if it in (600,1500) or it%3000==0 and fr<.93: mine(); print('mined',len(hard),round(float(hard[0][0]),1),round(float(hard[-1][0]),1),flush=True)
    if time.time()-last>25: last=time.time(); print(it,np.round(np.mean(run[-200:],0),4),flush=True); torch.save(net.state_dict(),OUT)
torch.save(net.state_dict(),OUT); print('saved',it)
