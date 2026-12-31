#!/usr/bin/env python3
# Unmix, Sax & Brass: makes the two graphs in native/app/ai/graphs/ (the shared part and one instrument's last layer of
# ZFTurbo's 53-instrument BS-RoFormer). Written from the published architecture; the graphs hold NO weights: they read them
# from trunk.bin and head.bin, which the app makes out of the published checkpoint (ai/unmix.cpp, unpackWind).
# The checkpoint has one file per instrument with the same shared part, so the head graph fits every one of the 53.
#   pip install torch onnx onnxruntime
#   python3 tools/native-app/make_bsr53_graphs.py wind.ckpt   (address: ai/stems.cpp, key "wind")
# It also runs both graphs beside the PyTorch model and prints how equal they are (117 dB on 30 Dec 2026).
import gzip, os, sys, tempfile
import onnx, torch
from onnx import TensorProto, helper
from torch import nn

BANDS = (2,) * 24 + (4,) * 12 + (12,) * 8 + (24,) * 8 + (48,) * 8 + (128, 129)
D, H, DH, NB, T = 256, 8, 64, len(BANDS), 862   # T: frames of a window of 861 * 512 samples
IN = [4 * f for f in BANDS]


class RMS(nn.Module):
    def __init__(s,d): super().__init__(); s.k=d**.5; s.gamma=nn.Parameter(torch.ones(d))
    def forward(s,x): return x/torch.sqrt(torch.clamp((x*x).sum(-1,keepdim=True),min=1e-24))*s.k*s.gamma
class Rot(nn.Module):
    def __init__(s): super().__init__(); s.freqs=nn.Parameter(torch.zeros(32))
class Attn(nn.Module):
    def __init__(s,n):
        super().__init__(); s.n=n; s.norm=RMS(D); s.to_qkv=nn.Linear(D,1536,bias=False); s.to_gates=nn.Linear(D,H)
        s.to_out=nn.Sequential(nn.Linear(512,D,bias=False)); s.rotary_embed=Rot()
        s.register_buffer('pos',torch.arange(n).float()[:,None],persistent=False)
    def rot(s,x,c,sn):
        a=x.reshape(-1,H,s.n,32,2); u,v=a[...,0],a[...,1]
        return torch.stack((u*c-v*sn,v*c+u*sn),-1).reshape(-1,H,s.n,64)
    def forward(s,x):
        x=s.norm(x); th=s.pos*s.rotary_embed.freqs; c,sn=th.cos(),th.sin()
        q,k,v=s.to_qkv(x).reshape(-1,s.n,3,H,DH).permute(2,0,3,1,4).unbind(0)
        q,k=s.rot(q,c,sn),s.rot(k,c,sn)
        o=torch.softmax(q@k.transpose(-1,-2)*DH**-.5,-1)@v
        o=o*torch.sigmoid(s.to_gates(x)).permute(0,2,1).unsqueeze(-1)
        return s.to_out(o.permute(0,2,1,3).reshape(-1,s.n,512))
class FFN(nn.Module):
    def __init__(s): super().__init__(); s.net=nn.Sequential(RMS(D),nn.Linear(D,4*D),nn.GELU(),nn.Identity(),nn.Linear(4*D,D))
    def forward(s,x): return s.net(x)
class Tr(nn.Module):
    def __init__(s,n,cut): super().__init__(); s.cut=cut; s.layers=nn.ModuleList([nn.ModuleList([Attn(n),FFN()])])
    def one(s,x):
        a,f=s.layers[0]; x=a(x)+x; x=f(x)+x; return x
    def forward(s,x): return s.one(x) if s.cut<2 else torch.cat([s.one(p) for p in x.chunk(s.cut,0)],0)
class BS(nn.Module):
    def __init__(s): super().__init__(); s.to_features=nn.ModuleList([nn.Sequential(RMS(i),nn.Linear(i,D)) for i in IN])
    def forward(s,x): return torch.stack([f(p) for p,f in zip(x.split(IN,-1),s.to_features)],-2)
