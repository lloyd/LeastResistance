"""Find repos that call an embedding API: GitHub code search + crates.io reverse dependencies.
Usage: python3 -I 03_discover_embedders.py OUT.jsonl  (resumable)"""
import json,subprocess,sys,time,os,urllib.request
OUT=sys.argv[1]
Q=[ # (language embedded, engine, query)
('lua','lua-c','luaL_newstate language:C NOT path:lauxlib.c'),('lua','lua-c','luaL_newstate language:C++'),('lua','lua-c','lua_newstate language:C++'),
('lua','sol2','"sol::state" language:C++'),('lua','luajit','luaL_openlibs luajit.h'),('lua','lua-rs','"Lua::new()" language:Rust'),
('lua','gopher-lua','"github.com/yuin/gopher-lua" filename:go.mod'),('lua','golua','"lua.NewState()" language:Go'),('lua','luaj','"JsePlatform.standardGlobals" language:Java'),
('lua','moonsharp','MoonSharp language:C#'),('lua','nlua','NLua filename:csproj'),('lua','luau','luau_load language:C++'),('lua','lupa','"from lupa import" language:Python'),
('lua','fengari-wasmoon','wasmoon filename:package.json'),('lua','fengari-wasmoon','fengari filename:package.json'),('lua','lua-objc','luaL_newstate language:Objective-C'),('lua','lua-swift','luaL_newstate language:Swift'),('lua','luerl','luerl filename:mix.exs'),
('python','cpython','Py_Initialize language:C'),('python','cpython','Py_Initialize language:C++'),('python','cpython','Py_InitializeFromConfig'),('python','pybind11-embed','"pybind11/embed.h"'),
('python','pyo3-embed','prepare_freethreaded_python language:Rust'),('python','pyo3-embed','"Python::with_gil" auto-initialize filename:Cargo.toml'),('python','pyodide','pyodide filename:package.json'),('python','rustpython','rustpython-vm filename:Cargo.toml'),
('python','micropython','mp_embed_init'),('python','jython','"PythonInterpreter" language:Java'),('python','ironpython','"Python.CreateEngine" language:C#'),('python','pythonnet','"PythonEngine.Initialize" language:C#'),('python','monty','pydantic-monty'),
('ruby','mri','ruby_init language:C'),('ruby','mri','ruby_init language:C++'),('ruby','mruby','mrb_open language:C'),('ruby','mruby','mrb_open language:C++'),('ruby','jruby','ScriptingContainer language:Java'),('ruby','magnus-embed','"magnus::embed::init"'),('ruby','artichoke','artichoke filename:Cargo.toml'),
('javascript','quickjs','JS_NewRuntime language:C'),('javascript','quickjs','JS_NewRuntime language:C++'),('javascript','quickjs','rquickjs filename:Cargo.toml'),('javascript','quickjs','quickjs-emscripten filename:package.json'),
('javascript','v8','"v8::Isolate::New" language:C++'),('javascript','v8','"v8::Isolate::Create" language:C++'),('javascript','deno_core','deno_core filename:Cargo.toml'),('javascript','boa','boa_engine filename:Cargo.toml'),('javascript','v8','v8go filename:go.mod'),
('javascript','jsc','JSGlobalContextCreate'),('javascript','jsc','"JSContext()" language:Swift'),('javascript','duktape','duk_create_heap_default'),('javascript','duktape','duk_create_heap language:C++'),('javascript','goja','"github.com/dop251/goja" filename:go.mod'),('javascript','otto','"github.com/robertkrimen/otto" filename:go.mod'),
('javascript','isolated-vm','isolated-vm filename:package.json'),('javascript','node-vm','vm2 filename:package.json'),('javascript','rhino','"org.mozilla.javascript.Context" language:Java'),('javascript','graal','"org.graalvm.polyglot.Context" language:Java'),('javascript','nashorn','getEngineByName language:Java'),('javascript','jint','Jint filename:csproj'),('javascript','clearscript','ClearScript filename:csproj'),('javascript','hermes','makeHermesRuntime language:C++'),('javascript','qjsengine','"QJSEngine" language:C++'),
('other:starlark','starlark-go','"go.starlark.net" filename:go.mod'),('other:starlark','starlark-rust','starlark filename:Cargo.toml'),('other:tcl','tcl','Tcl_CreateInterp'),('other:perl','perl','perl_alloc perl_construct'),('other:scheme','guile','scm_init_guile'),('other:scheme','guile','scm_boot_guile'),
('other:angelscript','angelscript','asCreateScriptEngine language:C++'),('other:squirrel','squirrel','sq_open language:C++'),('other:wren','wren','wrenNewVM'),('other:janet','janet','janet_init language:C'),('other:groovy','groovy','GroovyShell language:Java'),('other:csharp','roslyn','"CSharpScript.EvaluateAsync" language:C#'),('other:go','yaegi','"github.com/traefik/yaegi" filename:go.mod'),('other:tengo','tengo','"github.com/d5/tengo" filename:go.mod'),('other:expr','expr-lang','"github.com/expr-lang/expr" filename:go.mod'),('other:cel','cel','"github.com/google/cel-go" filename:go.mod'),
]
CR=[('lua','mlua'),('lua','rlua'),('other:rhai','rhai'),('python','rustpython-vm'),('python','pyo3'),('javascript','rquickjs'),('javascript','deno_core'),('javascript','v8'),('javascript','boa_engine'),('other:starlark','starlark'),('lua','piccolo'),('ruby','magnus'),('other:koto','koto'),('other:rune','rune')]
done=set()
if os.path.exists(OUT):
    for l in open(OUT):
        x=json.loads(l)
        if x.get('end'): done.add(x['key'])
f=open(OUT,'a')
def w(x): f.write(json.dumps(x)+'\n'); f.flush()
for lang,crate in CR:
    k='crate:'+crate
    if k in done: continue
    for pg in range(1,11):
        try: d=json.load(urllib.request.urlopen(urllib.request.Request(f'https://crates.io/api/v1/crates/{crate}/reverse_dependencies?per_page=100&page={pg}',headers={'User-Agent':'taxonomy-research'}),timeout=30))
        except Exception as e: w({'err':str(e),'key':k}); break
        names=[v['crate'] for v in d['versions']]
        for v in d['versions']:
            if v.get('repository'): w({'key':k,'lang':lang,'engine':crate,'repo_url':v['repository'],'crate':v['crate']})
        if len(names)<100: break
        time.sleep(1.1)
    w({'key':k,'end':1})
for lang,eng,q in Q:
    if q in done: continue
    for pg in range(1,6):
        for t in range(5):
            p=subprocess.run(['gh','api','-X','GET','search/code','-f','q='+q,'-f','per_page=100','-f',f'page={pg}','--jq','{t:.total_count,i:[.items[]|[.repository.full_name,.path,.repository.fork]]}'],capture_output=True,text=True)
            if p.returncode==0: break
            time.sleep(15*(t+1))
        else:
            w({'err':p.stderr[:200],'key':q}); break
        d=json.loads(p.stdout)
        for r,path,fork in d['i']: w({'key':q,'lang':lang,'engine':eng,'repo':r,'path':path,'fork':fork})
        time.sleep(6.3)
        if len(d['i'])<100: break
    w({'key':q,'end':1,'total':d['t']})
