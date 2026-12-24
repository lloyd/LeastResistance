"""Turn labels into taxonomies with proportions, intervals, agreement with the checked sample, and a task mix.
Usage: python3 08_taxonomy.py LABELS_DIR META.jsonl SAMPLES_DIR OUT.json [TASKS_SCRIPT TASKS_SYSTEM FRAME.txt FRAME_SCANNED]"""
import json,sys,os,random,collections
LAB,META,SAM,OUT=sys.argv[1:5]; NS=int(sys.argv[5]) if len(sys.argv)>5 else 120; NX=int(sys.argv[6]) if len(sys.argv)>6 else 60
meta={}
for l in open(META):
    x=json.loads(l)
    if not x.get('missing'): meta[x['full_name'].lower()]=x
def load(m):
    d={}; models=collections.Counter()
    for l in open(f'{LAB}/{m}.jsonl'):
        b=json.loads(l); models[b['model']]+=len(b['rows'])
        for r in b['rows']: d[r['repo'].lower()]=r
    return d,models
def boot(units,f,n=2000,seed=7):
    """95% interval by resampling projects."""
    rnd=random.Random(seed); N=len(units); base=f(units); draws=[f([units[rnd.randrange(N)] for _ in range(N)]) for _ in range(n)]
    return {k:[round(100*base[k],1)]+[round(100*sorted(d.get(k,0) for d in draws)[i],1) for i in(int(.025*n),int(.975*n))] for k in sorted(base,key=lambda k:-base[k])}
def share(units):
    """Each project counts once; with several entries its weight is split."""
    c=collections.Counter()
    for u in units:
        for k,w in u: c[k]+=w
    t=sum(c.values()); return {k:v/t for k,v in c.items()}
def mix(p,n,floor=2.0):
    """Largest remainder over categories at or above floor percent; the rest is pooled and reported, not dropped silently."""
    keep={k:v[0] for k,v in p.items() if v[0]>=floor and k not in('other','unclear','none')}; t=sum(keep.values()); raw={k:n*v/t for k,v in keep.items()}; a={k:int(v) for k,v in raw.items()}
    for k in sorted(raw,key=lambda k:a[k]-raw[k])[:n-sum(a.values())]: a[k]+=1
    return dict(sorted(a.items(),key=lambda kv:-kv[1])),sorted(k for k in p if k not in keep)
R={}
S,ms=load('script'); X,mx=load('xplat'); R['models']={'script':ms,'xplat':mx}
R['roles']=dict(collections.Counter(r['role'] for r in S.values()).most_common())
hosts={k:r for k,r in S.items() if r['role']=='host' and r.get('embeds')}; R['hosts']=len(hosts)
def by(field): return [[(e[field],1/len(r['embeds'])) for e in r['embeds']] for r in hosts.values()]
R['script_jobs']=boot(by('main_job'),share); R['script_langs']=boot([[(l,1)for l in {e['lang'] for e in r['embeds']}] for r in hosts.values()],lambda u:{k:v/len(u) for k,v in collections.Counter(k for x in u for k,_ in x).items()})
R['script_domains']=boot([[(r['domain'],1)] for r in hosts.values()],share); R['script_authors']=boot([[(r['author'],1)] for r in hosts.values()],share)
lj=collections.defaultdict(collections.Counter)
for r in hosts.values():
    for e in r['embeds']: lj[e['lang']][e['main_job']]+=1