class Trunk(nn.Module):
    def __init__(s,cut=6):
        super().__init__(); s.band_split=BS(); s.final_norm=RMS(D)
        s.layers=nn.ModuleList([nn.ModuleList([Tr(T,cut),Tr(NB,1)]) for _ in range(12)])
    def forward(s,x):                         # x [T, 4100]
        x=s.band_split(x)                     # T B D
        for t,f in s.layers: x=f(t(x.transpose(0,1)).transpose(0,1))
        return s.final_norm(x)
class Est(nn.Module):
    def __init__(s): super().__init__(); s.to_freqs=nn.ModuleList([nn.Sequential(nn.Sequential(nn.Linear(D,512),nn.Tanh(),nn.Linear(512,2*i)),nn.GLU(-1)) for i in IN])
    def forward(s,x): return torch.cat([m(b) for b,m in zip(x.unbind(-2),s.to_freqs)],-1)
class Head(nn.Module):
    def __init__(s): super().__init__(); s.mask_estimators=nn.ModuleList([Est()])
    def forward(s,x): return s.mask_estimators[0](x)


def make(mod, example, name, weights, raw, ins, outs, folder):
    path = os.path.join(folder, name)
    torch.onnx.export(mod, example, path, opset_version=17, do_constant_folding=False, input_names=[ins], output_names=[outs], dynamo=False)
    m = onnx.load(path)
    g = m.graph
    off, at = 0, {}
    for k in raw:  # in the checkpoint's own order
        if k.startswith('mask_estimators') != (weights == 'head.bin'): continue
        n = raw[k].numel() * 2
        at[k] = (off, n, list(raw[k].shape))
        off += n
    casts, inits = [], list(g.initializer)
    del g.initializer[:]
    for t in inits:
        o, n, shape = at[t.name]
        assert list(t.dims) == shape
        e = TensorProto(name=t.name + '.h', data_type=TensorProto.FLOAT16, dims=shape, data_location=TensorProto.EXTERNAL)
        for a, b in (('location', weights), ('offset', str(o)), ('length', str(n))):
            x = e.external_data.add()
            x.key, x.value = a, b
        g.initializer.append(e)
        casts.append(helper.make_node('Cast', [t.name + '.h'], [t.name], to=TensorProto.FLOAT))
    nodes = list(g.node)
    del g.node[:]
    g.node.extend(casts + nodes)
    for n in g.node: n.doc_string = ''
    onnx.save(m, path)
    with open(os.path.join(folder, weights), 'wb') as f:
        for k in at: f.write(raw[k].numpy().tobytes())
    return path


def main():
    raw = torch.load(sys.argv[1], map_location='cpu', weights_only=True)
    full = {k: v.float() for k, v in raw.items()}
    trunk, head = Trunk().eval(), Head().eval()
    trunk.load_state_dict({k: v for k, v in full.items() if not k.startswith('mask')})
    head.load_state_dict({k: v for k, v in full.items() if k.startswith('mask')})
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../native/app/ai/graphs')
    import onnxruntime as ort
    with torch.no_grad(), tempfile.TemporaryDirectory() as d:
        a = make(trunk, torch.randn(T, 4100), 'trunk.onnx', 'trunk.bin', raw, 'spec', 'x', d)
        b = make(head, torch.randn(T, NB, D), 'head.onnx', 'head.bin', raw, 'x', 'mask', d)
        x = torch.randn(T, 4100) * 3
        want = head(trunk(x))
        y = ort.InferenceSession(a).run(None, {'spec': x.numpy()})[0]
        got = torch.tensor(ort.InferenceSession(b).run(None, {'x': y})[0])
        print('graphs against PyTorch: %.0f dB' % (10 * torch.log10((want ** 2).sum() / ((want - got) ** 2).sum())))
        for p, n in ((a, 'bsr53-trunk.onnx.gz'), (b, 'bsr53-head.onnx.gz')):
            with open(os.path.join(out, n), 'wb') as f:  # the app expects the plain header of 10 bytes: no name, no time
                f.write(gzip.compress(open(p, 'rb').read(), 9, mtime=0))


if __name__ == '__main__':
    main()
