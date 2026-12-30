"""slices, variations (made ahead, edges equal the original) and hold loops for one loop. Output: push-live format"""
import json as _j,sys as _s
K=_j.load(open(_s.argv[1]+'/cfg.json')); WD=_s.argv[1]; NB=K['bars']*4

import numpy as np,soundfile as sf,json,os,sys,hashlib
from scipy.signal import butter,sosfiltfilt,lfilter
from python_stretch import Signalsmith
Z=np.load(WD+'/parts.npz'); Q=Z['Q'].astype('f8'); L0=int(Z['L0']); n=int(Z['n']); sr=44100; B=sr*60/K['bpm']; LEAD=132; XF=132
O=WD+'/loop'; os.makedirs(O+'/var',exist_ok=True)
names=['kick','tops','bass','synth']; at=lambda b:L0+round(b*B)-LEAD
db=lambda v:float(20*np.log10(np.sqrt(np.mean((v/32768)**2))+1e-9))
def kw(v): # K weighting, 44.1k, good enough for matching
    v=lfilter([1.5308412300,-2.6509799951,1.1690790799],[1,-1.6636551132,0.7125954280],v,axis=1)
    return lfilter([1,-2,1],[1,-1.9891696736,0.9891990357],v,axis=1)
def per(v): # period by autocorrelation, 35..220 Hz
    m=v.mean(0); m=m-m.mean(); F=np.fft.rfft(m,2**15); a=np.fft.irfft(abs(F)**2)[:len(m)]; a=a/(np.arange(len(m),0,-1)); r=a[200:1260]
    k=200+int(np.argmax(r)); 
    y0,y1,y2=a[k-1:k+2]; return k+.5*(y0-y2)/(y0-2*y1+y2+1e-12), a[k]/a[0]
def shift_mono(src,off,L,r,P): # period table read at another pitch; time and envelope stay
    t=np.arange(L); k=np.floor(t/P); u=t/P-k; ph=(t*r/P)%1.
    def rd(kk):
        p=off+(kk+ph)*P; i=np.floor(p).astype(int); f=p-i; i=np.clip(i,1,src.shape[1]-3)
        a,b,c,d=src[:,i-1],src[:,i],src[:,i+1],src[:,i+2]
        return b+.5*f*(c-a+f*(2*a-5*b+4*c-d+f*(3*(b-c)+d-a)))
    # table wraps: blend the last 15 % of a period into the one before it so the wrap has no step
    def wr(kk):
        w=np.clip((ph-.85)/.15,0,1); x=rd(kk); y=rd(kk-1); return x*(1-w)+y*w
    return wr(k)*(1-u)+wr(k+1)*u
def pitched(src,s,L,st):
    c=src[:,s-8192:s+L+8192].astype('f4')/32768; p=Signalsmith.Stretch(); p.preset(2,sr); p.setTransposeSemitones(float(st)); o=np.asarray(p.process(c)); 
    # undo any constant delay against the input's envelope
    e=lambda v:np.convolve(np.abs(v).sum(0),np.ones(64)/64,'same')[::16]
    a,b=e(c),e(o); m=min(len(a),len(b)); cc=np.correlate(b[:m]-b[:m].mean(),a[:m]-a[:m].mean(),'full'); lag=(int(np.argmax(cc[m-1-100:m+100]))-100)*16
    q=8192+lag; return o[:,q:q+L].astype('f8')*32768
fade=np.sin(np.linspace(0,np.pi/2,XF))**2
def finish(v,o):
    """same loudness as the slice, first and last sample region melt into the original"""
    ko,kv=np.sqrt(np.mean(kw(o)**2)),np.sqrt(np.mean(kw(v)**2)); g=ko/(kv+1e-9); v=v*g
    pk,po=np.abs(v).max(),max(np.abs(o).max(),1); lim=min(1,1.6*po/(pk+1e-9)); v=v*lim
    w=np.ones(o.shape[1]); w[:XF]=fade; w[-XF:]=fade[::-1]
    return np.round(v*w+o*(1-w)), 20*np.log10(lim)
