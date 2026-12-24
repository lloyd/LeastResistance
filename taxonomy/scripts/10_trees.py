"""Build the two trees: families, kinds, and leaves with real examples, each with its share, interval and count.
Usage: python3 10_trees.py LABELS_DIR SCAN.jsonl META.jsonl FRAME.txt FRAME_SCANNED SAMPLE_SIZE OUTDIR
Formula-only hosts (CEL, expr) are counted apart, so the scripting shares describe programs that run a full language."""
import json,sys,random,collections,os
LAB,SCAN,META,FRAME,NF,NX,OUT=sys.argv[1:8]; NF=int(NF); NX=int(NX); C=collections.Counter
rows=lambda m:{r['repo'].lower():r for l in open(f'{LAB}/{m}.jsonl') for r in json.loads(l)['rows']}
S,X=rows('script'),rows('xplat'); scan={}; meta={}
for l in open(SCAN): x=json.loads(l); scan[x['repo'].lower()]=x
for l in open(META):
    x=json.loads(l)
    if not x.get('missing'): meta[x['full_name'].lower()]=x
stars=lambda k:meta.get(k,{}).get('stars',0)
def lang(e):
    l=e['lang']
    return {'typescript':'javascript','other':'other language','own_language':'own language','scheme_lisp':'scheme/lisp','csharp':'C#'}.get(l,l if l in('lua','python','ruby','javascript','starlark','rhai','tcl','perl','groovy','go','expression') else 'other language')
for r in S.values():
    for e in r.get('embeds') or []: e['l']=lang(e)
allhosts={k:r for k,r in S.items() if r['role']=='host' and r.get('embeds')}
hosts={k:dict(r,embeds=[e for e in r['embeds'] if e['l']!='expression']) for k,r in allhosts.items() if any(e['l']!='expression' for e in r['embeds'])}
ships={k:r for k,r in X.items() if r.get('software') is not False and r['reach']=='ships_multi'}
def boot(units,f,n=2000,seed=7):
    rnd=random.Random(seed); N=len(units); base=f(units); d=[f([units[rnd.randrange(N)] for _ in range(N)]) for _ in range(n)]
    return {k:[round(100*base[k],1),*(round(100*sorted(x.get(k,0) for x in d)[i],1) for i in(int(.025*n),int(.975*n)-1))] for k in sorted(base,key=lambda k:-base[k])}
def share(u):
    c=C()
    for x in u:
        for k,w in x: c[k]+=w
    t=sum(c.values()); return {k:v/t for k,v in c.items()}
def having(u): return {k:v/len(u) for k,v in C(k for x in u for k in x).items()}
def mix(p,n,floor):
    keep={k:v[0] for k,v in p.items() if v[0]>=floor and k not in('other','unclear')}; t=sum(keep.values()); raw={k:n*v/t for k,v in keep.items()}; a={k:max(1,int(v)) for k,v in raw.items()}
    for k in sorted(raw,key=lambda k:a[k]-raw[k])[:max(0,n-sum(a.values()))]: a[k]+=1
    return a
FAM_S={'Extend the program':['plugins','automation_macros','ui_customization','configuration'],'Decide and reshape data':['data_transform','traffic_rules','formulas_expressions','server_side_logic','content_extractors'],'Run code someone else wrote':['agent_code','user_code_execution','workflow_steps','page_scripts'],'Drive a world or a machine':['game_logic','device_control','modeling_and_science'],'Check and build':['test_scenarios','build_definitions'],'Not placed':['other','unclear']}
FAM_X={'Processes and signals':['processes','signals','services_autostart'],'Files and folders':['user_paths','file_locks_atomic','file_watching','filesystem_semantics'],'Screen, sound and input':['windowing_ui','gpu_graphics','clipboard_tray_notify','webview','audio_video','input_devices','text_fonts','terminal'],'Talking to other programs':['sockets_event_loop','local_ipc','http_tls'],'Libraries, memory and threads':['dynamic_libraries','threads_sync','virtual_memory','cpu_simd','toolchains_builds'],'The system itself':['system_info','credentials','sandbox_permissions','packaging_update'],'Not placed':['other']}
D={}
import re
CORE=re.compile(r'(^|/)(l(auxlib|baselib|init|ua|ualib|tablib|oslib|iolib|strlib|mathlib|state|api)\.(c|h|cpp)|embed\.h|pybind11\.h|(quickjs|duktape|ruby)\.h)$|node_modules/')
def ptr(k,lg):
    x=scan.get(k) or {}; own=[h for h in x.get('embed',[]) if h[5]=='own' and h[0]==lg] or [h for h in x.get('embed',[]) if h[0]==lg]
    own=[h for h in own if not CORE.search(h[2])]
    return f"https://github.com/{x['repo']}/blob/{x['commit']}/{own[0][2]}#L{own[0][3]}" if own and x.get('commit') else f"https://github.com/{x.get('repo',k)}"
