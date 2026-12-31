"""bass phrases: a run of sounding sixteenths; a sixteenth 8 dB below the loudest ends it and belongs to the run before. Adds phrase and bar to every bass slice"""
import json,sys
D=sys.argv[1]; S=json.load(open(D+'/song.json')); b=sorted([s for s in S['slices'] if s['stem']=='bass'],key=lambda s:s['from'])
top=sorted(s['db'] for s in b)[len(b)*3//4]; P=[]; prev=False
for s in b:
    loud=s['db']>top-20
    if not P or (loud and not prev): P.append([])
    P[-1].append(s); prev=loud
S['phrases']=[]
for i,p in enumerate(P):
    for s in p: s['phrase']=i
    S['phrases'].append({'id':i,'stem':'bass','from':p[0]['from'],'to':p[-1]['to'],'slices':[s['id'] for s in p]})
print(len(P),'phrases',[ (p['from'],round(p['to']-p['from'],2)) for p in S['phrases']])
json.dump(S,open(D+'/song.json','w'),indent=0)
