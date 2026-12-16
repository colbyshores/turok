"""Pass 1 deliverable images: one labelled side-by-side per beat (reference | engine | banner) at 2x."""
import os, sys
import numpy as np
from PIL import Image, ImageDraw
import compare

BEATS = [('start', 45), ('mid push', 55), ('logo oversized', 66), ('final pose', 110)]


def label(img, lines):
    im = Image.fromarray(img).resize((img.shape[1] * 2, img.shape[0] * 2), Image.NEAREST)
    pad = Image.new('RGB', (im.width, im.height + 46), (24, 24, 24))
    pad.paste(im, (0, 46))
    d = ImageDraw.Draw(pad)
    for i, l in enumerate(lines):
        d.text((8, 4 + 14 * i), l, fill=(235, 235, 235))
    return pad


def main(cgfx, out_dir, tag):
    os.makedirs(out_dir, exist_ok=True)
    rows = []
    for name, i in BEATS:
        img, sc = compare.run(cgfx, [i])
        s = sc[0]
        lines = ['%s: reference f_%04d (video %.3f s)  |  engine scene at the same game time (N64 near/far + fog)  |  banner %s at t = %.3f s (HOME camera, oval = mask model)' % (
                     name, i, compare.rm.ref_time(i), tag, s['t_banner']),
                 'banner vs reference (centre 4:3): NCC %.3f (structure, 1 = identical), MAD %.1f/255 (incl. capture tone);  banner vs engine NCC %.3f' % (
                     s['ncc'], s['mad'], s['ncc_engine'])]
        p = label(img, lines)
        fn = os.path.join(out_dir, '%d_%s.png' % (len(rows) + 1, name.replace(' ', '_')))
        p.save(fn)
        rows.append((name, i, s, fn))
        print(fn, 'ncc %.3f mad %.1f engine-ncc %.3f' % (s['ncc'], s['mad'], s['ncc_engine']))
    return rows


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else '')