def spec(v): # 8 time frames x 40 log bands, so reversing and moving hits count too
    m=v.mean(0); L=len(m)//8; F=np.abs(np.fft.rfft(m[:8*L].reshape(8,L)*np.hanning(L),4096,axis=1)); e=np.unique(np.geomspace(3,1800,41).astype(int))
    return np.log(np.add.reduceat(F,e,axis=1)+3000).ravel()
def hold(v): # best sustain loop: [start,end] in samples from the slice's first sample
    L=v.shape[1]; m=v.mean(0); best=(-2,0,0)
    if L<3000: return None
    W=256
    for e in range(int(L*.62),L-XF-W,37):
        a=m[e-W:e+W]; na=np.linalg.norm(a)
        lo,hi=max(int(L*.12),200),min(int(L*.45),e-W-int(L*.2))
        if hi<=lo: continue
        s=np.arange(lo,hi,3); I=(e-s)[:,None]+np.arange(-W,W)[None]; X=m[I]; c=X@a/(np.linalg.norm(X,axis=1)*na+1e4); j=int(np.argmax(c-.15*np.abs(20*np.log10((np.linalg.norm(X,axis=1)+300)/(na+300)))/3))
        if c[j]>best[0]: best=(float(c[j]),e-int(s[j]),e)
    return [best[1],best[2],round(best[0],3)]
vaud=[];slices=[];sid=0;audio={}
def add(stem,fr,to,kind,note=None):
    global sid; i=names.index(stem); a,b=at(fr),at(to); o=Q[i][:,a:b]; lv=db(o)
    slices.append(dict(id=sid,stem=stem,**{'from':fr,'to':to},note=note,kind=kind,gain=round(min(1,10**((lv+6)/20)),3),db=round(lv,1),hold=None)); audio[sid]=(i,a,o); sid+=1
for b in range(NB):
    add('kick',float(b),b+1.,'kick')
    for h in (0,.5): add('tops',b+h,b+h+.5,'hat' if h else ('snare' if b%2 else 'perc'))
    for q in range(4):
        i=2;a=at(b+q/4);o=Q[2][:,a:at(b+q/4+.25)]; P,c=per(o); nt=round(69+12*np.log2(sr/P/440)) if db(o)>-30 and c>.6 else None
        add('bass',b+q/4,b+q/4+.25,'bass',nt)
    for h in (0,.5): add('synth',b+h,b+h+.5,'lead')
slices.sort(key=lambda s:(s['from'],names.index(s['stem'])))
V=[];vid=1000;import time;T0=time.time();rep=[]
def var(s,v,why,amount=None,fits=('A',),semis=None):
    global vid; i,a,o=audio[s['id']]; v,lim=finish(v,o); d=float(np.sqrt(np.mean((spec(v)-spec(o))**2)))
    f=f'var/v{vid}.wav'; sf.write(f'{O}/{f}',(v.T/32768).astype('f4'),sr,subtype='FLOAT')
    V.append(dict(id=vid,of=s['id'],file=f,kind=s['kind'],note=None if s['note'] is None or semis is None else s['note']+semis,amount=d,why=why,fits=list(fits),hold=None)); vaud.append(v); 
    rep.append((s['kind'],why,db(v)-db(o),lim,d)); vid+=1
