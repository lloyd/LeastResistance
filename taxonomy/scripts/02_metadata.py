"""Resolve stars/language/topics for candidates through the repository search API, 40 names a query.
Usage: python3 -I 02_metadata.py NAMES.json OUT.jsonl   (resumable)"""
import json,subprocess,sys,time,os
names=json.load(open(sys.argv[1])); names=sorted(names,key=lambda n:(names[n]==['list'],n))  # packaged and ranked projects first
OUT=sys.argv[2]; done=set()
if os.path.exists(OUT):
    for l in open(OUT): done.add(json.loads(l)['asked'])
todo=[n for n in names if n not in done]
F='{full_name,stars:.stargazers_count,language,archived,fork,topics,size,description,pushed_at,created_at,homepage,license:(.license.spdx_id?),default_branch}'
def q(b):
    for t in range(6):
        p=subprocess.run(['gh','api','-X','GET','search/repositories','-f','q='+' '.join('repo:'+x for x in b),'-f','per_page=100','--jq','.items[]|'+F],capture_output=True,text=True)
        if p.returncode==0: return [json.loads(l) for l in p.stdout.splitlines()]
        if '422' in p.stderr and len(b)>1:   # one bad name spoils the batch
            h=len(b)//2; return q(b[:h])+q(b[h:])
        if '422' in p.stderr: return []
        time.sleep(8*(t+1))
    raise SystemExit(p.stderr)
with open(OUT,'a') as f:
    for i in range(0,len(todo),40):
        t0=time.time(); b=todo[i:i+40]; got={x['full_name'].lower():x for x in q(b)}
        for n in b: f.write(json.dumps({'asked':n,**(got.pop(n,None) or {'missing':True})})+'\n')
        for n,x in got.items(): f.write(json.dumps({'asked':n,**x,'renamed':True})+'\n')
        f.flush(); time.sleep(max(0,2.1-(time.time()-t0)))
