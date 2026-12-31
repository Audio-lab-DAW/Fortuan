"""kick/tops split by repeated-kick template, residual shared by masks, everything on the 16-bit grid, exact-sum proof"""
import json as _j,sys as _s
K=_j.load(open(_s.argv[1]+'/cfg.json')); WD=_s.argv[1]; NB=K['bars']*4

import numpy as np,soundfile as sf,json,hashlib
from scipy.signal import stft,istft,butter,sosfiltfilt
d=np.load(WD+'/ctx.npz'); y=d['y'].astype('f8'); x=d['x'].T.astype('i8'); p=int(d['pad']); sr=44100; B=sr*60/K['bpm']; N=x.shape[1]
pos=lambda b:K['offset']+K['bar0']*4*B-(int(d['a'])-p)+b*B   # loop beat -> context sample (float)
dr=y[0]; H=int(.5*B)
beats=[b for b in range(-8,NB+8) if pos(b)>=133 and pos(b)+B<N]
seg=lambda b,L=H:dr[:,round(pos(b))-132:round(pos(b))-132+L]
# drop beats without the usual kick
ref=np.median([seg(b) for b in beats if b%2==0],0); corr={b:np.sum(seg(b)*ref)/np.linalg.norm(seg(b))/np.linalg.norm(ref) for b in beats}
print('kick corr',{b:round(float(c),2) for b,c in corr.items()})
A=[]
for b in beats:
    if b%2==0 and corr[b]>.95: A.append(seg(b))
T=np.median(A if len(A) else [seg(beats[0])*0],0); fo=np.ones(H); fo[-1500:]=np.hanning(3000)[1500:]; T=T*fo
# above 1.2 kHz the median keeps hats of the usual pattern: keep only the first 25 ms of highs in the kick
lo=sosfiltfilt(butter(4,1200,fs=sr,output='sos'),T,axis=1); w=np.zeros(H); w[:1100]=1; w[1100:1900]=np.hanning(1600)[800:]; T=lo+(T-lo)*w
KICK=len(A)>=4
if not KICK: print('NO steady kick: drums stay whole in tops')
kick=np.zeros_like(dr)
for b in beats:
    s=round(pos(b))-132; g=np.sum(seg(b)*T)/np.sum(T*T); 
    if KICK and corr[b]>.6: kick[:,s:s+H]+=T*min(g,1.1)
    if 0<=b<NB and abs(g-1)>.05: print('kick gain',b,round(g,2))
P=np.stack([kick,dr-kick,y[1],y[2]+y[3]]); names=['kick','tops','bass','synth']
R=x-P.sum(0)
f,t,Z=stft(P,sr,nperseg=2048,noverlap=1536); _,_,RZ=stft(R,sr,nperseg=2048,noverlap=1536)
M=np.abs(Z)**2+1e-6; M/=M.sum(0,keepdims=True)
_,sh=istft(M*RZ[None],sr,nperseg=2048,noverlap=1536); P=P+sh[:,:,:N]
Q=np.round(P).astype('i8'); rest=x-Q.sum(0)
L0=round(pos(0)); n=round(NB*B)
db=lambda v:round(float(20*np.log10(np.sqrt(np.mean((v/32768.)**2))+1e-9)),1)
cut=lambda v:v[:,L0:L0+n]
for k,q in zip(names+['rest'],list(Q)+[rest]): print(k,db(cut(q)),'peak',int(np.abs(cut(q)).max()))
np.savez(WD+'/parts.npz',Q=Q,rest=rest,x=x,L0=L0,n=n,T=T)
# where the kick starts
e=np.abs(T.mean(0)); print('kick start sample after grid',int(np.argmax(e>.05*e.max()))-132)
