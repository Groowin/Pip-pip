# SPDX-License-Identifier: MIT
# export.py model.pt strict normal easy : writes firmware/main/core/kws_model.h and a parity file for tests/test_kws.c
import os, sys, pickle, numpy as np, torch
args = sys.argv[1:]
from net import *

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../firmware/main/core/kws_model.h')
net = Net(); net.load_state_dict(torch.load(args[0])); net.eval()
limits = [float(a) for a in args[1:4]]

# how large the activations get on real speech
a = np.load('kk_kz_dev.npy', mmap_mode='r')[:SR * 120].astype(np.float32)
m, s = pickle.load(open('syn0.pkl', 'rb'))
x = np.concatenate([a, s[:SR * 60].astype(np.float32) * 20000])
acts = []
with torch.no_grad():
    f = feats(torch.tensor(x)[None])
    h = F.relu(net.b0(net.c0(F.pad(f, (4, 0)))))
    for d, dw, pw, bn in zip(net.dil, net.dw, net.pw, net.bn):
        acts.append(h.max().item())
        h = h + F.relu(bn(pw(dw(F.pad(h, (8 * d, 0))))))
IN_Q = 32767 / 4.5          # (ln(e) - 12) / 4 stays between -1.3 and 3.2
ACT_Q = [32767 / (v * 1.6) for v in acts]
print('in', f.min().item(), f.max().item(), 'acts', acts)

def q8(w, axes):
    k = np.abs(w).max(axis=axes, keepdims=True) / 127 + 1e-12
    return np.clip(np.rint(w / k), -127, 127).astype(np.int8), k.squeeze()

def fold(conv, bn):
    g = (bn.weight / torch.sqrt(bn.running_var + bn.eps)).detach().numpy()
    w = conv.weight.detach().numpy() * g[:, None, None]
    b = (conv.bias.detach().numpy() - bn.running_mean.numpy()) * g + bn.bias.detach().numpy()
    return w, b

w0, b0 = fold(net.c0, net.b0)                       # 48, 40, 5
w0 = w0.transpose(0, 2, 1)                          # 48, 5, 40: the oldest frame first
c0w, k0 = q8(w0, (1, 2)); c0s = k0 / IN_Q
dww, dws, pww, pws, pwb = [], [], [], [], []
for b in range(4):
    w = net.dw[b].weight.detach().numpy()[:, 0, :]
    q, k = q8(w, 1)
    # the middle values: as large as they can become with these activations
    top = np.abs(w).sum(1) * acts[b] * 0.8 + 1e-6   # generous; fit() stops the rest
    mid_q = 32767 / top
    dww.append(q); dws.append(k / ACT_Q[b] * mid_q)
    wp, bp = fold(net.pw[b], net.bn[b])
    wp = wp[:, :, 0] / mid_q[None, :]
    q, k = q8(wp, 1)
    pww.append(q); pws.append(k); pwb.append(bp)
ow = net.o.weight.detach().numpy()[0, :, 0]; ob = float(net.o.bias.item())

def arr(t, name, v):
    v = np.asarray(v); dims = ''.join(f'[{d}]' for d in v.shape)
    if v.dtype == np.int8: body = [str(i) for i in v.ravel()]
    else: body = [('%.6g' % i) + ('f' if '.' in '%.6g' % i or 'e' in '%.6g' % i else '.0f') for i in v.ravel()]
    # flat initialisers with braces for every dimension
    def nest(vals, shape):
        if len(shape) == 1: return '{' + ','.join(vals) + '}'
        n = len(vals) // shape[0]
        return '{' + ',\n'.join(nest(vals[i * n:(i + 1) * n], shape[1:]) for i in range(shape[0])) + '}'
    return f'static const {t} {name}{dims} = {nest(body, v.shape)};\n'

s = '''// SPDX-License-Identifier: MIT
// Made by tools/kws/export.py: the trained network of core/kws.c. Do not edit.
#pragma once
#include <stdint.h>

'''
s += f'#define KWS_IN_Q {IN_Q:.4f}f\n#define KWS_OUT_B ({ob:.6f}f)\n'
s += arr('float', 'KWS_LIMIT', np.array(limits, np.float32))
s += 'static const uint8_t KWS_DIL[4] = {1, 1, 2, 2};\n'
s += arr('float', 'KWS_ACT_Q', np.array(ACT_Q, np.float32))
s += arr('int8_t', 'KWS_C0_W', c0w) + arr('float', 'KWS_C0_S', c0s.astype(np.float32)) + arr('float', 'KWS_C0_B', b0.astype(np.float32))
s += arr('int8_t', 'KWS_DW_W', np.array(dww)) + arr('float', 'KWS_DW_S', np.array(dws, np.float32))
s += arr('int8_t', 'KWS_PW_W', np.array(pww)) + arr('float', 'KWS_PW_S', np.array(pws, np.float32)) + arr('float', 'KWS_PW_B', np.array(pwb, np.float32))
s += arr('float', 'KWS_OUT_W', ow.astype(np.float32))
open(OUT, 'w').write(s)
print('written', len(s))

# the same sound through the network here, for the C code to compare with
clip = np.concatenate([np.zeros(16000), a[:SR * 20], s_ if (s_ := (pickle.load(open('syn1.pkl', 'rb'))[1][:SR * 20].astype(np.float32) * 9000)) is not None else 0])
clip = np.clip(clip + np.random.default_rng(1).normal(size=len(clip)) * 12, -32768, 32767).astype(np.int16)
clip = clip[:len(clip) // 320 * 320]
padded = np.concatenate([np.zeros(80), clip]).astype(np.float32)   # the C code holds a window that ends with the hop
with torch.no_grad(): z = net(feats(torch.tensor(padded)[None]))[0].numpy()
clip.tofile('parity.pcm'); z.astype(np.float32).tofile('parity.f32'); print('frames', len(z), len(clip) // 320)
