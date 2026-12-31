# SPDX-License-Identifier: MIT
# clips_more.py part seconds : the name and look-alikes from many more voices, spelled in sounds; adds syn1P.pkl
import numpy as np, os, sys, time, json, pickle, logging, onnxruntime as ort
from math import gcd
from piper import PiperVoice
from piper.config import SynthesisConfig
from scipy.signal import resample_poly
logging.disable(logging.WARNING)
part=int(sys.argv[1]); LIM=float(sys.argv[2]); rng=np.random.default_rng(1000+part); T0=time.time(); TTS='tts/'
from words import POS, NEG
P=["ɛdˈit","ɛdˈit","ˈɛdit","ˈɛdɪt","edˈit","ˈedit","ɛdˈit!","ɛdˈit?","ɛdˈɪt","ɛdit","edit","ɛˈdit"]
N=["ɛdˈi","ˈɛdi","ɛdˈin","ˈɛdɪs","ɛtˈi","ɛlˈit","krɛdˈit","jedˈɪ","mɛdˈit","ɛdˈa","ɛdˈik","ɛrˈit","ɛbˈit","ɛdˈil","vˈidit","ɛdˈet","adˈit","udˈit","ˈitit","ɛzˈit","ɛɡˈit","dˈit","ˈɛd","ˈaudit","ɛdiˈa","ɛtˈit","ɛdˈitor","bˈɛdit","ɛdˈam","ɛsˈit","ɛmˈit","ɛdˈot","ɛdˈut","ɛdˈis","ɛnˈit","jˈedi","kˈeldi","ajtˈi","ˈɛtot","idˈi","ɛtˈa"]
W=["sˈaat nˈeʃe","mˈaɡan ajt","eskˈe sˈal","awˈa rajˈi","mˈuzika kos","kalajsˈin","kˈak dʲelˈa","bˈes minut","marʃrˈut","tˈaɡi bir","ʒarajdi","bɔlˈadi"]
BEFORE=["ˈej","salˈem","ɔkˈej","alˈo"]
V={}
def voice(d):
    if d not in V:
        m=[f for f in os.listdir(TTS+d) if f.endswith('.onnx')][0]; v=PiperVoice.load(f'{TTS}{d}/{m}'); o=ort.SessionOptions(); o.intra_op_num_threads=1; o.inter_op_num_threads=1
        v.session=ort.InferenceSession(f'{TTS}{d}/{m}',o,providers=['CPUExecutionProvider']); V[d]=v
    return V[d]
D={d.split('-')[3].replace('_r','')+('_f' if 0 else ''):d for d in sorted(os.listdir(TTS)) if d.startswith('vits-')}
native=[('iseke',0),('raya',0)]+[('issai',i) for i in range(6)]+[('denis',0),('dmitri',0),('irina',0),('ruslan',0)]
many=[k for k in ('vctk','l2arctic','arctic') if k in D]; single=[k for k in D if k not in many+['libritts','iseke','raya','issai','denis','dmitri','irina','ruslan']]
meta=[];aud=[]; bad=0
while time.time()-T0<LIM:
    pos=rng.random()<.6; r=rng.random()
    if r<.22: v,s=native[rng.integers(len(native))]; t=(POS if pos else NEG)[rng.integers(len(POS if pos else NEG))]; txt=t
    else:
        if r<.55: v='libritts'
        elif r<.78: v=many[rng.choice(len(many),p=np.array([.6,.25,.15])[:len(many)]/sum([.6,.25,.15][:len(many)]))]
        elif r<.92: v=single[rng.integers(len(single))]
        else: v=native[rng.integers(len(native))][0]
        n=voice(D[v]).config.num_speakers or 1; s=int(rng.integers(n))
        w=(P if pos else N)[rng.integers(len(P if pos else N))]; k=rng.random(); t='#'+w
        if k<.2: w=w+', '+W[rng.integers(len(W))]; t='+'+w
        elif k<.3: w=BEFORE[rng.integers(len(BEFORE))]+', '+w; t='#'+w
        ids=voice(D[v]).config.phoneme_id_map
        if any(c not in ids for c in w): bad+=1; continue
        txt=f'[[ {w} ]]'
    try:
        pv=voice(D[v]); sr=pv.config.sample_rate
        c=SynthesisConfig(speaker_id=s,length_scale=float(rng.uniform(.7,1.45)),noise_scale=float(rng.uniform(.4,.95)),noise_w_scale=float(rng.uniform(.4,1.0)))
        x=np.concatenate([a.audio_float_array for a in pv.synthesize(txt,c)])
    except Exception as e: bad+=1; continue
    if sr!=16000: g=gcd(16000,sr); x=resample_poly(x,16000//g,sr//g)
    if len(x)<3200 or not np.isfinite(x).all(): bad+=1; continue
    meta.append((v,s,t,pos,len(x))); aud.append((x/(np.abs(x).max()+1e-9)*.9).astype(np.float16))
pickle.dump((meta,np.concatenate(aud)),open(f'syn1{part}.pkl','wb')); print(len(meta),'skipped',bad)
