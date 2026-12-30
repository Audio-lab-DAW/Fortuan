# training sounds from Fortuan's own instruments: every preset that really plays the note it is given
import sys,json,os,numpy as np,scipy.signal as ss,time
from multiprocessing import Pool
sys.path[:0]=['/tmp/ds','scripts']
import ds; from feat import feats
PRE='97' if sys.argv[1:2]==['test'] else '98'
SKIP={'drums','perc','sfx','kick','zsnare','zclap','zhat','ztom','crk','vxkit','vxsyn','thrt','sampler','bball','psyb','vst3','cortex','carou','canvs','meldo','etrum','grid','orb','starl'}
S=None
def srv():
    global S
    if S is None: S=ds.S('/tmp/ds/srv0')
    return S
def f0(x,sr=22050):   # autocorrelation peak, whole chunk
    x=x-x.mean(); n=len(x); f=np.fft.rfft(x*np.hanning(n),2*n); a=np.fft.irfft(abs(f)**2)[:n]
    w=np.hanning(n); b=np.fft.irfft(abs(np.fft.rfft(w,2*n))**2)[:n]; a=a/(a[0]+1e-12)/(b/b[0]+1e-3)
    lo,hi=int(sr/2500),int(sr/35); q=a[lo:hi]; m=q.max()
    k=next((i for i in range(1,len(q)-1) if q[i]>.9*m and q[i]>=q[i-1] and q[i]>=q[i+1]),None)
    return (0,0) if k is None else (sr/(k+lo),m)
def check(a):
    global S
    t,i,v=a
    try:
        off=[];E=[]
        for m in (48,60,67):
            y=srv().inst(t,v,[dict(at=0,on=m,vel=.8),dict(at=48000,off=m)],len=int(48000*1.8)).mean(1); y=ss.resample_poly(y,147,320)
            if S.ms>450: return None
            pk=abs(y).max()
            if not np.isfinite(pk) or pk<1e-3: return None
            e=np.sqrt(np.convolve(y**2,np.ones(110)/110,'same')); E.append(e)
            f,c=f0(y[3300:3300+5500]); g,c2=f0(y[10000:15500])
            if c<.8 or f<=0 : return None
            d=69+12*np.log2(f/440)-m; 
            if abs(d-round(d))>.3 or round(d)%12: return None
            if c2>.8 and abs(12*np.log2(g/f))>.35: return None
            off.append(round(d))
        if len(set(off))>1 or abs(off[0])>12: return None
        e=E[1]; hold=e[:22050]; mx=hold.max(); att=int(np.argmax(hold>.16*mx))/22050
        if att>.12: return None
        pkt=int(np.argmax(hold)); low=np.flatnonzero(hold[pkt:]<.04*mx); dec=(pkt+low[0])/22050 if len(low) else 9
        r=e[22050:]; low=np.flatnonzero(r<.06*mx); rel=low[0]/22050 if len(low) else 9
        if rel>.75: return None
        return (t,i,v,off[0],round(att,3),round(float(dec),2),round(float(rel),3),round(S.ms/10,1))
    except Exception as ex:
        S=None; return None
def make(a):
    global S
    n,(t,i,v,o,att,dec,rel,_)=a; r=np.random.default_rng(7000+n); T=16; ev=[];N=[]; tt=.1
    lo=int(r.choice([28,33,40,48,55])); hi=min(94,lo+int(r.choice([24,36,48]))); mono=r.random()<.3; busy={}; leg=r.uniform(.3,1.2); step=np.exp(r.uniform(np.log(.11),np.log(.6)))
    while tt<T-.4:
        c=1 if mono else int(r.choice([1,1,2,3,3,4,5])); root=int(r.integers(lo,hi)); iv=r.choice([3,4,5,7,12,7,4,3,5,2],c); st=0.
        for p in sorted({int(p) for p in root+np.r_[0,np.cumsum(iv)[:-1]] if 28<=p+o<=96}):
            on=tt+st; st+=r.choice([0,0,1])*r.uniform(0,.03); d=max(.06,step*leg*r.choice([1,1,2]))
            if busy.get(p,0)>on: continue
            ev+=[(on,dict(on=p,vel=float(10**(r.uniform(-12,0)/20)))),(on+d,dict(off=p))]; busy[p]=on+d+.03; N.append((on+att,max(on+att+.04,min(on+d+rel*.5,on+dec)),p+o,0))
        tt+=step*r.choice([.5,1,1,2])
    ev.sort(key=lambda e:e[0])
    try: x=srv().inst(t,v,[dict(at=int(q*48000),**e) for q,e in ev],len=48000*T)
    except Exception: S=None; return 0
    x=x[:,int(r.integers(2))] if r.random()<.3 else x.mean(1); x=ss.resample_poly(x,147,320)
    if not np.isfinite(x).all() or np.std(x)<1e-5: return 0
    if r.random()<.35:
        k=int(.5*22050); h=r.standard_normal(k)*np.exp(-np.arange(k)/22050/r.uniform(.03,.15)); h[0]=0; w=ss.fftconvolve(x,h)[:len(x)]; x=x+w*(np.std(x)/np.std(w))*r.uniform(.05,.35)
    if r.random()<.25: x=np.tanh(x/np.std(x)*.3*r.uniform(1,8))
    x=x+r.standard_normal(len(x))*np.std(x)*10**(-r.uniform(35,75)/20); x=(x/np.sqrt(np.mean(x**2))*.05).astype('f4')
    np.savez(f'gs/{PRE}_own{n:04d}.npz',x=x if PRE=='97' else x[:10],n=np.array(sorted(N),'f4')); np.save(f'gs/{PRE}_own{n:04d}.f.npy',feats(x).astype('f2')); return 1
if __name__=='__main__':
    os.environ['OMP_NUM_THREADS']='1'; t0=time.time()
    if sys.argv[1]=='check':
        L=[(t,i,v) for t in ds.INT if t not in SKIP for i,v in ds.instpresets(t)]; print(len(L))
        with Pool(4) as p: G=[g for g in p.imap_unordered(check,L,chunksize=4) if g]
        json.dump(G,open('own/ok.json','w')); from collections import Counter; print(len(G),Counter(g[0] for g in G),time.time()-t0)
    else:
        G=json.load(open('own/ok.json')); G.sort(key=lambda g:(g[0],g[1])); a,b=int(sys.argv[2]),int(sys.argv[3]); rr=np.random.default_rng(1)
        held=set(map(tuple,json.load(open('own/held.json')))); TE=sys.argv[1]=='test'; G=[g for g in G if ((g[0],g[1]) in held)==TE]
        by={}; [by.setdefault(g[0],[]).append(g) for g in G]; ks=sorted(by); w=np.sqrt([len(by[k]) for k in ks]); w=w/w.sum(); J=[(4000+n if n<60 and 0 else n,G[n%len(G)]) for n in range(b)] if TE else [(n,by[k][int(rr.integers(len(by[k])))]) for n in range(b) for k in [ks[int(rr.choice(len(ks),p=w))] ]]
        with Pool(4) as p: print(sum(p.imap_unordered(make,J[a:b],chunksize=2)),time.time()-t0)
