"""grid.py <any audio> <work folder>: makes 44.1 kHz 16-bit src.wav if needed, finds speed and the sample of beat 0, lists bars. Writes cfg.json with the best loop as a proposal"""
import sys,os,json,subprocess,numpy as np,soundfile as sf
from scipy.signal import butter,sosfiltfilt
f,W=sys.argv[1],sys.argv[2]; os.makedirs(W,exist_ok=True); src=W+'/src.wav'
import shutil
ff=shutil.which('ffmpeg')
if not ff: import imageio_ffmpeg; ff=imageio_ffmpeg.get_ffmpeg_exe()
subprocess.run([ff,'-v','error','-y','-i',f,'-vn','-ac','2','-ar','44100','-c:a','pcm_s16le',src],check=True)
x,sr=sf.read(src,dtype='float64',always_2d=True); m=x.mean(1)
def onset(lo,hi,h=64):
    v=sosfiltfilt(butter(4,[lo,hi],'bp',fs=sr,output='sos'),m); e=np.sqrt(np.add.reduceat(v**2,np.arange(0,len(v),h))/h)
    d=np.maximum(0,np.diff(np.log(e+1e-3),prepend=np.log(e[0]+1e-3))); return d-d.mean()
d=onset(35,150)+onset(1500,9000); fr=sr/64; t=np.arange(len(d))/fr
sc=lambda b:sum(abs(np.dot(d,np.exp(-2j*np.pi*b/60*k*t)))*w for k,w in((1,1),(2,1),(4,.7)))
step=min(.25,15/t[-1]); g=np.arange(70,180,step); s=np.array([sc(b) for b in g]); pr=np.exp(-.5*(np.log2(g/125)/.45)**2); b=g[int(np.argmax(s*pr))]
top=[(round(float(g[i]),2),round(float(s[i]/s.max()),2)) for i in np.argsort(-s)[:200] if s[i]>=s[max(0,i-8):i+9].max()][:5]
for st in(step/10,step/100,step/1000):
    q=b+np.arange(-12,13)*st; b=q[int(np.argmax([sc(v) for v in q]))]
if len(sys.argv)>3: b=float(sys.argv[3])
print('speed before rounding %.4f, whole-number fit %.3f of the best'%(b,sc(round(b))/sc(b)))
if len(sys.argv)<=3 and abs(b-round(b))<max(.03,3/t[-1]) and sc(round(b))>.96*sc(b): b=float(round(b))
B=60/b*sr
# beat 0: kick attacks land here most often
k=onset(35,130); i=np.arange(len(k)); H=np.zeros(400); np.add.at(H,((i*64%B)/B*400).astype(int)%400,k); H=np.convolve(np.r_[H[-3:],H,H[:3]],np.ones(5)/5,'same')[3:-3]; off=int(np.argmax(H))/400*B
# drift: does the phase hold through the song?
ph=[]
for a in range(0,int(len(k)*64/B)-15,16):
    j=np.arange(int(a*B/64),int((a+16)*B/64)); h=np.zeros(100); np.add.at(h,(((j*64-off)%B)/B*100).astype(int)%100,k[j]); ph.append(int(np.argmax(h)))
print('speed %.4f'%b,'candidates',top,'beat 0 at sample %.0f'%off); print('phase per 16 beats, % of a beat (steady = same numbers, 0/25/50/75):',ph)
bar=4*B; n=int((len(m)-off)/bar); db=lambda v:20*np.log10(np.sqrt(np.mean(v**2))+1e-9); L=np.array([db(m[int(off+j*bar):int(off+(j+1)*bar)]) for j in range(n)]); print('bar levels',np.round(L).astype(int).tolist())
N=min(8,max(1,n-4)) if n>=5 else n; best=max(range(2,max(3,n-N-1)),key=lambda j:L[j:j+N].min()) if n>N+4 else 0
# the bass can fool the search above: find beat 0 on the drums alone, 20 s of the loudest part
import torch; from demucs.pretrained import get_model; from demucs.apply import apply_model
a=max(0,int(off+best*bar)); z=x[a:a+20*sr].T.astype('f4'); mu,sd=z.mean(),z.std()+1e-9; M=get_model('htdemucs').eval()
with torch.no_grad(): dr=(apply_model(M,torch.tensor((z-mu)/sd)[None],shifts=0,overlap=.1)[0,0].mean(0).numpy()*sd).astype('f8')
def fold(lo,hi):
    v=sosfiltfilt(butter(4,[lo,hi],'bp',fs=sr,output='sos'),dr); e=np.sqrt(np.add.reduceat(v**2,np.arange(0,len(v),32))/32); q=np.maximum(0,np.diff(e,prepend=0)); h=np.zeros(400)
    np.add.at(h,(((a+np.arange(len(q))*32)%B)/B*400).astype(int)%400,q); return np.convolve(np.r_[h[-3:],h,h[:3]],np.ones(5)/5,'same')[3:-3]
h=fold(35,130); print('drum level',round(db(dr),1),'kick clearness %.1f'%(h.max()/np.median(h+1e-9)))
j=int(np.argmax(h)); c=(j+.5)/400*B; w=int(.09*sr); w2=int(.02*sr); seg=np.zeros(w+w2); r=0
for q in range(int(20*sr/B)-2):   # fine: the low band rises late in a kick, so look back 90 ms for the quietest moment and take the first rise after it
    p=int(round(np.ceil((a+w-c)/B+q)*B+c))-a
    if p-w>=0 and p+w2<=len(dr): seg+=dr[p-w:p+w2]**2; r+=1
e=np.sqrt(np.convolve(seg,np.ones(32)/32)[:len(seg)])+1e-6; l=np.log(e+.03*e.max()); D=l[128:]-l[:-128]; D[:64]=0; z=int(np.argmax(D))   # steepest rise in 3 ms, then its foot
off=(c-w+z+int(np.argmax(l[z:z+129]>l[z]+.15*(l[z+128]-l[z])))-8)%B
print('beat 0 on the drums: sample %.0f'%off)
json.dump(dict(src=os.path.abspath(src),bpm=b,offset=off,bar0=int(best),bars=int(N),key='unknown',kind='part'),open(W+'/cfg.json','w'),indent=0); print(open(W+'/cfg.json').read().replace('\n',' '),'CHECK bar 1 and half/double speed by hand')
