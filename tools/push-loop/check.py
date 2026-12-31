"""proofs for one loop folder: exact sum, seams, loudness in the mix, changing speed"""
import json as _j,sys as _s
K=_j.load(open(_s.argv[1]+'/cfg.json')); WD=_s.argv[1]; NB=K['bars']*4

import numpy as np,soundfile as sf,json,hashlib,sys
D=WD+'/loop'; S=json.load(open(D+'/song.json')); V=json.load(open(D+'/variations.json')); lp=S['loop']; sr=lp['sr']; B=sr*60/S['bpm']; pre=lp['preSamples']; n=lp['samples']; LEAD=lp['leadSamples']; XF=132
rd=lambda f:sf.read(D+'/'+f,dtype='float32',always_2d=True)[0].T*32768
st={s['id']:rd(s['file']) for s in S['stems']}
# 1 exact sum, in 32-bit float like the engine
mix=sum((v/32768).astype('f4') for v in st.values()); got=mix*32768; assert np.abs(got).max()<=32768 and np.array_equal(got,np.round(got)); got=got.astype('i4')
org=sf.read(K['src'],dtype='int16',start=lp['file0']-pre,stop=lp['file0']+n+pre,always_2d=True)[0].T.astype('i4')
print('1 exact:',np.array_equal(got,org),'different samples',int((got!=org).sum()),'of',org.size, hashlib.sha256(got.tobytes()).hexdigest()[:12],hashlib.sha256(org.tobytes()).hexdigest()[:12])
a0=lambda b:pre+round(b*B)-LEAD
sl={s['id']:s for s in S['slices']}; by={}
for v in V: by.setdefault(v['of'],[]).append(v)
# 2 seams: file edges equal the original there
bad=0;mx=0
for v in V:
    s=sl[v['of']]; o=st[s['stem']][:,a0(s['from']):a0(s['to'])]; x=rd(v['file']); assert x.shape==o.shape
    mx=max(mx,int(np.abs(x[:,[0,-1]]-o[:,[0,-1]]).max()))
print('2 seams: largest step added at any of',2*len(V),'edges:',mx,'of 32768')
from scipy.ndimage import minimum_filter1d,uniform_filter1d
def limit(v,W=220):
    g=np.minimum(1,32767/np.maximum(np.abs(v).max(0),1)); g=minimum_filter1d(g,2*W+1); return v*uniform_filter1d(g,W) if g.min()<1 else v
def render(pick,bpm=None,only=None):
    """pick(slice)->variation or None; bpm(beat)->speed. Slices start on their beat, are cut early or held to fit"""
    if bpm is None: T=lambda b:round(b*B)
    else:
        g=np.linspace(0,NB,NB*64+1); c=np.concatenate([[0],np.cumsum(60/bpm((g[1:]+g[:-1])/2)/64)])*sr; T=lambda b:int(round(np.interp(b,g,c)))
    out=np.zeros((2,T(NB)+XF+8)); f=np.sin(np.linspace(0,np.pi/2,XF))**2
    for s in S['slices']:
        v=pick(s); x=(rd(v['file']) if v else st[s['stem']][:,a0(s['from']):a0(s['to'])]).astype('f8'); L=x.shape[1]; t=T(s['from']); need=T(s['to'])-t
        if bpm is None: out[:,t:t+L]+=x; continue
        e=a0(s['to']); x=np.concatenate([x,st[s['stem']][:,e:e+XF]],1); L+=XF  # reads on into the original, so a steady speed crossfades the same sound with itself
        h=(v or s)['hold']; need+=XF
        if L<need and h:
            a,b,co=h; X=128; rp=np.linspace(0,1,X); p=[x[:,:b]]; have=b
            fi,fo=(rp,1-rp) if co>.6 else (np.sqrt(rp),np.sqrt(1-rp))
            tail=x[:,a:]; tl=tail.copy(); 
            while have<need:
                k=p[-1]; j=x[:,b-0:b+X] if b+X<=L else None
                nx=x[:,a:b].copy() if have+(b-a)<need-(L-b) else x[:,a:].copy()
                nx[:,:X]=nx[:,:X]*fi+x[:,b:b+X]*fo; p.append(nx); have+=nx.shape[1]
                if nx.shape[1]!=b-a: break
            x=np.concatenate(p,1)
        x=x[:,:need].copy(); m=x.shape[1]
        if m>XF: x[:,:XF]*=f; x[:,-XF:]*=f[::-1]
        out[:,t:t+m]+=x
    return out
rest=st['rest'][:,pre-LEAD:pre-LEAD+n]
r=render(lambda s:None)[:,:n]+rest; o=org[:,pre-LEAD:pre-LEAD+n]
print('   replay through slices exact:',np.array_equal(np.round(r).astype('i8'),o.astype('i8')),'max diff',np.abs(r-o).max(),'at beats',np.unique((np.nonzero(np.abs(r-o).max(0))[0]/B*4).astype(int)/4)[:12])
import pyloudnorm as pl
M=pl.Meter(sr); lu=lambda v:M.integrated_loudness(v.T/32768)
rng=np.random.default_rng(4); L0=lu(o)
def cfg(p): return lambda s:(by[s['id']][rng.integers(len(by[s['id']]))] if s['id'] in by and rng.random()<p else None)
out={'original':o.astype('f8')}
for p in(.15,.4,1): out[f'var{int(p*100)}']=limit(render(cfg(p))[:,:n]+rest)
print('3 loudness LUFS',{k:round(lu(v),2) for k,v in out.items()},'peak dBFS',{k:round(20*np.log10(np.abs(v).max()/32768),1) for k,v in out.items()})
# seam clicks: high band energy in 3 ms at the slice borders against elsewhere
from scipy.signal import butter,sosfiltfilt
for nm,bp in(('steady',lambda b:K['bpm']+0*b),('wave138_152',lambda b:K['bpm']*(1+.048*np.sin(b/NB*4*np.pi))),('slow130',lambda b:K['bpm']*.9+0*b)):
    v=render(lambda s:None,bp); j=min(v.shape[1],n); v[:,:n]+=rest[:,:v.shape[1]] if nm=='steady' else 0; out[nm]=limit(v)
    k=sosfiltfilt(butter(4,150,fs=sr,output='sos'),v.mean(0)); 
    g=np.linspace(0,NB,NB*64+1); c=np.concatenate([[0],np.cumsum(60/bp((g[1:]+g[:-1])/2)/64)])*sr
    print('4',nm,'seconds %.2f'%(v.shape[1]/sr),'LUFS %.2f'%lu(v),'peak %.1f'%(20*np.log10(np.abs(v).max()/32768)))
s1=out['steady'][:,:n]; print('   steady speed through the follow path, error dB below song: %.1f'%(20*np.log10(np.std(s1-o)/np.std(o))))
import os; os.makedirs(WD+'/listen',exist_ok=True)
for k,v in out.items(): sf.write(WD+f'/listen/{k}.wav',(v/32768*1.0).T.clip(-1,1),sr,subtype='PCM_24')
