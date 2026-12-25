#!/usr/bin/env python3
"""Pack the layer PNGs and the font into assets.bin for the knob.
usage: pack_assets.py <layers dir> <Fredoka.ttf> <assets.bin>   (needs Pillow and fonttools)

File: "PPA1", u32 count, then count entries of
  char name[24]; i16 x, y; u16 w, h; u32 offset, size      (little endian)
A picture is w*h RGB565 pixels followed by w*h alpha bytes. x, y is its top left
corner measured from the middle of the drawing. Names look like "cat/eyes".
A font is: u16 glyphs, u16 size, glyphs * {u32 code; i16 advance*16; i8 left, top; u8 w, h; u16 0; u32 offset}, alpha bytes.
"""
import glob, os, struct, sys
from PIL import Image, ImageFont
from fontTools.ttLib import TTFont

layers, ttf, out = sys.argv[1:]
entries = []
for f in sorted(glob.glob(os.path.join(layers, '*.png'))):
    name = os.path.basename(f)[:-4].replace('props__', '').replace('__', '/')
    im = Image.open(f).convert('RGBA')
    box = im.getchannel('A').getbbox()
    if not box:
        sys.exit(f'{name} is empty')
    im = im.crop(box)
    r, g, b, a = (c.tobytes() for c in im.split())
    px = b''.join(struct.pack('<H', (r[i] >> 3) << 11 | (g[i] >> 2) << 5 | b[i] >> 3) for i in range(len(r)))
    entries.append((name, box[0] - 200, box[1] - 200, im.width, im.height, px + a))

have = set(TTFont(ttf).getBestCmap())
base = [c for c in [*range(32, 127), *range(160, 256), 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x20AC] if c in have]
more = base + [c for c in range(256, 384) if c in have]
for name, size, weight, codes in [('m24', 24, 500, more), ('m28', 28, 500, more), ('b28', 28, 600, more), ('b34', 34, 600, more),
                                  ('b40', 40, 600, more), ('b50', 50, 600, base), ('b62', 62, 600, base)]:
    font = ImageFont.truetype(ttf, size)
    axes = [a['name'] for a in font.get_variation_axes()]
    font.set_variation_by_axes([weight if b'eight' in n else 100 for n in axes])
    table, data = b'', b''
    for c in sorted(codes):
        mask, (ox, oy) = font.getmask2(chr(c), 'L', anchor='ls')
        w, h = mask.size
        table += struct.pack('<IhbbBBHI', c, round(font.getlength(chr(c)) * 16), ox, oy, w, h, 0, len(data))
        data += bytes(mask)
    entries.append((name, 0, 0, 0, 0, struct.pack('<HH', len(codes), size) + table + data))

pos, head, body = 8 + 40 * len(entries), b'PPA1' + struct.pack('<I', len(entries)), b''
for name, x, y, w, h, d in entries:
    d += b'\0' * (-len(d) % 4)
    head += struct.pack('<24shhHHII', name.encode(), x, y, w, h, pos, len(d))
    body += d
    pos += len(d)
open(out, 'wb').write(head + body)
sizes = {}
for e in entries:
    k = e[0].split('/')[0] if '/' in e[0] else 'shared'
    sizes[k] = sizes.get(k, 0) + len(e[5])
print(len(entries), 'entries,', pos, 'bytes', sizes)
