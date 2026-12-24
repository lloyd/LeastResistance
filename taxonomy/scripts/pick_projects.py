"""Between 03 and 04: choose the popular frame, put it in a random order that never changes, and list what to scan.
Usage: python3 pick_projects.py META.jsonl EMBEDDERS.json OUTDIR [FIRST]
Writes frame.txt (5,000 stars or more), embedders.txt (1,000 or more with an engine call) and todo.txt for 04. FIRST is how much of the frame to scan."""
import hashlib,json,sys
META,EMB,OUT=sys.argv[1:4]; FIRST=int(sys.argv[4]) if len(sys.argv)>4 else 5000
emb={n.lower() for n in json.load(open(EMB))}; rows={}
for l in open(META):
    x=json.loads(l)
    if not x.get('missing'): rows[x['full_name'].lower()]=x
ok=lambda x:not(x['archived'] or x['fork'] or x['language'] in (None,'Markdown','TeX','HTML','CSS','Jupyter Notebook'))
order=lambda n:hashlib.md5(('lr'+n).encode()).hexdigest()  # the first N names are then a random sample for any N
frame=sorted([x['full_name'] for x in rows.values() if ok(x) and x['stars']>=5000],key=order)
hosts=[x['full_name'] for k,x in rows.items() if k in emb and ok(x) and x['stars']>=1000]
for name,names in (('frame',frame),('embedders',hosts),('todo',list(dict.fromkeys(hosts+frame[:FIRST])))): open(f'{OUT}/{name}.txt','w').write('\n'.join(names)+'\n')
print('frame',len(frame),'embedders',len(hosts))
