"""Serial A/B/A/B/A/B/A lab redraw timings; does not start the desktop product."""
import argparse
import hashlib
import json
import re
import subprocess
from pathlib import Path
from statistics import median

p = argparse.ArgumentParser()
p.add_argument('--baseline', type=Path, required=True)
p.add_argument('--candidate', type=Path, required=True)
p.add_argument('--case', type=Path, required=True)
p.add_argument('--output', type=Path, required=True)
args = p.parse_args()
spec = json.loads(args.case.read_text())
out = args.output.resolve()
out.mkdir(parents=True, exist_ok=True)
results = []
for i, kind in enumerate(('baseline', 'candidate', 'baseline', 'candidate', 'baseline', 'candidate', 'baseline')):
    exe = getattr(args, kind).resolve()
    dest = out / f'{i+1}-{kind}'
    dest.mkdir(exist_ok=True)
    preset = dest / 'preset.json'
    preset.write_text(json.dumps({'version':'1.0.0','controls':spec['controls']}))
    subprocess.run([str(exe), '--material-lab', '--glass-shot', str((args.case.parent/'background.png').resolve()),
                    '--rect', ','.join(map(str,spec['rect'])), '--scale', str(spec['scale']),
                    '--preset', str(preset), '--export', str(dest)], check=True, timeout=60)
    log = (dest/'lab.log').read_text(encoding='utf-8-sig')
    m = re.search(r'studio asked, studio drawn, studio.png written; redraw mean ([\d.]+) ms, p95 ([\d.]+) ms', log)
    if not m or 'FAILED' in log: raise RuntimeError(f'Invalid timing run: {dest}')
    results.append({'run':i+1, 'kind':kind, 'mean_ms':float(m[1]), 'p95_ms':float(m[2])})
report = {'measurement':'70 sequential redraws, discard first 10; CPU and GPU submission plus GPU readback wait, not isolated GPU time or desktop frame time.',
          'case':str(args.case.resolve()), 'runs':results,
          'hashes':{k:hashlib.sha256(getattr(args,k).read_bytes()).hexdigest() for k in ('baseline','candidate')},
          'summary':{k:{'median_run_mean_ms':median(r['mean_ms'] for r in results if r['kind']==k),
                        'median_run_p95_ms':median(r['p95_ms'] for r in results if r['kind']==k)} for k in ('baseline','candidate')}}
(out/'timing.json').write_text(json.dumps(report,indent=2))
print(json.dumps(report['summary'],indent=2))
