#!/usr/bin/env python3
"""Label evidence batches with a cheap model. Standard library only. Resumable: finished batches are skipped.

  python3 06_classify.py --backend claude --model haiku            --evidence ../evidence --prompts ../prompts --out ../labels/haiku
  python3 06_classify.py --backend gemini --model <gemini model id> --evidence ../evidence --prompts ../prompts --out ../labels/gemini
  python3 06_classify.py --backend anthropic --model claude-haiku-5-5 ...

Backends: claude = the Claude Code command line, already signed in. anthropic = ANTHROPIC_API_KEY. gemini = GEMINI_API_KEY.
Every row records the model that answered, as the service reports it. A reply that fails the checks is retried once, then kept in failed.jsonl."""
import argparse,concurrent.futures as cf,glob,gzip,hashlib,json,os,re,subprocess,tempfile,threading,time,urllib.error,urllib.request
ap=argparse.ArgumentParser()
for a,d in (('--backend','claude'),('--model','haiku'),('--evidence','evidence'),('--prompts','prompts'),('--out','labels'),('--version','v1')): ap.add_argument(a,default=d)
ap.add_argument('--tag',default='*',help='only batches with this tag'); ap.add_argument('--mode',choices=['xplat','script','both'],default='both'); ap.add_argument('--workers',type=int,default=4); ap.add_argument('--limit',type=int,default=0,help='batches per mode, 0 = all'); ap.add_argument('--max-usd',type=float,default=0,help='stop once reported or estimated cost passes this'); ap.add_argument('--price-in',type=float,default=0); ap.add_argument('--price-out',type=float,default=0)
A=ap.parse_args(); os.makedirs(A.out,exist_ok=True); lock=threading.Lock(); tot={'in':0,'out':0,'usd':0.0,'ok':0,'bad':0}
PF={'xplat':'crossplatform','script':'scripting'}
P={m:open(f'{A.prompts}/{PF[m]}_{A.version}.md').read() for m in PF}
def allowed(txt,name):
    m=re.search(name+r'[^\n]*\n((?:- \w+:[^\n]*\n?)+)',txt)
    if m: return set(re.findall(r'^- (\w+):',m[1],re.M))
    m=re.search('^'+name+r'[^:\n]*: ([a-z0-9_, ]+)',txt,re.M); return set(m[1].replace(' ','').split(','))
OK={'xplat':{k:allowed(P['xplat'],n) for k,n in (('reach','REACH'),('form','FORM'),('domain','DOMAIN'),('approach','APPROACH'),('os_problems','PROBLEM'))},'script':{k:allowed(P['script'],n) for k,n in (('role','ROLE'),('job','JOB'),('author','AUTHOR'),('domain','DOMAIN'))}}
OK['xplat']['approach']|={'none','unclear'}; OK['script']['job']|={'other','unclear'}
def post(url,h,body):
    for t in range(6):
        try: return json.load(urllib.request.urlopen(urllib.request.Request(url,json.dumps(body).encode(),{'content-type':'application/json',**h}),timeout=180))
        except urllib.error.HTTPError as e:
            if e.code not in(429,500,502,503,529): raise RuntimeError(f'HTTP {e.code} '+e.read().decode('utf8','replace')[:300])
        except (urllib.error.URLError,TimeoutError): pass
        time.sleep(4*2**t)
    raise RuntimeError('gave up after retries')
def ask(sys_,user):
    if A.backend=='claude':
        env={k:v for k,v in os.environ.items() if k!='CLAUDECODE'}
        r=subprocess.run(['claude','-p','--model',A.model,'--output-format','json','--tools','','--strict-mcp-config','--setting-sources','','--disable-slash-commands','--no-session-persistence','--system-prompt',sys_],input=user,capture_output=True,text=True,timeout=300,env=env,cwd=tempfile.gettempdir())
        if r.returncode: raise RuntimeError((r.stderr or r.stdout)[:300])
        d=json.loads(r.stdout); d=d[-1] if isinstance(d,list) else d; u=d.get('usage',{})
        if d.get('is_error'): raise RuntimeError(str(d.get('result'))[:300])
        return d['result'],','.join(d.get('modelUsage',{})) or A.model,sum(u.get(k,0) or 0 for k in('input_tokens','cache_read_input_tokens','cache_creation_input_tokens')),u.get('output_tokens',0),d.get('total_cost_usd') or 0
    if A.backend=='anthropic':
        d=post('https://api.anthropic.com/v1/messages',{'x-api-key':os.environ['ANTHROPIC_API_KEY'],'anthropic-version':'2023-06-01'},{'model':A.model,'max_tokens':8000,'system':sys_,'messages':[{'role':'user','content':user}]})
        i,o=d['usage']['input_tokens'],d['usage']['output_tokens']; return ''.join(b.get('text','') for b in d['content']),d['model'],i,o,(i*A.price_in+o*A.price_out)/1e6
    d=post(f'https://generativelanguage.googleapis.com/v1beta/models/{A.model}:generateContent',{'x-goog-api-key':os.environ['GEMINI_API_KEY']},{'systemInstruction':{'parts':[{'text':sys_}]},'contents':[{'role':'user','parts':[{'text':user}]}],'generationConfig':{'responseMimeType':'application/json','temperature':0}})
    u=d.get('usageMetadata',{}); i,o=u.get('promptTokenCount',0),u.get('candidatesTokenCount',0)+u.get('thoughtsTokenCount',0)
    return ''.join(p.get('text','') for p in d['candidates'][0]['content']['parts'] if not p.get('thought')),d.get('modelVersion',A.model),i,o,(i*A.price_in+o*A.price_out)/1e6
