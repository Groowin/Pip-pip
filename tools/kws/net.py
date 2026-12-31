# SPDX-License-Identifier: MIT
"""The sound picture and the network of the «Эдит» detector; firmware/main/core/kws.c computes the same."""
import numpy as np
import torch
import torch.nn as nn
import torch.nn.functional as F

SR=16000; HOP=320; WIN=400; NFFT=512; NM=40; L=int(2.0*SR)//HOP*HOP+WIN-HOP
def melfb():
    m=lambda f:1127*np.log(1+f/700); im=lambda x:700*(np.exp(x/1127)-1)
    e=im(np.linspace(m(80),m(7600),NM+2)); f=np.arange(NFFT//2+1)*SR/NFFT; fb=np.zeros((NM,len(f)),np.float32)
    for i in range(NM): fb[i]=np.clip(np.minimum((f-e[i])/(e[i+1]-e[i]),(e[i+2]-f)/(e[i+2]-e[i+1])),0,None)
    return fb
FB=torch.tensor(melfb()); HANN=torch.tensor(0.5-0.5*np.cos(2*np.pi*np.arange(WIN)/WIN),dtype=torch.float32)
def feats(x):  # x: B,T in int16 units -> B,NM,frames ; ln(mel power + 1e3)
    fr=x.unfold(1,WIN,HOP)*HANN; p=torch.fft.rfft(fr,NFFT).abs()**2/NFFT
    return (torch.log(p@FB.T+1e3)-12.0).transpose(1,2)*0.25
class Net(nn.Module):
    def __init__(s,C=64):
        super().__init__(); s.c0=nn.Conv1d(NM,C,5); s.b0=nn.BatchNorm1d(C); s.dil=(1,1,2,2)
        s.dw=nn.ModuleList([nn.Conv1d(C,C,9,groups=C,dilation=d,bias=False) for d in s.dil]); s.pw=nn.ModuleList([nn.Conv1d(C,C,1) for _ in s.dil]); s.bn=nn.ModuleList([nn.BatchNorm1d(C) for _ in s.dil]); s.o=nn.Conv1d(C,1,1)
    def forward(s,x):
        x=F.relu(s.b0(s.c0(F.pad(x,(4,0)))))
        for d,a,b,n in zip(s.dil,s.dw,s.pw,s.bn): x=x+F.dropout1d(F.relu(n(b(a(F.pad(x,(8*d,0)))))),.05,s.training)
        return s.o(x)[:,0]