R['lang_job']={k:dict(v.most_common()) for k,v in sorted(lj.items(),key=lambda kv:-sum(kv[1].values()))}
R['job_any']=dict(collections.Counter(j for r in hosts.values() for j in {j for e in r['embeds'] for j in [e['main_job']]+(e.get('other_jobs') or [])}).most_common())
sw={k:r for k,r in X.items() if r.get('software') is not False}; R['reach']=boot([[(r['reach'] if r.get('software') is not False else 'not_software',1)] for r in X.values()],share)
sm={k:r for k,r in sw.items() if r['reach']=='ships_multi'}; R['ships_multi']=len(sm)
for f in('form','domain','approach'): R['x_'+f]=boot([[(r[f],1)] for r in sm.values()],share)
R['x_problems']=boot([[(p,1) for p in set(r.get('os_problems') or [])] for r in sm.values()],lambda u:{k:v/len(u) for k,v in collections.Counter(k for x in u for k,_ in x).items()})
R['x_problem_share']=boot([[(p,1/len(set(r['os_problems']))) for p in set(r['os_problems'])] for r in sm.values() if r.get('os_problems')],share)
R['x_lang']=boot([[(meta[k]['language'] or 'none',1)] for k in sm if k in meta],share); R['x_systems']=boot([[(s,1) for s in set(r.get('systems') or [])] for r in sm.values()],lambda u:{k:v/len(u) for k,v in collections.Counter(k for x in u for k,_ in x).items()})
R['overlap']=len(set(sm)&set(hosts))
def pr(tp,fp,fn): return {'precision':round(tp/max(1,tp+fp),3),'recall':round(tp/max(1,tp+fn),3),'tp':tp,'fp':fp,'fn':fn}
def agree(gs,gx):
    """Compare with hand labels made before the model's labels were seen. 'accepted' allows a listed second answer."""
    g=json.load(open(f'{SAM}/{gs}'))['labels']; o={}; n=ok=acc=tp=fp=fn=jt=jo=0; miss=[]
    for k,v in g.items():
        r=S.get(k)
        if not r: continue
        n+=1; ok+=r['role']==v['role'][0]; a=r['role'] in v['role']; acc+=a
        gh=v['role'][0]=='host'; h=r['role']=='host'; tp+=gh and h; fp+=h and 'host' not in v['role']; fn+=gh and not a
        if not a: miss.append([k,r['role'],v['role']])
        if h and v['jobs']:
            for e in r['embeds']:
                if e['lang'] in v['jobs']: jt+=1; good=e['main_job'] in v['jobs'][e['lang']]; jo+=good; (good or miss.append([k,e['lang']+':'+e['main_job'],v['jobs'][e['lang']]]))
    o['script']={'n':n,'role_exact':ok,'role_accepted':acc,'host':pr(tp,fp,fn),'job_checked':jt,'job_ok':jo,'misses':miss}
    g=json.load(open(f'{SAM}/{gx}'))['labels']; n=ok=acc=tp=fp=fn=0; miss=[]
    for k,v in g.items():
        r=X.get(k)
        if not r: continue
        v=['portable_code' if a=='portable_library' else a for a in v]
        c='not_software' if r.get('software') is False else r['reach']; n+=1; ok+=c==v[0]; acc+=c in v; gm=v[0]=='ships_multi'; tp+=gm and c=='ships_multi'; fp+=c=='ships_multi' and 'ships_multi' not in v; fn+=gm and c not in v
        if c not in v: miss.append([k,c,v])
    o['xplat']={'n':n,'exact':ok,'accepted':acc,'ships_multi':pr(tp,fp,fn),'misses':miss}; return o
R['agreement_fresh']=agree('gold2_script.json','gold2_xplat.json') if os.path.exists(f'{SAM}/gold2_script.json') else None
R['agreement_pilot']=agree('gold_script.json','gold_xplat.json')
if len(sys.argv)>8:
    # The first FRAME_SCANNED names of the hash-ordered frame are a random sample of popular projects, all of them scanned.
    fr=[l.strip().lower() for l in open(sys.argv[7])]; n=int(sys.argv[8]); F=fr[:n]; big=set(fr)
    R['hosts_per_frame']={'n':n,**boot([[('host',1)] if k in hosts else [('no',1)] for k in F],share,500)}
    for name,sel in (('5000_stars_up',[r for k,r in hosts.items() if k in big]),('1000_to_5000_stars',[r for k,r in hosts.items() if k not in big])):
        R['jobs_'+name]={'hosts':len(sel),**(boot([[(e['main_job'],1/len(r['embeds'])) for e in r['embeds']] for r in sel],share) if sel else {})}
R['script_mix'],R['script_mix_left_out']=mix(R['script_jobs'],NS); R['system_mix'],R['system_mix_left_out']=mix(R['x_problem_share'],NX)
R['bad_evidence_ids']=sum(len(r.get('bad_ev') or []) for r in [*S.values(),*X.values()]); R['off_scheme']=[(r['repo'],r['off_scheme']) for r in [*S.values(),*X.values()] if r.get('off_scheme')][:40]
json.dump(R,open(OUT,'w'),indent=1)
for k,v in R.items(): print(k,json.dumps(v)[:1500])
