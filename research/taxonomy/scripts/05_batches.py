"""Turn scan rows into short evidence blocks with ids, shuffle with a fixed seed, and cut batches for a model.
Usage: python3 05_batches.py SCAN.jsonl META.jsonl (xplat|script) OUTDIR PER_BATCH TAG [ONLY.txt] [SKIP.txt]
TAG goes into batch ids. ONLY keeps the listed projects, in that order; SKIP leaves projects out."""
import gzip,json,sys,os,random,re
SCAN,META,MODE,OUT=sys.argv[1:5]; N=int(sys.argv[5]) if len(sys.argv)>5 else 5
meta={}
for l in open(META):
    x=json.loads(l)
    if not x.get('missing'): meta[x['full_name'].lower()]=x
rows={}
for l in open(SCAN):
    x=json.loads(l)
    if not x.get('error'): rows[x['repo'].lower()]=x
MAIL=re.compile(r'[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+(\.[A-Za-z0-9-]+)+')
NOISE=re.compile(r'auto-initialize'); PYO3=re.compile(r'pyo3|python',re.I)
def real(h): return not(h[1]=='PyO3' and NOISE.search(h[4]) and not PYO3.search(h[4]+h[2]))
def own(x): return sorted({f'{h[0]}|{h[1]}' for h in x.get('embed',[]) if h[5]=='own' and real(h)})
CORE=re.compile(r'(^|/)(l(auxlib|baselib|init|ua|tablib|oslib|iolib|strlib|mathlib|corolib|bitlib|dblib|oadlib|utf8lib|state|api)\.(c|h|cpp)|embed\.h|pybind11\.h)$')  # the engine's own files say nothing about the host
STRONG=re.compile(r'(embed(s|ded|dable)?|script(able|ing)|extensib|extend(ed)?|plugins?|add-?ons?|macros?|mods?|modding|hooks?|automat\w+|configur\w+|custom\w*) .{0,60}\b(lua(jit|u)?|python|m?ruby|javascript|quickjs|starlark|rhai|tcl|scheme|squirrel|angelscript|wren|groovy)\b|\b(lua(jit|u)?|python|m?ruby|javascript|quickjs|starlark|rhai|tcl|scheme|squirrel|angelscript|wren|groovy)\b.{0,40}(script|plugin|macro|mod(s|ding)\b|hook|add-?on|engine|interpreter|runtime|vm\b)',re.I)
def script_candidate(x):
    """An interpreter call in the project's own code, a vendored engine, or a README line that says scripts extend it."""
    return bool(own(x)) or any(h[5]=='vendor' and real(h) for h in x.get('embed',[])) or any(STRONG.search(l) for l in x.get('script_lines',[]))
def ev(x,m):
    E=[]; a=lambda k,v:E.append(f'{k}: {v}') if v else None
    a('description',(m.get('description') or '')[:220]); a('topics',', '.join((m.get('topics') or [])[:12])); a('main language',m.get('language'))
    a('README start',re.sub(r'\s+',' ',x.get('readme',''))[:700 if MODE=='xplat' else 500])
    if MODE=='xplat':
        for l in x.get('os_lines',[])[:4]: a('README on systems',l[:200])
        a('CI and release files name',', '.join(x.get('ci_os',[]))); a('source files in per-system folders or names',', '.join(f'{k} {v}' for k,v in x.get('os_files',{}).items()))
        a('top folders',' '.join(x.get('top',[])[:16])); a('file types',', '.join(f'{k} {v}' for k,v in list(x.get('ext',{}).items())[:7])); a('frameworks in manifests',', '.join(x.get('frameworks',[]))); a('manifests',', '.join(x.get('manifests',[])[:5]))
        p=sorted(x.get('problems',{}).items(),key=lambda kv:(-len([o for o in kv[1] if o!='any']),-sum(kv[1].values())))[:9]
        for k,v in p:
            e=[x['problem_ex'].get(k+'/'+o,'') for o in v]; a(f'code for {k}','; '.join(f'{o} {c} files' for o,c in v.items())+'. e.g. '+(e[0] if e else ''))
    else:
        for l in x.get('script_lines',[])[:6]: a('README on scripts',l[:240])
        a('interpreter calls found (language|engine|where: hits)',', '.join(f'{k}: {v}' for k,v in list(x.get('embed_n',{}).items())[:10] if not k.startswith('python|PyO3') or 'python|PyO3' in own(x)))
        seen={}
        EH=[h for h in x.get('embed',[]) if not CORE.search(h[2])] or x.get('embed',[])
        for h in EH:
            if real(h) and (h[5]=='own' or not own(x)):
                if seen.setdefault((h[0],h[1]),0)<2: seen[(h[0],h[1])]+=1; a('code',f'{h[2]}:{h[3]} {h[4][:130]}')
        for h in ([h for h in x.get('host_api',[]) if not CORE.search(h[0])] or x.get('host_api',[])[:2])[:8]: a('functions given to scripts',f'{h[0]} {h[1][:120]}')
        a('script files',', '.join(x.get('scripts',[])[:8])); a('docs on scripting',', '.join(x.get('script_docs',[])[:6]))
        for l in x.get('doc_heads',[])[:2]: a('doc text',l[:420])
        a('top folders',' '.join(x.get('top',[])[:14]))
    return [f'E{i+1} '+MAIL.sub('[email]',e) for i,e in enumerate(E)]
TAG=sys.argv[6] if len(sys.argv)>6 else 'full'; rd=lambda i:[l.lower() for l in open(sys.argv[i]).read().split()] if len(sys.argv)>i and sys.argv[i]!='-' else []
only,skip=rd(7),set(rd(8))
sel=[k for k,x in rows.items() if k in meta and (MODE=='xplat' or script_candidate(x))]
sel.sort(); random.Random(20261223).shuffle(sel)
if only: ok=set(sel); sel=[k for k in only if k in ok]
sel=[k for k in sel if k not in skip]
os.makedirs(OUT,exist_ok=True); allb=[]
for i in range(0,len(sel),N): allb.append({'id':f'{MODE}-{TAG}-{i//N:04d}','items':[{'repo':rows[k]['repo'],'ev':ev(rows[k],meta[k])} for k in sel[i:i+N]]})
for j in range(0,len(allb),25): 
    with gzip.GzipFile(f'{OUT}/{MODE}-{TAG}-{j//25:03d}.json.gz','wb',mtime=0) as f: f.write(json.dumps(allb[j:j+25],ensure_ascii=False).encode())
print(MODE,'projects',len(sel),'batches',len(allb),'chars/project',sum(len(json.dumps(b['items'],ensure_ascii=False)) for b in allb)//max(1,len(sel)))
