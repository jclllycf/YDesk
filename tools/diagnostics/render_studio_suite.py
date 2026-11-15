"""Render the local reference cases with an existing YDesk material-lab exe."""
import argparse
import json
import subprocess
from pathlib import Path

p = argparse.ArgumentParser()
p.add_argument('--exe', type=Path, required=True)
p.add_argument('--suite', type=Path, required=True)
p.add_argument('--output', type=Path, required=True)
args = p.parse_args()
for case_file in sorted(args.suite.glob('*/case.json')):
    case = json.loads(case_file.read_text(encoding='utf-8'))
    out = (args.output / case['name']).resolve()
    out.mkdir(parents=True, exist_ok=True)
    preset = out / 'preset.json'
    preset.write_text(json.dumps({'version':'1.0.0','controls':case['controls']}), encoding='utf-8')
    command = [str(args.exe.resolve()), '--material-lab', '--glass-shot',
               str((case_file.parent / 'background.png').resolve()), '--rect',
               ','.join(map(str, case['rect'])), '--scale', str(case['scale']),
               '--preset', str(preset), '--export', str(out)]
    result = subprocess.run(command, timeout=60, check=False)
    if result.returncode or not (out/'studio.png').is_file():
        raise RuntimeError(f"{case['name']}: renderer exit {result.returncode}")
    log = (out/'lab.log').read_text(encoding='utf-8-sig')
    if 'studio asked, studio drawn' not in log or 'FAILED' in log:
        raise RuntimeError(f"{case['name']}: did not confirm Studio rendered; see {out/'lab.log'}")
    print(case['name'] + ': rendered', flush=True)
