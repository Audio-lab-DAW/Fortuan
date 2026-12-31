#!/usr/bin/env python3
"""net.pt (train.py) -> catch.net, what native/instruments/catch_ear.h reads: python3 export.py net.pt catch.net"""
import struct, sys
import numpy as np, torch
ck = torch.load(sys.argv[1], weights_only=False); s = {k: v.numpy() for k, v in ck['sd'].items()}
heads = s['o.weight'].shape[0] // 69; H = s['g.weight_hh_l0'].shape[1]; M, nf = s['a.0.weight'].shape
out = b'CTC1' + struct.pack('<4i', nf, M, H, heads) + ck['mu'].astype('<f4').tobytes() + ck['std'].astype('<f4').tobytes()
for k in ('a.0.weight', 'a.3.weight', 'g.weight_ih_l0', 'g.weight_hh_l0', 'o.weight'):
    w = s[k]; q = np.abs(w).max(1) / 127 + 1e-12; out += q.astype('<f4').tobytes() + np.round(w / q[:, None]).astype('i1').tobytes()
for k in ('a.0.bias', 'a.3.bias', 'g.bias_ih_l0', 'g.bias_hh_l0', 'o.bias'):
    out += s[k].astype('<f4').tobytes()
out += b'\0' * (-len(out) % 4); open(sys.argv[2], 'wb').write(out); print(len(out), 'bytes', nf, M, H, heads)
