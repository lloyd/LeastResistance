"""Write the files meant to be kept: one row per project with labels and pointers (repo, commit, file, line), no quoted source text.
Usage: python3 09_publish.py SCAN META LABELS_DIR OUTDIR"""
import csv,json,sys,os,re
SCAN,META,LAB,OUT=sys.argv[1:5]; os.makedirs(OUT,exist_ok=True); meta={}; rows={}
for l in open(META):
    x=json.loads(l)
    if not x.get('missing'): meta[x['full_name'].lower()]=x
for l in open(SCAN):
    x=json.loads(l)
    if not x.get('error'): rows[x['repo'].lower()]=x
def lab(m): return {r['repo'].lower():r for l in open(f'{LAB}/{m}.jsonl') for r in json.loads(l)['rows']}
X,S=lab('xplat'),lab('script')
with open(OUT+'/crossplatform.csv','w',newline='') as f:
    w=csv.writer(f); w.writerow('repo commit stars language license reach form domain approach systems os_problems sure ci_systems code_evidence'.split())
    for k in sorted(X):
        r,x,m=X[k],rows.get(k),meta.get(k)
        if not x or not m: continue
        ev=' '.join(f'{p}={e.split(" @ ")[-1]}' for p,e in list(x.get('problem_ex',{}).items())[:12]); nos=r.get('software') is False
        w.writerow([r['repo'],x['commit'],m['stars'],m['language'],m['license'],'not_software' if nos else r['reach'],'' if nos else r['form'],'' if nos else r['domain'],'' if nos else r['approach'],' '.join(r.get('systems') or []),' '.join(r.get('os_problems') or []),r.get('sure'),' '.join(x.get('ci_os',[])),ev])
with open(OUT+'/scripting.csv','w',newline='') as f:
    w=csv.writer(f); w.writerow('repo commit stars language license role script_language engine main_job other_jobs author domain sure call_sites'.split())
    for k in sorted(S):
        r,x,m=S[k],rows.get(k),meta.get(k)
        if not x or not m: continue
        for e in (r.get('embeds') or [{}]):
            hs=[h for h in x.get('embed',[]) if h[5]=='own' and (not e or h[0]==e.get('lang'))] or x.get('embed',[])
            w.writerow([r['repo'],x['commit'],m['stars'],m['language'],m['license'],r['role'],e.get('lang',''),e.get('engine',''),e.get('main_job',''),' '.join(e.get('other_jobs') or []),r['author'],r['domain'],r['sure'],' '.join(f'{h[2]}#L{h[3]}' for h in hs[:3])])
print({f:sum(1 for _ in open(OUT+'/'+f))-1 for f in ('crossplatform.csv','scripting.csv')})
