"""stems on the 16-bit grid + rest = original, sample for sample. arg: work folder with cfg.json {src,bpm,offset (sample of beat 0),bar0,bars,key,kind}; src must be 44.1 kHz 16-bit"""
import json as _j,sys as _s
K=_j.load(open(_s.argv[1]+'/cfg.json')); WD=_s.argv[1]; NB=K['bars']*4

import sys,os,json,hashlib,numpy as np,soundfile as sf,torch,time
from demucs.pretrained import get_model
from demucs.apply import apply_model
f,b0,nb,bpm,out=K['src'],K['bar0'],K['bars'],K['bpm'],WD
torch.set_num_threads(4); sr=44100; bar=sr*240/bpm
a,b=round(K['offset']+b0*bar),round(K['offset']+(b0+nb)*bar); pad=round(2*bar)
x,_=sf.read(f,dtype='int16',start=a-pad,stop=b+pad,always_2d=True)
w=torch.tensor(x.T.astype('f4')/32768); mu=w.mean(); sd=w.std(); t=time.time()
m=get_model('htdemucs_ft'); m.eval()
with torch.no_grad(): y=apply_model(m,((w-mu)/sd)[None],shifts=0,overlap=.25,device='cpu')[0]*sd+mu/4
print('sep s',time.time()-t)
np.savez_compressed(out+'/ctx.npz',y=np.round(y.numpy()*32768).astype('i4'),x=x,a=a,pad=pad)