ju=[[(e['main_job'],1/len(r['embeds'])) for e in r['embeds']] for r in hosts.values()]
jobs=boot(ju,share); fam={j:f for f,js in FAM_S.items() for j in js}
fr=[l.strip().lower() for l in open(FRAME)]; first=fr[:NF]; big=set(fr)
D['scripting']={'hosts_any':len(allhosts),'hosts':len(hosts),'formula_only':len(allhosts)-len(hosts),'jobs':jobs,'families':boot([[(fam.get(j,'Not placed'),w) for j,w in u] for u in ju],share),
 'languages':boot([{e['l'] for e in r['embeds']} for r in hosts.values()],having),'languages_random_sample':boot([{e['l'] for e in hosts[k]['embeds']} for k in first if k in hosts],having),
 'authors':boot([[(r['author'],1)] for r in hosts.values()],share),'domains':boot([[(r['domain'].replace('ai_and_agents','ai_agents'),1)] for r in hosts.values()],share),
 'per_100_popular':boot([['host'] if k in hosts else ['no'] for k in first],having,400),
 'jobs_5000_up':share([[(e['main_job'],1/len(r['embeds'])) for e in r['embeds']] for k,r in hosts.items() if k in big]),'jobs_1000_5000':share([[(e['main_job'],1/len(r['embeds'])) for e in r['embeds']] for k,r in hosts.items() if k not in big]),
 'n_big':sum(k in big for k in hosts),
 'jobs_by_language':{l:boot([[(e['main_job'],1) for e in r['embeds'] if e['l']==l] for r in hosts.values() if any(e['l']==l for e in r['embeds'])],share,600) for l in('javascript','lua','python')},
 'n_by_language':dict(C(l for r in hosts.values() for l in {e['l'] for e in r['embeds']}).most_common()),'several_languages':sum(len({e['l'] for e in r['embeds']})>1 for r in hosts.values())}
GROUP={'native':{'C','C++','Rust','Go','Swift','Objective-C','Objective-C++','Zig','Pascal','D','Nim','Crystal'},'jvm_or_dotnet':{'Java','Kotlin','C#','Scala','Groovy','Clojure'},'javascript_or_typescript':{'JavaScript','TypeScript','Vue','Svelte'},'python':{'Python'}}
D['scripting']['languages_by_program']={}
for n,ls in GROUP.items():
    H=[r for k,r in hosts.items() if meta.get(k,{}).get('language') in ls]
    D['scripting']['languages_by_program'][n]={'programs':len(H),**boot([{e['l'] for e in r['embeds']} for r in H],having,1000)}
    if n=='native': D['scripting']['jobs_native']=boot([[(e['main_job'],1/len(r['embeds'])) for e in r['embeds']] for r in H],share)
pu=[[(p,1/len(set(r['os_problems']))) for p in set(r['os_problems'])] for r in ships.values() if r.get('os_problems')]; probs=boot([set(r.get('os_problems') or []) for r in ships.values()],having); pshare=boot(pu,share); famx={j:f for f,js in FAM_X.items() for j in js}
def code(k,mode):
    p=(scan.get(k) or {}).get('problems',{}); return {q for q,v in p.items() if mode=='touched' or len([o for o in v if o!='any'])>=1}
def persys(k):
    p=(scan.get(k) or {}).get('problems',{}); return {q for q,v in p.items() if len([o for o in v if o!='any'])>=2}
