"""Shallow-clone each repo without checking it out, read evidence from git objects, delete the clone. No project code runs.
Usage: python3 04_scan.py NAMES.txt OUT.jsonl [WORKERS] [MAXSECONDS]   (resumable)"""
import os,sys
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import json,re,subprocess,shutil,time,collections,tempfile,threading
from concurrent.futures import ProcessPoolExecutor,as_completed
from patterns import *
NAMES,OUT=sys.argv[1:3]; NW=int(sys.argv[3]) if len(sys.argv)>3 else 6; MAXS=float(sys.argv[4]) if len(sys.argv)>4 else 1e9
START=time.time(); TMP='/tmp/work/clones'; os.makedirs(TMP,exist_ok=True)
ENV={**os.environ,'GIT_TERMINAL_PROMPT':'0','GIT_LFS_SKIP_SMUDGE':'1','GIT_NO_LAZY_FETCH':'1'}
vend=re.compile(r'(^|/)('+'|'.join(map(re.escape,VENDOR))+r')(/|$)',re.I); testy=re.compile(r'(^|/)(tests?|testing|testdata|spec|fixtures|__tests__|benchmarks?|e2e)(/|$)|_test\.|\.test\.|\.spec\.',re.I)
PT=[(p,o,t) for p,os_ in PROBLEMS.items() for o,ts in os_.items() for t in ts]; PC=[(p,o,re.compile(t)) for p,o,t in PT]
PR='|'.join('('+t+')' for _,_,t in PT)
EC=[(k,re.compile(t)) for k,ts in EMBED.items() for t in ts]; ER='|'.join('('+t+')' for ts in EMBED.values() for t in ts)
HR='|'.join(HOST_API)
# git grep -E lacks \b inside groups on some builds; GNU regex supports it. Parsing below re-checks each hit in Python.
MAN=re.compile(r'(^|/)(package\.json|Cargo\.toml|go\.mod|CMakeLists\.txt|meson\.build|pyproject\.toml|setup\.py|pubspec\.yaml|build\.gradle(\.kts)?|pom\.xml|Package\.swift|vcpkg\.json|conanfile\.(txt|py)|build\.zig(\.zon)?|Gemfile|composer\.json|[^/]+\.csproj|[^/]+\.gemspec|configure\.ac|mix\.exs|Podfile)$')
FW={'electron':r'"electron"','tauri':r'"?tauri"?\s*[:=]|@tauri-apps','flutter':r'^\s*flutter:|sdk: flutter','react-native':r'"react-native"','qt':r'\bQt[56]?\b|PyQt|PySide','sdl':r'\bSDL[23]?\b|sdl[23]\b','gtk':r'gtk\+?-?[34]|gtk4','wxwidgets':r'wxWidgets|wxPython','glfw':r'\bglfw','winit':r'\bwinit\b','egui':r'\beframe|egui\b','avalonia':r'Avalonia','maui':r'UseMaui','compose-mp':r'org\.jetbrains\.compose|compose\.desktop','kmp':r'kotlin\("multiplatform"\)|kotlin-multiplatform|org\.jetbrains\.kotlin\.multiplatform','imgui':r'imgui','libuv':r'\blibuv\b|uv_a\b','tokio':r'^tokio\b','boost':r'\bBoost\b','cordova/capacitor':r'"@?(cordova|capacitor)','wails':r'wailsapp','fyne':r'fyne\.io','bubbletea':r'bubbletea','crossterm/ratatui':r'crossterm|ratatui','libgdx':r'gdx'}
def git(d,*a,t=45,inp=None):
    try: p=subprocess.run(['git','-C',d,'-c','core.quotepath=off','-c','grep.threads=2',*a],capture_output=True,timeout=t,env=ENV,input=inp)
    except subprocess.TimeoutExpired as e: return (e.stdout or b'').decode('utf8','replace'),'timeout'
    return p.stdout.decode('utf8','replace'),(p.stderr.decode('utf8','replace')[:200] if p.returncode>1 else '')
def cat(d,path,n):
    s,_=git(d,'cat-file','blob','HEAD:'+path,t=15); return s[:n]
def clean(md):
    md=re.sub(r'<!--.*?-->|```.*?```','',md,flags=re.S); md=re.sub(r'!\[[^\]]*\]\([^)]*\)|<[^>]+>','',md); md=re.sub(r'\[([^\]]*)\]\([^)]*\)',r'\1',md)
    return re.sub(r'\n\s*\n+','\n',re.sub(r'[ \t]+',' ',md)).strip()
CACHE={}
def which(t):
    if t not in CACHE:
        if len(CACHE)>200000: CACHE.clear()
        CACHE[t]=[(pr,osn) for pr,osn,rx in PC if rx.search(t)]
    return CACHE[t]
