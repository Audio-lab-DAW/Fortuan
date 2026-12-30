import torch,numpy as np,glob,time,sys
torch.set_num_threads(int(sys.argv[3])); torch.manual_seed(0); rng=np.random.default_rng(0)
DL=[2,3,4,6]; LO=28; NN=69; W=np.array([.05,.35,1,.35,.05],'f4')
class Net(torch.nn.Module):
    def __init__(s,nf,h=288,m=352):
        super().__init__(); s.a=torch.nn.Sequential(torch.nn.Linear(nf,m),torch.nn.ReLU(),torch.nn.Dropout(.1),torch.nn.Linear(m,h),torch.nn.ReLU())
        s.g=torch.nn.GRU(h,h,batch_first=True); s.o=torch.nn.Linear(2*h,NN*(len(DL)+1))
    def forward(s,x,st=None):
        a=s.a(x); g,st=s.g(a,st); return s.o(torch.cat([a,g],-1)).view(*x.shape[:2],len(DL)+1,NN)
def labels(n,a,L):
    y=np.zeros((L,len(DL),NN),'f4'); s=np.zeros((L,NN),'f4'); fr=22050/110
    for o,e,m,_ in n[(n[:,0]*fr<a+L)&(n[:,1]*fr>a-20)]:
        k=int(round(m))-LO
        if not 0<=k<NN: continue
        i=int(o*fr)-a
        for j,d in enumerate(DL):
            for z in range(-1,2):
                t=i+d+z
                if 0<=t<L: y[t,j,k]=1
        s[max(0,i+3):max(0,int(e*fr)+3-a),k]=1
    return y,s
if __name__=='__main__':
    tr=sorted(p for p in glob.glob('gs/*.f.npy') if p[3:5] in('00','01','02','03','95','96','98','99'))
    X=[];N=[];w=[];G={'0':3.,'6':1.8,'5':2.4,'8':.9,'9':.45}
    import os   # all looks in one file on disk (log, half size): the memory holds only what is in use
    sz=[np.load(p,mmap_mode='r').shape for p in tr]; tot=sum(z[0] for z in sz); at=0; F='/tmp/catch-looks.bin'
    if not (os.path.exists(F) and os.path.getsize(F)==tot*sz[0][1]*2):
        with open(F,'wb') as f:
            for p in tr: f.write(np.log(1e-4+np.load(p).astype('f4')).astype('f2').tobytes())
    big=np.memmap(F,'f2','r',shape=(tot,sz[0][1]))
    for p,z in zip(tr,sz):
        X.append(big[at:at+z[0]]); at+=z[0]; N.append(np.load(p.replace('.f.npy','.npz'))['n']); w.append(len(X[-1])*G['0' if p[3]=='0' else p[4]])
    allx=np.concatenate([x[::37] for x in X]).astype('f4'); mu,sd=allx.mean(0),allx.std(0)+.1
    old=torch.load(sys.argv[4],weights_only=False) if len(sys.argv)>4 else None   # goes on from a saved net
    if old: mu,sd=old['mu'],old['std']
    net=Net(X[0].shape[1]); old and net.load_state_dict(old['sd']); steps=int(sys.argv[1]); opt=torch.optim.AdamW(net.parameters(),2e-3,weight_decay=3e-3)
    B,L=40,220; w=np.array(w); w/=w.sum(); lf=torch.nn.BCEWithLogitsLoss(pos_weight=torch.tensor(3.)); la=torch.nn.BCEWithLogitsLoss(); isd=torch.tensor(1/sd)
    sch=torch.optim.lr_scheduler.OneCycleLR(opt,2.6e-3 if old else 3e-3,total_steps=steps,pct_start=.06 if old else .3,div_factor=2.6 if old else 25); t0=time.time(); ema={k:v.clone() for k,v in net.state_dict().items()}; r=0
    print('frames',sum(map(len,X)),'params',sum(p.numel() for p in net.parameters()),flush=True)
    for st in range(steps):
        c=rng.choice(len(X),B,p=w); x=[];y=[];a=[]
        for i in c:
            s=int(rng.integers(0,len(X[i])-L)); x.append(X[i][s:s+L]); u,v=labels(N[i],s,L); y.append(u); a.append(v)
        x=torch.tensor((np.stack(x).astype('f4')-mu)/sd); y=torch.tensor(np.stack(y)); a=torch.tensor(np.stack(a))
        x=x+(torch.randn(B,1,1)*.7+torch.nn.functional.interpolate(torch.randn(B,1,8)*.5,x.shape[2],mode='linear'))*isd+torch.randn_like(x)*.1
        o=net(x)[:,40:]; loss=lf(o[:,:,:-1],y[:,40:])+.5*la(o[:,:,-1],a[:,40:])
        opt.zero_grad(); loss.backward(); torch.nn.utils.clip_grad_norm_(net.parameters(),1.); opt.step(); sch.step(); r=.98*r+.02*loss.item()
        if st>steps*.6:
            with torch.no_grad():
                for k,v in net.state_dict().items(): ema[k].mul_(.998).add_(v,alpha=.002)
        elif st%50==0: ema={k:v.clone() for k,v in net.state_dict().items()}
        if st%200==0: print(st,round(r,4),round(time.time()-t0),flush=True)
        if st%1000==999: torch.save(dict(sd=ema,mu=mu,std=sd),sys.argv[2])
    torch.save(dict(sd=ema,mu=mu,std=sd),sys.argv[2]); print('done',time.time()-t0)
