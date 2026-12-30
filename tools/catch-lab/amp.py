# the training guitars again through a made-up amp: drive, tone, room, hum
import numpy as np,glob,scipy.signal as ss,sys
from multiprocessing import Pool
sys.path.insert(0,'scripts'); from feat import feats
def job(a):
    i,p=a; r=np.random.default_rng(i); d=np.load(p); x=d['x'].astype('f8'); x/=np.std(x)
    b,q=ss.butter(1,[r.uniform(80,300),r.uniform(3000,9000)],'band',fs=22050); x=ss.lfilter(b,q,x)
    g=10**(r.uniform(-.3,1.4)); u=ss.resample_poly(x*g,4,1); u=np.tanh(u+r.uniform(0,.4)) if r.random()<.6 else np.clip(u,-1,1); x=ss.resample_poly(u,1,4); x-=x.mean()
    b,q=ss.butter(2,r.uniform(2500,6000),fs=22050); x=ss.lfilter(b,q,x)
    k=int(.4*22050); h=r.standard_normal(k)*np.exp(-np.arange(k)/22050/r.uniform(.03,.12)); h[0]=0; w=ss.fftconvolve(x,h)[:len(x)]; x=x+w*np.std(x)/np.std(w)*r.uniform(0,.3)
    x=x+np.std(x)*10**(-r.uniform(35,65)/20)*r.standard_normal(len(x)); x=(x/np.sqrt(np.mean(x**2))*.05).astype('f4')
    np.savez(p.replace('gs/0','gs/9').replace('.npz','.amp.npz').replace('gs/9','gs/96_'),x=x[:10],n=d['n']); np.save(p.replace('.npz','.amp.f.npy').replace('gs/0','gs/96_'),feats(x).astype('f2'))
if __name__=='__main__':
    with Pool(4) as p: p.map(job,list(enumerate(sorted(p for p in glob.glob('gs/0[012]*.npz')))),chunksize=4)