def scan(n):
    d=tempfile.mkdtemp(dir=TMP); r={'repo':n,'v':2}; t0=time.time()
    try:
        c=subprocess.run(['git','clone','-q','--depth','1','--no-tags','--filter=blob:limit=200k','--no-checkout','https://github.com/'+n,d+'/r'],capture_output=True,timeout=150,env=ENV); g=d+'/r'
        if c.returncode: r['error']=c.stderr.decode('utf8','replace')[-200:]; return r
        r['commit']=git(g,'rev-parse','HEAD')[0].strip()
        fs=git(g,'ls-tree','-r','--name-only','HEAD')[0].splitlines(); r['files']=len(fs)
        own=[f for f in fs if not vend.search(f)]; ext=collections.Counter(f.rsplit('.',1)[-1].lower() for f in own if '.' in f.rsplit('/',1)[-1])
        r['ext']=dict(ext.most_common(12)); top=collections.Counter(f.split('/')[0]+'/' for f in fs if '/' in f); r['top']=[k for k,_ in top.most_common(25)]
        pd=collections.Counter()
        for f in own:
            l=f.lower()
            for o,rx in (('win',r'(^|/)(win32|windows|win|msw)(/|$)|[_-](win32|windows|win)\.\w+$'),('mac',r'(^|/)(macos|osx|darwin|mac|cocoa)(/|$)|[_-](macos|darwin|osx|mac)\.\w+$'),('ios',r'(^|/)ios(/|$)|[_-]ios\.\w+$'),('nix',r'(^|/)(linux|unix|posix|x11|wayland)(/|$)|[_-](linux|unix|posix)\.\w+$'),('android',r'(^|/)android(/|$)|[_-]android\.\w+$')):
                if re.search(rx,l): pd[o]+=1
        r['os_files']=dict(pd)
        rd=sorted([f for f in fs if '/' not in f and re.match(r'readme(\.|$)',f,re.I)],key=lambda f:(not f.lower().endswith('.md'),len(f))) or [f for f in fs if re.match(r'(\.github|docs?)/readme\.md$',f,re.I)]
        txt=clean(cat(g,rd[0],60000)) if rd else ''; r['readme']=txt[:3500]
        L=[l.strip()[:260] for l in txt.splitlines()]
        r['os_lines']=[l for l in L if len(re.findall(r'\b(windows|macos|mac os|os x|linux|ios|android|freebsd|cross[- ]platform|multi[- ]?platform)\b',l,re.I))>=2 or re.search(r'cross[- ]platform|multi[- ]?platform',l,re.I)][:6]
        r['script_lines']=[l for l in L if re.search(r'\b(lua|luajit|luau|python|ruby|mruby|javascript|quickjs|starlark|rhai|tcl|scheme|lisp|squirrel|angelscript|wren|groovy)\b',l,re.I) and re.search(r'script|plugin|extend|extens|embed|macro|automat|mod(s|ding)\b|hook|config|custom',l,re.I)][:8]
        ms=sorted([f for f in own if MAN.search(f)],key=lambda f:(f.count('/'),len(f)))[:14]; mt='\n'.join(cat(g,f,30000) for f in ms); r['manifests']=ms[:8]
        r['frameworks']=[k for k,v in FW.items() if re.search(v,mt,re.M)]
        wf=[f for f in fs if re.match(r'\.github/workflows/.*\.ya?ml$',f) or f in('.travis.yml','appveyor.yml','.appveyor.yml','azure-pipelines.yml','.cirrus.yml','.gitlab-ci.yml','.goreleaser.yml','.goreleaser.yaml')][:25]
        wt='\n'.join(cat(g,f,40000) for f in wf); r['ci_os']=[o for o,x in(('linux',r'ubuntu|linux'),('macos',r'macos|osx|darwin'),('windows',r'windows|win32|win64|appveyor'),('ios',r'\bios\b|iphoneos'),('android',r'android')) if re.search(x,wt,re.I)]; r['ci_files']=len(wf)
        # write only source files to a temp folder (big or missing blobs skipped), then search them with ripgrep
        miss={l[1:] for l in git(g,'rev-list','--objects','--missing=print','HEAD')[0].splitlines() if l.startswith('?')}
        want=re.compile(r'\.('+'|'.join(EXTS+['toml','csproj'])+r')$|(^|/)(go\.mod|package\.json)$'); src=[]
        for l in git(g,'ls-tree','-r','-z','HEAD')[0].split('\0'):
            if '\t' not in l: continue
            meta,path=l.split('\t',1); m=meta.split()
            if m[1]=='blob' and m[0]!='120000' and m[2] not in miss and want.search(path): src.append(path)
        r['src_files']=len(src); r['skipped_big']=len(miss)
        if src:
            _,e1=git(g,'read-tree','HEAD',t=60)
            _,e=git(g,'-c','core.symlinks=false','checkout-index','-z','--stdin','-f','-q',t=90,inp='\0'.join(src).encode()+b'\0'); e=e or e1
            if e: r['checkout_err']=e
        def rg(rx,*a,globs=()):
            try: p=subprocess.run(['rg','--no-config','--no-ignore','--hidden','--color=never','--no-heading','--with-filename','-j2','--dfa-size-limit','200M','--max-columns=400',*a,*[x for v in globs for x in ('-g',v)],'-e','(?-u)'+rx,'.'],cwd=g,capture_output=True,timeout=60)
            except subprocess.TimeoutExpired as e: r['grep_err']='timeout'; return (e.stdout or b'').decode('utf8','replace').splitlines()
            if p.returncode>1: r['grep_err']=p.stderr.decode('utf8','replace')[:200]
            return [l[2:] if l.startswith('./') else l for l in p.stdout.decode('utf8','replace').splitlines()]
        NV=['!.git']+['!**/'+v+'/**' for v in VENDOR]
        o=[l for l in rg(PR,'-o','--max-count=30',globs=NV)]
        cnt=collections.defaultdict(lambda:collections.defaultdict(set)); ex={}
        for l in o:
            p=['']+l.split(':',1)
            if len(p)<3 or testy.search(p[1]): continue
            for pr,osn in which(p[2]):
                cnt[pr][osn].add(p[1]); ex.setdefault(pr+'/'+osn,p[2][:40]+' @ '+p[1][:110])
        r['problems']={k:{a:len(b) for a,b in v.items()} for k,v in cnt.items()}; r['problem_ex']=ex
        hits=[]
        for l in rg(ER,'-n','--max-count=3',globs=['!.git']):
            p=['']+l.split(':',2)
            if len(p)<4 or '// indirect' in p[3]: continue
            for k,rx in EC:
                if rx.search(p[3]): hits.append([k[0],k[1],p[1],int(p[2]),p[3].strip()[:170],'vendor' if vend.search(p[1]) else 'test' if testy.search(p[1]) else 'own']); break
        r['embed_n']=dict(collections.Counter(f'{h[0]}|{h[1]}|{h[5]}' for h in hits)); seen=collections.Counter(); keep=[]
        for h in sorted(hits,key=lambda h:('own','vendor','test').index(h[5])):
            k=(h[0],h[1],h[5]); seen[k]+=1
            if seen[k]<=3: keep.append(h)
        r['embed']=keep[:16]
        if any(h[5]=='own' for h in hits):
            hl=[p for p in (l.split(':',2) for l in rg(HR,'-n','--max-count=6',globs=NV)) if len(p)==3 and not testy.search(p[0])]
            r['host_api']=[[p[0],p[2].strip()[:150]] for p in hl][::max(1,len(hl)//14)][:14]
            sc=[f for f in own if re.search(r'\.(lua|luau|py|rb|js|star|rhai|tcl|nut|as|wren|scm|groovy)$',f) and re.search(r'(^|/)(scripts?|scripting|plugins?|addons?|mods?|macros?|extensions?|examples?|runtime|rules|filters?|hooks?)(/|$)',f,re.I)]; r['scripts']=sc[::max(1,len(sc)//12)][:12]
            r['script_docs']=[f for f in own if re.search(r'\.(md|rst|txt|adoc|html|xml)$',f) and re.search(r'script|plugin|lua|macro|extend|embed|quickjs|javascript',f.rsplit('/',1)[-1],re.I)]; r['script_docs']=sorted(r['script_docs'],key=lambda f:(f.count('/'),len(f)))[:10]
            dl=[]
            if r['script_docs'][:3]:
                for f in r['script_docs'][:3]:
                    t=clean(cat(g,f,8000)); dl.append(f+': '+t[:450].replace('\n',' '))
            r['doc_heads']=dl
        return r
    except subprocess.TimeoutExpired: r['error']='timeout'; return r
    except Exception as e: r['error']=repr(e)[:200]; return r
    finally: r['secs']=round(time.time()-t0,1); shutil.rmtree(d,ignore_errors=True)
done=set()
if os.path.exists(OUT):
    for l in open(OUT):
        x=json.loads(l)
        if not x.get('error'): done.add(x['repo'].lower())
todo=[n for n in open(NAMES).read().split() if n.lower() not in done]; f=open(OUT,'a')
def job(n): return None if time.time()-START>MAXS else scan(n)
if __name__=='__main__':
    with ProcessPoolExecutor(NW) as p:
        for fu in as_completed([p.submit(job,n) for n in todo]):
            r=fu.result()
            if r: f.write(json.dumps(r,ensure_ascii=False)+'\n'); f.flush()
