"""Make labelled evidence sheets from unmodified native/reference PNG pixels."""
import argparse
import json
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

p = argparse.ArgumentParser()
p.add_argument('--evidence', type=Path, required=True)
args = p.parse_args()
root = args.evidence.resolve()
font = ImageFont.truetype('C:/Windows/Fonts/segoeui.ttf', 18)
small = ImageFont.truetype('C:/Windows/Fonts/segoeui.ttf', 15)

# Crops retain physical pixels, without resizing, correction or enhancement.
sheet = Image.new('RGB', (830, 405), '#e8e9eb')
d = ImageDraw.Draw(sheet)
d.text((20, 14), 'Studio defaults at caption size', fill='#17191d', font=font)
d.text((425, 14), 'Size-aware caption candidate', fill='#17191d', font=font)
for row, bg in enumerate(('white', 'dark', 'colours')):
    case = root / 'captions-final' / f'{bg}-1.5'
    spec = json.loads((case / 'caption-metrics.json').read_text())
    x, y, w, h, _ = spec['rectPx']
    top = 50 + row * 105
    d.text((20, top), f'{bg} / 150% DPI', fill='#303640', font=small)
    for col, name in enumerate(('studio-reference', 'studio-caption')):
        im = Image.open(case / f'{name}-text.png').convert('RGB')
        tile = im.crop((int(x)-8, int(y)-8, int(x+w)+8, int(y+h)+8))
        sheet.paste(tile, (20 + col*405, top + 24))
d.text((20, 374), 'Lab pixels; no frost, veil or halo. Live desktop and human review pending.', fill='#303640', font=small)
sheet.save(root / 'caption-preview.png')

spec = json.loads((root / 'reference/dock/case.json').read_text())
x, y, w, h, _ = spec['rect']
bounds = (int(x)-12, int(y)-20, int(x+w)+12, int(y+h)+20)
sheet = Image.new('RGB', (1264, 585), '#e8e9eb')
d = ImageDraw.Draw(sheet)
for row, (label, path) in enumerate((
        ('Upstream WebGL reference', root / 'reference/dock/reference.png'),
        ('Previous Studio port', root / 'baseline-final/dock/studio.png'),
        ('Refined native candidate', root / 'candidate-final/dock/studio.png'))):
    top = 12 + row*185
    d.text((20, top), label, fill='#17191d', font=font)
    sheet.paste(Image.open(path).convert('RGB').crop(bounds), (20, top+29))
d.text((20, 566), 'Same coordinates, 1:1 pixels; controlled striped backdrop, no icons.', fill='#303640', font=small)
sheet.save(root / 'dock-preview.png')
print(root / 'caption-preview.png')
print(root / 'dock-preview.png')