def check(mode,b,txt):
    m=re.search(r'\[.*\]',txt,re.S)
    if not m: raise ValueError('no JSON array')
    rows=json.loads(m[0]); want=[x['repo'] for x in b['items']]
    if [str(r.get('repo','')).lower() for r in rows]!=[w.lower() for w in want]: raise ValueError('projects do not match')
    for r,it in zip(rows,b['items']):
        n=len(it['ev']); bad=[]
        def one(k,v,s):
            if v not in s: bad.append(f'{k}={v}')
        if mode=='xplat':
            if r.get('software') is not False:
                for k in('reach','form','domain','approach'): one(k,r.get(k),OK[mode][k])
                for p in r.get('os_problems') or []: one('os_problems',p,OK[mode]['os_problems'])
            evs=r.get('ev') or []
        else:
            for k in('role','author','domain'): one(k,r.get(k),OK[mode][k])
            evs=[]
            for e in r.get('embeds') or []:
                one('main_job',e.get('main_job'),OK[mode]['job']); evs+=e.get('ev') or []
                for j in e.get('other_jobs') or []: one('other_jobs',j,OK[mode]['job'])
        r['repo']=it['repo']; r['off_scheme']=bad; r['bad_ev']=[e for e in evs if not(re.fullmatch(r'E\d+',str(e)) and 1<=int(str(e)[1:])<=n)]
    if sum(bool(r['off_scheme']) for r in rows)>len(rows)//2: raise ValueError('off scheme: '+str([r['off_scheme'] for r in rows])[:200])
    return rows
def job(mode,b):
    if A.max_usd and tot['usd']>=A.max_usd: return
    user='\n\n'.join('PROJECT '+x['repo']+'\n'+'\n'.join(x['ev']) for x in b['items'])+'\n\nReturn the JSON array only.'; err=''
    for t in range(2):
        try:
            txt,model,i,o,usd=ask(P[mode],user)
            with lock: tot['in']+=i; tot['out']+=o; tot['usd']+=usd
            rows=check(mode,b,txt)
            with lock:
                with open(f'{A.out}/{mode}.jsonl','a') as f: f.write(json.dumps({'batch':b['id'],'model':model,'prompt':hashlib.sha256(P[mode].encode()).hexdigest()[:12],'evidence':hashlib.sha256(user.encode()).hexdigest()[:12],'in':i,'out':o,'usd':usd,'rows':rows},ensure_ascii=False)+'\n')
                tot['ok']+=1
                if tot['ok']%50==0: print(tot,flush=True)
            return
        except Exception as e: err=repr(e)[:300]
    with lock:
        tot['bad']+=1; print('failed',b['id'],err,flush=True)
        with open(f'{A.out}/failed.jsonl','a') as f: f.write(json.dumps({'batch':b['id'],'err':err})+'\n')
todo=[]
for mode in (['xplat','script'] if A.mode=='both' else [A.mode]):
    done=set(); fn=f'{A.out}/{mode}.jsonl'
    if os.path.exists(fn): done={json.loads(l)['batch'] for l in open(fn)}
    bs=[b for f in sorted(glob.glob(f'{A.evidence}/{mode}-{A.tag}-*.json*')) for b in json.load(gzip.open(f,'rt') if f.endswith('.gz') else open(f))]
    if A.limit: bs=bs[:A.limit]
    todo+=[(mode,b) for b in bs if b['id'] not in done]
print(len(todo),'batches to do'); t0=time.time()
with cf.ThreadPoolExecutor(A.workers) as p: list(p.map(lambda x:job(*x),todo))
print('done',tot,round(time.time()-t0),'s')
