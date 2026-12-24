"""Rebuild every generated file in taxonomy/ from the labels, with no model and no network: python3 taxonomy/scripts/build.py
Steps 01 to 06 collected the projects and asked the model; this runs 08 (agreement), 09 (one row per project) and 10 (trees and task mix)."""
import gzip,json,pathlib,subprocess,sys,tempfile
T=pathlib.Path(__file__).resolve().parent.parent
# 5,833: the first projects of the hash-ordered frame, all of them scanned, so they are a random sample of it. 3,000: how many the model judged for reach.
SCANNED,JUDGED='5833','3000'
with tempfile.TemporaryDirectory() as d:
    d=pathlib.Path(d); lab=d/'labels'; lab.mkdir(); p=d/'projects.jsonl'; p.write_bytes(gzip.decompress((T/'data/projects.jsonl.gz').read_bytes()))
    for m in('script','xplat'): (lab/f'{m}.jsonl').write_bytes(gzip.decompress((T/f'labels/{m}.jsonl.gz').read_bytes()))
    run=lambda s,*a: subprocess.run([sys.executable,T/'scripts'/s,*map(str,a)],check=True,stdout=subprocess.DEVNULL)
    run('09_publish.py',p,p,lab,T); run('10_trees.py',lab,p,p,T/'data/frame.txt',SCANNED,JUDGED,T)
    run('08_taxonomy.py',lab,p,T/'checks',d/'all.json'); r=json.loads((d/'all.json').read_text())
    (T/'checks/agreement.json').write_text(json.dumps({'blind_sample':r['agreement_fresh'],'trial_sample':r['agreement_pilot']},indent=1)+'\n')