seg=lambda i,b,L:Q[i][:,at(b):at(b)+L]
for s in slices:
    if s['db']<-38: continue
    i,a,o=audio[s['id']]; L=o.shape[1]; b=s['from']; h=L//2
    if s['stem']=='kick':
        half=round(B/2); q=round(B/4)
        x=o.copy(); w=np.ones(L-half); w[:XF]=fade; x[:,half:]=x[:,half:]*(1-w)+o[:,:L-half]*.8*w; var(s,x,'fill')
        x=o.copy()
        for k,g in((half,.6),(half+q,.85)):
            w=np.zeros(L); w[k:]=1; w[k:k+XF]=fade; y=np.zeros_like(o); y[:,k:]=o[:,:L-k]*g; x=x*(1-w)+y*w
        var(s,x,'fill')
        lp=sosfiltfilt(butter(2,220,fs=sr,output='sos'),o,axis=1); var(s,lp,'resample')
    elif s['stem']=='tops':
        cand=[(np.sqrt(np.mean((spec(audio[t['id']][2][:,:L-2])-spec(o))**2)),t) for t in slices if t['kind']==s['kind'] and t['id']!=s['id'] and abs(t['db']-s['db'])<6]
        cand.sort(key=lambda c:-c[0])
        for _,t in cand[:1]: var(s,Q[1][:,audio[t['id']][1]:audio[t['id']][1]+L],'resample')
        x=o.copy(); w=np.zeros(L); w[h:]=1; w[h:h+XF]=fade; y=np.zeros_like(o); y[:,h:]=o[:,:L-h]; var(s,x*(1-w)+y*w,'fill')
        x=o.copy(); var(s,x[:,::-1],'reverse')
    elif s['stem']=='bass' and s['note']:
        P,c=per(o)
        for st,why in((12,'octave'),(7,'chord tone'),(-5,'chord tone')): var(s,shift_mono(Q[2],a,L,2**(st/12),P),why,semis=st)
    elif s['stem']=='synth':
        for st,why in((12,'octave'),(7,'chord tone')): var(s,pitched(Q[3],a,L,st),why)
        k=(b+2)%NB; var(s,seg(3,k,L),'resample')
from multiprocessing import Pool
with Pool(4) as po:
    H=po.map(hold,[audio[t['id']][2] for t in slices]+vaud,chunksize=16)
for r,h in zip(slices+V,H): r['hold']=None if r['kind']=='kick' else h
mx={}
for v in V: mx.setdefault(v['kind'],[]).append(v['amount'])
for v in V: v['amount']=round(min(1,v['amount']/np.percentile(mx[v['kind']],98)),2)
# stems and rest, 16-bit steps in 32-bit float files (a stem may pass full scale), with 4 beats of the song before and after
PRE=round(4*B)
cut=slice(L0-PRE,L0+n+PRE); w24=lambda f,v:sf.write(f,(np.asarray(v)[:,cut].T/32768).astype('f4'),sr,subtype='FLOAT')
for k,q in zip(names,Q): w24(f'{O}/{k}.wav',q)
w24(f'{O}/rest.wav',Z['rest'])
a0=round(K['offset']+K['bar0']*4*B)
song=dict(bpm=K['bpm'],beats=[round(k*60/K['bpm'],6) for k in range(NB+1)],key=K['key'],loop=dict(bar0=K['bar0'],bars=K['bars'],file0=a0,preSamples=PRE,leadSamples=LEAD,samples=n,sr=sr),
 sections=[dict(id='A',**{'from':0,'to':NB},kind=K['kind'])],stems=[dict(id=k,file=k+'.wav') for k in names+['rest']],slices=slices)
json.dump(song,open(O+'/song.json','w'),indent=0); json.dump(V,open(O+'/variations.json','w'),indent=0)
print(len(slices),'slices',len(V),'variations')
for k in sorted({(r[0],r[1]) for r in rep}):
    r=np.array([x[2:] for x in rep if x[:2]==k]); print(k,len(r),'rms diff dB %.1f..%.1f'%(r[:,0].min(),r[:,0].max()),'peak cap dB %.1f'%r[:,1].min(),'dist %.2f'%r[:,2].mean())
print('bass notes',{x:sum(s['note']==x for s in slices) for x in {s['note'] for s in slices if s['kind']=='bass'}})
for k in names[1:]: c=[s['hold'][2] for s in slices if s['stem']==k and s['db']>-38 and s['hold']]; c and print('hold',k,'median %.3f p10 %.3f'%(np.median(c),np.percentile(c,10)))
