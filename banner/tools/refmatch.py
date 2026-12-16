"""Shared helpers: reference frames (un-stretched 16:9 -> 4:3) and similarity scores."""
import numpy as np
from PIL import Image, ImageFilter

REF = '/tmp/turok_banner_ref/frames/f_%05d.png'
T0, DT = 34.000633, 1001 / 30000.0
ANCHOR = 35.302          # engine zoom stage 0 = reference f_0040 (handoff §2.4)


def ref_time(i):
    return T0 + (i - 1) * DT


def ref_image(i, w=320, h=240):
    """The reference is the full 4:3 frame stretched to 16:9 (fit: sx 0.75, sy 0.5625, offset 0)."""
    return np.array(Image.open(REF % i).convert('RGB').resize((w, h), Image.BILINEAR))


def _prep(a, blur=1.0):
    im = Image.fromarray(a).convert('L')
    if blur:
        im = im.filter(ImageFilter.GaussianBlur(blur))
    x = np.array(im, float)
    return (x - x.mean()) / (x.std() + 1e-6)


def ncc(a, b, blur=1.0):
    """Normalized cross-correlation of blurred luma, -1..1 (1 = identical structure)."""
    return float((_prep(a, blur) * _prep(b, blur)).mean())


def mad(a, b):
    return float(np.abs(a.astype(float) - b.astype(float)).mean())
