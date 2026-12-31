"""song.py <audio file> <Push songs folder> [--start SECONDS] [--bars 4|8] [--bpm N] [--name NAME]: a song file -> a loop for the pads, in one go.
--start: where bar 1 of the loop is (the nearest beat is taken); without it the loudest bars. Private audio: it stays on this computer."""
import argparse,json,os,re,shutil,subprocess,sys,tempfile
P=os.path.dirname(os.path.abspath(__file__)); a=argparse.ArgumentParser(); a.add_argument('file'); a.add_argument('out'); a.add_argument('--start',type=float); a.add_argument('--bars',type=int,default=8); a.add_argument('--bpm',type=float); a.add_argument('--name'); a=a.parse_args()
name=a.name or os.path.splitext(os.path.basename(a.file))[0]; folder=re.sub(r'[^\w -]','',name).strip()[:40] or 'song'
if name.startswith('.'): sys.exit('no name')
W=tempfile.mkdtemp(prefix='push-loop-'); env=dict(os.environ,OPENBLAS_NUM_THREADS='1',PYTHONWARNINGS='ignore')
def run(*c,threads=None):
    r=subprocess.run([sys.executable,'-I',os.path.join(P,c[0]),*c[1:]],env=dict(env,OMP_NUM_THREADS=str(threads)) if threads else env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
    open(W+'/log.txt','a').write(r.stdout)
    if r.returncode: sys.exit('FAILED in %s, log %s/log.txt\n%s'%(c[0],W,r.stdout[-1500:]))
    return r.stdout
try:
    o=run('grid.py',a.file,W,*([str(a.bpm)] if a.bpm else [])); print('\n'.join(l for l in o.splitlines() if l.startswith(('speed','phase','drum'))))
    K=json.load(open(W+'/cfg.json')); B=44100*60/K['bpm']; import soundfile as sf; n=sf.info(W+'/src.wav').frames
    K['bars']=a.bars
    if a.start is not None: K['offset']+=round((a.start*44100-K['offset'])/B)*B; K['bar0']=0
    # two bars of the song before and after are needed
    first=K['offset']+K['bar0']*4*B; most=n-(K['bars']+2)*4*B-2
    if most<8*B: K['bars']=4; most=n-24*B-2
    if most<8*B: sys.exit('the file is too short: 8 bars at least')
    while first<8*B+1: first+=4*B
    while first>most: first-=4*B
    if first<8*B+1: sys.exit('the file is too short for this place')
    K['offset']=first%(4*B); K['bar0']=int(round((first-K['offset'])/(4*B))); json.dump(K,open(W+'/cfg.json','w'))
    print('loop: %d bars from %.2f s at %.3f bpm'%(K['bars'],first/44100,K['bpm']),flush=True)
    run('sep.py',W); run('parts.py',W); run('build.py',W,threads=1); run('synth_notes.py',W+'/loop','write'); run('phrases.py',W+'/loop'); c=run('check.py',W)
    if c.count('exact: True')!=2: sys.exit('the parts do not add up to the song:\n'+c[-1500:])
    S=json.load(open(W+'/loop/song.json')); S['name']=name[:16]; json.dump(S,open(W+'/loop/song.json','w'),indent=0)
    os.makedirs(a.out,exist_ok=True); T=os.path.join(a.out,folder)
    if os.path.exists(T): sys.exit(T+' is there already; nothing changed. Give --name')
    shutil.copytree(W+'/loop',T); print('ready:',T)
    shutil.rmtree(W)
except SystemExit: raise
