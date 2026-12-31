# SPDX-License-Identifier: MIT
# testdata.py model.pt limit : a few clips for tests/test_kws.c, into tests/data
import sys,pickle,numpy as np,torch,os; from collections import Counter
M,TH=sys.argv[1],float(sys.argv[2])
from net import *
sd=torch.load(M); net=Net(sd['c0.weight'].shape[0]); net.load_state_dict(sd); net.eval()
sm=lambda z:np.convolve(z,np.ones(3)/3,'full')[:len(z)]; r=np.random.default_rng(2)
O=os.path.join(os.path.dirname(os.path.abspath(__file__)),'../../tests/data'); os.makedirs(O,exist_ok=True)
for f in os.listdir(O): os.remove(f'{O}/{f}')
want=[('raya',0,'Эдит'),('raya',0,'Эдит, сағат неше'),('issai',5,'Эдит!'),('issai',5,'Сәлем, Эдит'),('irina',0,'Эдит?'),('libritts',None,'ˈɛdit'),
      ('raya',0,'сәлем'),('raya',0,'сағат неше'),('raya',0,'айтшы'),('issai',5,'керек еді'),('issai',5,'музыка қос'),('irina',0,'идите'),('issai',5,'әдетте'),('raya',0,'кредит')]
done=Counter()
for p in (0,1,2):
    m,a=pickle.load(open(f'syn{p}.pkl','rb')); o=0
    for t in m:
        x=a[o:o+t[4]]; o+=t[4]
        k=next((i for i,w in enumerate(want) if w[0]==t[0] and w[2]==t[2] and (w[1]==t[1] or w[1] is None and t[1]>=800)),None)
        if k is None or done[k]: continue
        x=x.astype(np.float32)*20000; nz=np.nonzero(np.abs(x)>600)[0]; x=x[max(nz[0]-800,0):nz[-1]+800]
        if len(x)>32000: continue
        def sc(g,n): 
            y=np.concatenate([np.zeros(16000),x*g,np.zeros(9600)]); y=y+r.uniform(-n,n,len(y))
            with torch.no_grad(): return sm(net(feats(torch.tensor(y.astype(np.float32))[None]))[0].numpy())[30:].max()
        s=(sc(1,12),sc(.12,40)); ok=min(s)>TH+.5 if t[3] else max(s)<TH-.5
        print(want[k],t[1],np.round(s,1),ok)
        if ok: done[k]=1; x.astype(np.int16).tofile(f"{O}/{'name' if t[3] else 'other'}_{k:02d}_{t[0]}.pcm")
