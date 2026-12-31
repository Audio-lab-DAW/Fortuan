# random many-instrument training sounds, own synthesis, no licence attached
import numpy as np, sys
from multiprocessing import Pool
sys.path.insert(0,'scripts'); from feat import feats
SR=22050
def tone(r,f0,dur,ins,vel):
    rel=ins['rel']; n=int((dur+rel*3)*SR); n=min(n,int(8*SR)); t=np.arange(n)/SR
    K=min(ins['K'],int(9500/f0)); y=np.zeros(n,'f4')
    vib=ins['vd']*np.clip((t-.15)/.3,0,1)*np.sin(2*np.pi*ins['vr']*t+r.random()*6)+ins['sc']*np.exp(-t/.03)
    ph=2*np.pi*np.cumsum(f0*2**(vib/12))/SR
    k=np.arange(1,K+1); a=k**-ins['sl']*ins['pk'][:K]*(1+np.zeros(K)); a=a*np.exp(-((np.log2(k*f0/ins['fm'])/ins['fw'])**2)*ins['fa'])+a*.15
    a*=vel**(k**.5*.4); dec=ins['dec']/(1+ins['dk']*k)
    for i,kk in enumerate(k):
        s=kk*np.sqrt(1+ins['B']*kk*kk)
        if s*f0>10500 or a[i]<1e-4: continue
        y+=(a[i]*np.sin(s*ph+ins['p0'][i])*(ins['sus']+(1-ins['sus'])*np.exp(-t/dec[i]))).astype('f4')
    y*=np.clip(t/ins['att'],0,1)**1.0; e=np.ones(n); q=t>dur; e[q]=np.exp(-(t[q]-dur)/rel); y*=e
    m=int(ins['nl']*SR); 
    if ins['na']>0: y[:m]+=(r.standard_normal(m)*np.exp(-np.arange(m)/m*5)*ins['na']*abs(y).max()).astype('f4')[:n]
    if ins['br']>0: y+=(r.standard_normal(n)*ins['br']*abs(y).max()*e*np.clip(t/ins['att'],0,1)).astype('f4')
    return y/(np.sqrt((y**2).max())+1e-9)*vel
def ins(r):
    pl=r.random()<.5; K=int(r.integers(1,40))
    pk=np.exp(r.normal(0,.7,64)); 
    if r.random()<.2: pk[1::2]*=.08
    return dict(K=max(K,2),sl=r.uniform(.4,2.2),pk=pk,fm=np.exp(r.uniform(np.log(300),np.log(4000))),fw=r.uniform(.7,3),fa=r.choice([0,1]),dec=np.exp(r.uniform(np.log(.15),np.log(4))),dk=r.uniform(0,.3),B=r.choice([0,0,1e-4,4e-4])*r.random(),sus=0 if pl else r.uniform(.3,1),att=r.uniform(.001,.006) if pl else np.exp(r.uniform(np.log(.003),np.log(.06))),rel=np.exp(r.uniform(np.log(.02),np.log(.3))),vd=0 if pl else r.choice([0,0,1])*r.uniform(.1,.6),vr=r.uniform(4,7),sc=r.choice([0,0,1])*r.uniform(-1,.3),nl=r.uniform(.003,.03),na=r.choice([0,1])*r.uniform(0,.8),br=r.choice([0,0,1])*r.uniform(0,.04),p0=r.random(64)*6.28)
def job(i):
    r=np.random.default_rng(1000+i); T=24; x=np.zeros(T*SR+SR*10,'f4'); I=ins(r); N=[]; t=.1; lo=int(r.choice([28,36,40,48,55])); hi=min(96,lo+int(r.choice([24,36,48]))); mono=r.random()<.35
    busy={}; leg=r.uniform(.3,1.1); step=np.exp(r.uniform(np.log(.11),np.log(.6)))
    while t<T-.3:
        c=1 if mono else int(r.choice([1,1,2,3,4,5]))
        root=int(r.integers(lo,hi)); iv=r.choice([3,4,5,7,12,7,4,2],c); P=sorted({p for p in root+np.r_[0,np.cumsum(iv)[:-1]] if p<=96})
        st=0
        for p in P:
            o=t+st; st+=r.choice([0,0,1])*r.uniform(0,.03); d=max(.05,step*leg*r.choice([1,1,2]))
            if busy.get(p,0)>o: continue
            v=10**(r.uniform(-14,0)/20); y=tone(r,440*2**((p-69+r.normal(0,.06))/12),d,I,v); a=int(o*SR); y=y[:len(x)-a]; x[a:a+len(y)]+=y
            busy[p]=o+d+.02; N.append((o,o+d+(I['rel']*.5),p,0))
        t+=step*r.choice([.5,1,1,2])
    x=x[:T*SR]
    if r.random()<.4: # small room
        h=r.standard_normal(int(.5*SR))*np.exp(-np.arange(int(.5*SR))/SR/r.uniform(.03,.15)); h[0]=0; from scipy.signal import fftconvolve; w=fftconvolve(x,h)[:len(x)]; x=x+w*(np.std(x)/np.std(w))*r.uniform(.05,.35)
    if r.random()<.3: g=r.uniform(1,6); x=np.tanh(x/np.std(x)*.3*g)
    x=x+r.standard_normal(len(x))*np.std(x)*10**(-r.uniform(30,70)/20)
    x=(x/(np.sqrt(np.mean(x**2))+1e-9)*.05).astype('f4')
    np.savez(f'gs/99_syn{i:04d}.npz',x=x if i<4 else x[:10],n=np.array(sorted(N),'f4')); np.save(f'gs/99_syn{i:04d}.f.npy',feats(x).astype('f2'))
if __name__=='__main__':
    a,b=int(sys.argv[1]),int(sys.argv[2])
    with Pool(int(sys.argv[3])) as p: p.map(job,range(a,b),chunksize=2)