D['cross_platform']={'sampled':NX,'labeled':len(X),'ships':len(ships),'problems_central':probs,'problem_share':pshare,'families':boot([[(famx.get(j,'Not placed'),w) for j,w in u] for u in pu],share),
 'problems_code_touched':boot([code(k,'touched') for k in ships],having,600),'problems_code_per_system':boot([persys(k) for k in ships],having,600),
 'reach':boot([[(r['reach'] if r.get('software') is not False else 'not_software',1)] for r in X.values()],share),
 'approach':boot([[(r['approach'],1)] for r in ships.values()],share),'form':boot([[(r['form'],1)] for r in ships.values()],share),'domain':boot([[(r['domain'].replace('ai_and_agents','ai_agents'),1)] for r in ships.values()],share),
 'languages':boot([[(meta[k]['language'],1)] for k in ships if k in meta],share),'systems':boot([set(r.get('systems') or []) for r in ships.values()],having),
 'five_systems':sum(len(set(r.get('systems') or []))==5 for r in ships.values()),'desktop_and_phone':sum(bool({'ios','android'}&set(r.get('systems') or [])) and bool({'windows','macos','linux'}&set(r.get('systems') or [])) for r in ships.values()),
 'hosts_scripts':sum(k in hosts for k in ships),'approach_by_language':{l:dict(C(r['approach'] for k,r in ships.items() if meta.get(k,{}).get('language')==l).most_common()) for l in('Go','Rust','C++','C','Python','TypeScript','JavaScript','Zig')}}
D['task_mix']={'scripting_120':mix(jobs,120,2.0),'system_60':mix(pshare,60,2.0)}
AREAS={'Stream a reply over HTTP':lambda k,r,q:q&{'http_tls','sockets_event_loop'},'Run a tool and stop everything it started':lambda k,r,q:q&{'processes','signals'},'Talk to a local client':lambda k,r,q:q&{'local_ipc'},'Save a session and recover':lambda k,r,q:q&{'file_locks_atomic','user_paths'},'Embed a script engine':lambda k,r,q:k in hosts,'Run as an iOS library':lambda k,r,q:'ios' in (r.get('systems') or [])}
OUTSIDE={'Windows, graphics, sound and input':{'windowing_ui','gpu_graphics','clipboard_tray_notify','webview','audio_video','input_devices','text_fonts'},'Load native libraries':{'dynamic_libraries'},'Threads and memory':{'threads_sync','virtual_memory','cpu_simd'},'Terminal':{'terminal'},'Watch files':{'file_watching'},'Services, keys and permissions':{'services_autostart','credentials','sandbox_permissions'}}
D['plan_areas']=boot([[a for a,f in AREAS.items() if f(k,r,set(r.get('os_problems') or []))] for k,r in ships.items()],having,1000)
D['outside_plan_areas']=boot([[a for a,q in OUTSIDE.items() if q&set(r.get('os_problems') or [])] for r in ships.values()],having,1000)
D['task_mix'].update({'scripting_60':mix(jobs,60,2.0),'system_24_by_area':mix(D['plan_areas'],24,2.0),'system_24_by_family':mix(D['cross_platform']['families'],24,2.0)})
# leaves
def leaves(items,key,n=3): return sorted(items,key=key)[:n]
T={'scripting':[],'cross_platform':[]}; sure={'high':0,'medium':1,'low':2}
for f,js in FAM_S.items():
    node={'family':f,'share':D['scripting']['families'].get(f),'kinds':[]}
    for j in sorted([j for j in js if j in jobs],key=lambda j:-jobs[j][0]):
        it=[(k,r,e) for k,r in hosts.items() for e in r['embeds'] if e['main_job']==j]; dom=C(r['domain'].replace('ai_and_agents','ai_agents') for _,r,_ in it).most_common(4)
        lv=[]
        for d,c in dom:
            if c<2 and lv: continue
            ex=leaves([t for t in it if t[1]['domain']==d],lambda t:(sure[t[1]['sure']],-stars(t[0])),2)
            lv.append({'area':d,'count':c,'examples':[{'repo':scan[k]['repo'],'language':e['l'],'engine':e['engine'],'scripts_do':e['says'],'at':ptr(k,e['lang'])} for k,r,e in ex if k in scan]})
        node['kinds'].append({'kind':j,'share':jobs[j],'projects':len({k for k,_,_ in it}),'languages':dict(C(e['l'] for _,_,e in it).most_common(4)),'authors':dict(C(r['author'] for _,r,_ in it).most_common(3)),'leaves':lv})
    T['scripting'].append(node)
