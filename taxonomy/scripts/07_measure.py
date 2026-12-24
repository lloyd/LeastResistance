"""Counts that need no model: which systems, which platform problems, which engines. Usage: python3 07_measure.py SCAN META CANDIDATES OUT.json"""
import json,sys,collections,re,os,math
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); from patterns import PROBLEMS
SCAN,META,CAND,OUT=sys.argv[1:5]; NOISE=re.compile(r'auto-initialize'); PYO3=re.compile(r'pyo3|python',re.I)
meta={}
for l in open(META):
    x=json.loads(l)
    if not x.get('missing'): meta[x['full_name'].lower()]=x
cand=json.load(open(CAND)); rows={}
for l in open(SCAN):
    x=json.loads(l)
    if not x.get('error') and x['repo'].lower() in meta: rows[x['repo'].lower()]=x
def wil(k,n):
    if not n: return [0,0,0]
    z=1.96; p=k/n; c=(p+z*z/2/n)/(1+z*z/n); h=z*math.sqrt(p*(1-p)/n+z*z/4/n/n)/(1+z*z/n); return [round(100*p,1),round(100*(c-h),1),round(100*(c+h),1)]
def systems(x):
    """Systems with direct evidence in the repo: code named for them, or a CI/release job plus code or packaging that needs it."""
    f=x.get('os_files',{}); s=set(); ci=set(x.get('ci_os',[])); pr=x.get('problems',{})
    code={o:sum(v.get(o,0) for v in pr.values()) for o in('win','mac','nix')}
    if f.get('win',0)>=1 or code['win']>=2 or 'windows' in ci: s.add('windows')
    if f.get('mac',0)>=1 or code['mac']>=2 or 'macos' in ci: s.add('macos')
    if f.get('nix',0)>=1 or code['nix']>=2 or 'linux' in ci: s.add('linux')
    if f.get('ios',0)>=2: s.add('ios')
    if f.get('android',0)>=2: s.add('android')
    return s
def own(x): return sorted({(h[0],h[1]) for h in x.get('embed',[]) if h[5]=='own' and not(h[1]=='PyO3' and NOISE.search(h[4]) and not PYO3.search(h[4]+h[2]))})
frame={k for k in rows if meta[k]['stars']>=5000}
strict=[k for k in frame if len(systems(rows[k])&{'windows','macos','linux','ios','android'})>=2 and (len([o for o in rows[k].get('os_files',{}) if rows[k]['os_files'][o]>=1])>=2 or sum(1 for v in rows[k].get('problems',{}).values() if len([o for o in v if o!='any'])>=2)>=1)]
R={'scanned':len(rows),'frame_5k':len(frame),'cross_platform_by_code':len(strict)}
R['systems_in_cross_platform']={s:wil(sum(s in systems(rows[k]) for k in strict),len(strict)) for s in('windows','macos','linux','ios','android')}
R['main_language_cross_platform']={a:[b]+wil(b,len(strict)) for a,b in collections.Counter(meta[k]['language'] for k in strict).most_common(18)}
two={p:sum(1 for k in strict if len([o for o in rows[k].get('problems',{}).get(p,{}) if o!='any'])>=2) for p in PROBLEMS}; anyp={p:sum(1 for k in strict if p in rows[k].get('problems',{})) for p in PROBLEMS}
R['problems']={p:{'handled_per_system':wil(two[p],len(strict)),'touched':wil(anyp[p],len(strict))} for p in sorted(PROBLEMS,key=lambda p:-two[p])}
emb={k:own(rows[k]) for k in rows if own(rows[k])}
R['embed_hits_all']=len(emb); R['embed_hits_frame']=sum(k in frame for k in emb)
R['embed_languages']={a:[b]+wil(b,len(emb)) for a,b in collections.Counter(l for v in emb.values() for l in {e[0] for e in v}).most_common()}
R['embed_engines']=collections.Counter(' / '.join(e) for v in emb.values() for e in v).most_common(45)
R['overlap']=sum(k in emb for k in strict)
json.dump(R,open(OUT,'w'),indent=1); json.dump(sorted(strict),open(OUT.replace('.json','_strict.json'),'w'))
for k,v in R.items(): print(k,json.dumps(v)[:1600])
