"""Offline caption matrices: controlled white, black and coloured backgrounds.
Outputs real DirectWrite glyphs via YDesk's lab and a labelled comparison sheet.
"""
import argparse
import json
import subprocess
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

parser = argparse.ArgumentParser()
parser.add_argument('--exe', type=Path, required=True)
parser.add_argument('--output', type=Path, required=True)
args = parser.parse_args()
out = args.output.resolve()
out.mkdir(parents=True, exist_ok=True)
rows, metrics = [], []
font = ImageFont.truetype('C:/Windows/Fonts/segoeui.ttf', 17)
for scale in (1, 1.5, 2):
    for bg in ('white', 'dark', 'colours'):
        case = out / f'{bg}-{scale}'
        case.mkdir(exist_ok=True)
        W, H = int(480*scale), int(180*scale)
        picture = Image.new('RGB', (W,H), 'white' if bg=='white' else '#101622')
        if bg=='colours':
            draw = ImageDraw.Draw(picture)
            colours=['#ffb52e','#40dcea','#eb357e','#e7f1f9','#222c73','#44af65']
            step=int(16*scale)
            for x in range(0,W,step): draw.rectangle((x,0,x+step-1,H),fill=colours[(x//step)%len(colours)])
        path=case/'background.png'
        picture.save(path)
        rect=[(W-240*scale)/2,(H-32*scale)/2,240*scale,32*scale,16*scale]
        command=[str(args.exe.resolve()),'--material-lab','--caption-shot',str(path),
                 '--rect',','.join(map(str,rect)),'--scale',str(scale),
                 '--caption-text','设置 Settings · 应用 Apps','--export',str(case)]
        result=subprocess.run(command,timeout=60,check=False)
        if result.returncode: raise RuntimeError(f'{case.name}: renderer exit {result.returncode}')
        report=json.loads((case/'caption-metrics.json').read_text())
        metrics.append({'case':case.name,**report})
        # Each tile shows the exact output pixels; no resampling or enhancement.
        # All DPI rows share a 520x100 tile, preserving the 1:1 pixel scale.
        line=Image.new('RGB',(1740,145),'#e8e9eb')
        draw=ImageDraw.Draw(line)
        draw.text((12,12),f'{bg} / {int(scale*100)}%',fill='#17191d',font=font)
        for col,name in enumerate(('studio-reference','studio-caption','field')):
            image=Image.open(case/(name+'-text.png')).convert('RGB')
            bounds=(int(rect[0])-8,int(rect[1])-8,int(rect[0]+rect[2])+8,int(rect[1]+rect[3])+8)
            tile=image.crop(bounds)
            px=190+col*515
            line.paste(tile,(px,37))
            c=report['cases'][col]
            draw.text((px,12),name,fill='#17191d',font=font)
            draw.text((px,118),f"min ink contrast {c['nominalContrastMin']:.2f}:1",fill='#303640',font=font)
        rows.append(line)
        print(case.name+': rendered',flush=True)
sheet=Image.new('RGB',(1740,145*len(rows)),'white')
for i,row in enumerate(rows):sheet.paste(row,(0,i*145))
sheet.save(out/'caption-comparison.png')
(out/'summary.json').write_text(json.dumps(metrics,indent=2,ensure_ascii=False),encoding='utf-8')
