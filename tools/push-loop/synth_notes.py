"""note per synth slice: harmonic sum over a tempered grid, reported only when clear; patches song.json and variations.json"""
import numpy as np,soundfile as sf,json,sys
from collections import Counter
D=sys.argv[1]; S=json.load(open(D+'/song.json')); V=json.load(open(D+'/variations.json')); lp=S['loop']; sr=lp['sr']; B=sr*60/S['bpm']
y=sf.read(D+'/synth.wav',dtype='float64')[0].mean(1); at=lambda b:lp['preSamples']+round(b*B)-lp['leadSamples']
notes=np.arange(45,97); nm='C C# D D# E F F# G G# A A# B'.split(); N=2**16; fr=np.fft.rfftfreq(N,1/sr)
def sal(m):
    F=np.abs(np.fft.rfft(m*np.hanning(len(m)),N))**.5; out=[]
    for k in notes:
        f=440*2**((k-69)/12); s=0
        for h in range(1,7):
            i=np.searchsorted(fr,[f*h*2**(-.3/12),f*h*2**(.3/12)]); s+=.8**(h-1)*F[i[0]:i[1]+1].max()
        out.append(s)
    out=np.array(out); return out
def note(m):
    s=sal(m); s2=s.copy()
    for i in range(len(s)):            # an octave or twelfth above a strong note is mostly its overtone
        for d in(12,19,24): 
            if i>=d: s2[i]-=.35*s[i-d]
    j=int(np.argmax(s2)); r=s2.copy(); r[max(0,j-1):j+2]=0
    for d in(-24,-12,12,24):
        if 0<=j+d<len(r): r[j+d]=0
    return int(notes[j]),float(s2[j]/(r.max()+1e-9))
# test on made-up tones first
rng=np.random.default_rng(1); ok=pc=g=0
for _ in range(200):
    k=int(rng.integers(50,88)); t=np.arange(9000)/sr; f=440*2**((k-69)/12); x=sum(np.sin(2*np.pi*f*h*t+rng.random()*6)*h**-rng.uniform(.5,1.5) for h in range(1,9) if f*h<18000)+rng.normal(0,.3,9000); r,c=note(x); G=c>1.1; g+=G; ok+=G and r==k; pc+=G and r%12==k%12
print('made-up tones: clear',g,'of 200, note right',ok,', right apart from octave',pc)
C=Counter(); amb=0
for s in S['slices']:
    if s['stem']!='synth' or s['db']<-38: continue
    a,b=at(s['from']),at(s['to']); h=(b-a)//2; k,c=note(y[a:b]); k1,_=note(y[a:a+h]); k2,_=note(y[a+h:b])
    sure=c>1.1 and (k1%12==k%12 or k2%12==k%12); s['note']=k if sure else None; s['noteSure']=round(c,2); amb+=not sure
    if sure: C[nm[k%12]]+=1
by={s['id']:s for s in S['slices']}
for v in V:
    if v['kind']=='lead': n=by[v['of']]['note']; v['note']=None if n is None or v['why']=='resample' else n+(12 if v['why']=='octave' else 7)
print('clear',sum(C.values()),'unclear',amb,C.most_common())
print([ (s['note'] or 0) for s in S['slices'] if s['stem']=='synth'])
if len(sys.argv)>2: json.dump(S,open(D+'/song.json','w'),indent=0); json.dump(V,open(D+'/variations.json','w'),indent=0)