for f,ps in FAM_X.items():
    node={'family':f,'share':D['cross_platform']['families'].get(f),'kinds':[]}
    for p in sorted([p for p in ps if p in probs],key=lambda p:-probs[p][0]):
        it=[(k,r) for k,r in ships.items() if p in (r.get('os_problems') or [])]; lv=[]
        for a,c in C(r['approach'] for _,r in it).most_common(3):
            ex=leaves([t for t in it if t[1]['approach']==a],lambda t:((t[1]['os_problems']).index(p),sure[t[1]['sure']],-stars(t[0])),2)
            lv.append({'approach':a,'count':c,'examples':[{'repo':scan[k]['repo'],'does':r['job'],'language':meta.get(k,{}).get('language'),'at':(lambda x,e:f"https://github.com/{x['repo']}/blob/{x['commit']}/{e}" if e else f"https://github.com/{x['repo']}")(scan[k],next((v.split(' @ ')[1] for q,v in scan[k].get('problem_ex',{}).items() if q.split('/')[0]==p and ' @ ' in v),None))} for k,r in ex if k in scan]})
        node['kinds'].append({'kind':p,'central_in':probs[p],'share':pshare.get(p),'code_per_system':D['cross_platform']['problems_code_per_system'].get(p),'projects':len(it),'leaves':lv})
    T['cross_platform'].append(node)
os.makedirs(OUT,exist_ok=True); json.dump(D,open(OUT+'/measured.json','w'),indent=1); json.dump(T,open(OUT+'/trees.json','w'),indent=1,ensure_ascii=False)
def pc(v): return f'{v[0]:.0f}% ({v[1]:.0f} to {v[2]:.0f})' if v else ''
W=lambda t:t.replace('_',' ')
L=['# What real projects do','','Generated by `scripts/10_trees.py`. Do not edit. Each figure is a share with its 95% interval. Examples link to the line that shows it.','',f"## Embedded scripting: {len(hosts)} programs",'','Shares are of programs. A program with several script languages is split between them.','']
for n in T['scripting']:
    if not n['share']: continue
    L+=[f"### {n['family']}: {pc(n['share'])}",'']
    for k in n['kinds']:
        L.append(f"- **{W(k['kind'])}**: {pc(k['share'])}, {k['projects']} programs. Languages: "+', '.join(f'{a} {b}' for a,b in k['languages'].items())+'. Written mostly by: '+W(next(iter(k['authors'])))+'.')
        for l in k['leaves']: L.append(f"    - {W(l['area'])} ({l['count']}): "+'; '.join(f"[{e['repo']}]({e['at']}), {e['language']}: {e['scripts_do'].rstrip('.')}" for e in l['examples']))
    L.append('')
L+=[f"## Cross-platform software: {len(ships)} projects from a random {NX}",'','The first figure is how many projects have this among their three most central system problems. The second is how many have separate code for two or more systems, counted without a model.','']
for n in T['cross_platform']:
    if not n['share'] or n['family']=='Not placed': continue
    L+=[f"### {n['family']}: {pc(n['share'])} of all system problems named",'']
    for k in n['kinds']:
        L.append(f"- **{W(k['kind'])}**: central in {pc(k['central_in'])}"+(f"; separate code in {pc(k['code_per_system'])}" if k['code_per_system'] else '')+f". {k['projects']} projects.")
        for l in k['leaves']: L.append(f"    - {W(l['approach'])} ({l['count']}): "+'; '.join(f"[{e['repo']}]({e['at']}), {e['language']}: {e['does'].rstrip('.')}" for e in l['examples']))
    L.append('')
open(OUT+'/tree.md','w').write('\n'.join(L)+'\n')
for a in D: print('##',a); [print(k,json.dumps(v)[:1300]) for k,v in D[a].items()]
