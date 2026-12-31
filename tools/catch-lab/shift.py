# the training guitars again in other keys: played faster or slower, so that pitch and time move together
import numpy as np,glob,scipy.signal as ss,sys
from multiprocessing import Pool
sys.path.insert(0,'scripts'); from feat import feats
R=[(8,9),(9,8),(5,6),(6,5),(17,18),(18,17)]   # up/down: x gets up/down as long
def job(a):
    i,p=a; d=np.load(p); x=d['x'].astype('f8')
    for j in (0,1):
        u,v=R[(2*i+j*3+i//3)%6]; y=ss.resample_poly(x,u,v); n=d['n'].copy(); n[:,:2]*=u/v; n[:,2]+=12*np.log2(v/u)
        # tuned to the nearest key again is not needed: labels() rounds, so keep only shifts within a quarter tone of a key
        y=(y/np.sqrt(np.mean(y**2))*.05).astype('f4'); q=p.replace('gs/','gs/95_').replace('.npz',f'.s{j}.npz'); np.savez(q,x=y[:10],n=n); np.save(q.replace('.npz','.f.npy'),feats(y).astype('f2'))
if __name__=='__main__':
    with Pool(4) as p: p.map(job,list(enumerate(sorted(p for p in glob.glob('gs/0[0123]*.npz')))),chunksize=4)
