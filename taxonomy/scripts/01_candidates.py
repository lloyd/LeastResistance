"""Union of candidate repos from star rankings, package managers and awesome lists. Usage: python3 -I 01_candidates.py WORK OUT"""
import csv,glob,os,re,sys,json,collections
W,OUT=sys.argv[1:3]
rx=re.compile(r'github\.com[/:]([A-Za-z0-9][\w-]*)/([\w.-]+)')
bad={'sponsors','topics','orgs','features','apps','marketplace','user-attachments','search','settings','about','collections'}
src=collections.defaultdict(set)
def add(o,r,s):
    r=re.sub(r'\.git$','',r).rstrip('.')
    if o.lower() in bad or not r: return
    src[(o+'/'+r).lower()].add(s)
for f in glob.glob(W+'/hist/*.csv')+[W+'/rank.csv']:
    for x in csv.DictReader(open(f,encoding='utf8',errors='replace')):
        m=rx.search(x.get('repo_url') or '')
        if m: add(*m.groups(),'ranking')
tag={'Homebrew_homebrew-core':'brew_formula','Homebrew_homebrew-cask':'brew_cask','ScoopInstaller_Main':'scoop','ScoopInstaller_Extras':'scoop'}
for d in sorted(os.listdir(W+'/lists')):
    t=tag.get(d,'list')
    for root,ds,fs in os.walk(f'{W}/lists/{d}'):
        if '.git' in ds: ds.remove('.git')
        for fn in fs:
            if os.path.islink(os.path.join(root,fn)): continue
            if not fn.endswith(('.md','.rb','.json','.yml','.yaml','.rst')): continue
            txt=open(os.path.join(root,fn),encoding='utf8',errors='replace').read()
            if t!='list':
                # package files: keep the project's own repo (homepage/url), not every link
                txt='\n'.join(l for l in txt.splitlines() if re.search(r'homepage|url|head',l))
                for m in list({(a.lower(),b.lower()):(a,b) for a,b in rx.findall(txt)}.values())[:3]: add(*m,t)
            else:
                for a,b in rx.findall(txt): add(a,b,t)
json.dump({k:sorted(v) for k,v in sorted(src.items())},open(OUT,'w'))
print(len(src),collections.Counter(s for v in src.values() for s in v))
