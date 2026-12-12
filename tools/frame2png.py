#!/usr/bin/env python3
# FRAME.RAW + FRAME.PAL (+dump) to a PNG: frame2png.py DIR OUT.png [W H]
import sys
from PIL import Image
d = sys.argv[1]
w, h = (int(sys.argv[3]), int(sys.argv[4])) if len(sys.argv) > 4 else (320, 200)
raw = open(d + '/FRAME.RAW', 'rb').read()
pal = open(d + '/FRAME.PAL', 'rb').read()
im = Image.frombytes('P', (w, h), raw[:w * h])
im.putpalette(pal)
im.convert('RGB').resize((w * 2, h * 2), Image.NEAREST).save(sys.argv[2])
