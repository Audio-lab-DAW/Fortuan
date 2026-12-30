import numpy as np, scipy.fft as sf, glob, os
from multiprocessing import Pool
SR=22050; HOP=110
def win(N,L=128):
    L=min(L,N//2); a=np.arange(N-L)/(N-L); b=np.arange(L)/L
    w=np.r_[.5-.5*np.cos(np.pi*a),.5+.5*np.cos(np.pi*b)]; return (w/w.sum()*2).astype('f4')
def bank(N,f):
    fr=np.arange(N//2+1)*SR/N; M=np.zeros((len(fr),len(f)),'f4'); r=f[1]/f[0]
    for i,c in enumerate(f):
        w=max(c*(r-1),SR/N); M[:,i]=np.clip(1-abs(fr-c)/w,0,None)
    return M
F1=75*2**(np.arange(138)/24); F2=150*2**(np.arange(70)/12); F3=400*2**(np.arange(18)/4)
F3=F3[F3<10000]
SET=[(4096,win(4096),bank(4096,F1)),(1024,win(1024),bank(1024,F2)),(256,win(256),bank(256,F3))]
def feats(x):
    T=len(x)//HOP; out=[]
    X=np.r_[np.zeros(4096,'f4'),x.astype('f4')]
    for N,w,M in SET:
        v=np.lib.stride_tricks.sliding_window_view(X,N)[4096-N+HOP::HOP][:T]
        o=[np.sqrt((abs(sf.rfft(v[i:i+2000]*w,axis=1))**2)@M) for i in range(0,T,2000)]
        out.append(np.concatenate(o))
    return np.concatenate(out,1)   # frame t sees samples up to (t+1)*HOP
def job(p):
    d=np.load(p); x=d['x']; x=x/ (np.sqrt(np.mean(x**2))+1e-9)*.05
    np.save(p.replace('.npz','.f.npy'),feats(x).astype('f2'))
if __name__=='__main__':
    os.environ['OMP_NUM_THREADS']='1'
    with Pool(4) as p: p.map(job,sorted(glob.glob('gs/*.npz')),chunksize=4)
