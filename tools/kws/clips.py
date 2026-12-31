# SPDX-License-Identifier: MIT
# genpos.py part nparts : names and look-alikes from all voices, 16 kHz float16
import numpy as np, os, sys, time
from math import gcd
from piper import PiperVoice
from piper.config import SynthesisConfig
from scipy.signal import resample_poly
from words import POS, NEG
part,n=int(sys.argv[1]),int(sys.argv[2]); rng=np.random.default_rng(part); T0=time.time(); LIM=float(sys.argv[3])
TTS='tts/'
IPA_P=["ɛdˈit","ɛdˈiːt","ˈɛdit","ˈɛdɪt","edˈit","ˈedit","ɛdˈit!","ˈɛdiːt","ɛˈdit","ædˈit"]
IPA_N=["ɛdˈi","ˈɛdi","ɛdˈin","ˈɛdɪs","ɛtˈi","ɛlˈit","krɛdˈit","jedˈɪ","ˈædɪt","mɛdˈit","ɛdˈa","ɛdˈik","ɛrˈit","ɛbˈit","ɛdˈil","ɪdjˈɵt","vˈidit","ɛdˈet","aˈdit","udˈit","ˈitit","ɛzˈit","ɛɡˈit","dˈit","ˈɛd"]
def loads(d):
    m=[f for f in os.listdir(TTS+d) if f.endswith('.onnx')][0]; import onnxruntime as o; return PiperVoice.load(f'{TTS}{d}/{m}')
V={}
for d in sorted(os.listdir(TTS)):
    if d.startswith('vits-') : V[d.split('-')[3].replace('_r','')]=loads(d)
native=[('iseke',0),('raya',0)]+[('issai',i) for i in range(6)]+[('denis',0),('dmitri',0),('irina',0),('ruslan',0)]
meta=[];aud=[]
def syn(v,s,text):
    pv=V[v]; sr=pv.config.sample_rate
    c=SynthesisConfig(speaker_id=s,length_scale=float(rng.uniform(.65,1.45)),noise_scale=float(rng.uniform(.4,1.0)),noise_w_scale=float(rng.uniform(.4,1.1)))
    x=np.concatenate([a.audio_float_array for a in pv.synthesize(text,c)])
    if sr!=16000: g=gcd(16000,sr); x=resample_poly(x,16000//g,sr//g)
    return (x/(np.abs(x).max()+1e-9)*.9).astype(np.float16)
i=0
while time.time()-T0<LIM:
    i+=1; pos=rng.random()<.55
    try:
        if rng.random()<.5:
            v,s=native[rng.integers(len(native))]; t=(POS if pos else NEG)[rng.integers(len(POS if pos else NEG))]; x=syn(v,s,t); 
        else:
            v='libritts'; s=int(rng.integers(904)); t=(IPA_P if pos else IPA_N)[rng.integers(len(IPA_P if pos else IPA_N))]; x=syn(v,s,f"[[ {t} ]]")
    except Exception as e: print(e); continue
    meta.append((v,s,t,pos,len(x))); aud.append(x)
import pickle; pickle.dump((meta,np.concatenate(aud)),open(f'syn{part}.pkl','wb')); print(len(meta))
