"""Render a built HOME Menu banner from its CGFX BYTES (or a .bnr) through the HOME camera.

This reads the artifact itself -- bones, billboard modes, meshes, vertex streams (with their scales and
the shape position offset), materials (render layer, depth flags, alpha test, blend factors, TEV stage
0..5), PICA-tiled RGB565/RGBA4/RGBA8 textures, sampler wrap modes and the CANM Transform curves -- so it
checks what pycgfx actually wrote, not the glTF it was given.

What it CAN show: composition, timing, draw order and depth, texture/uv/vertex-colour decoding, which
curve values the bones take at each frame, near/far clipping by the HOME camera, and how the picture
would change under each MODEL of the two HOME behaviours nobody has measured:
  --billboard keep-y | upright | none   how YAxial (5) treats a bone's own rotation
                                         keep-y: the bone's world Y axis is kept, Z faces the camera
                                         (pitch survives); upright: world up (pitch discarded)
  --turn DEG                             the HOME Menu's own turn of the model about the vertical axis
What it CANNOT show: what the real HOME Menu does for those two, the real oval mask, fragment lighting
(lit materials are drawn as texture x vertex colour), stereo, and the console's exact filtering.

    python3 cgfx_render.py <file.cgfx|.bnr> --frames 0,20,39,60 --out prefix [--turn 0] [--billboard keep-y]
"""
import argparse, math, os, struct, sys
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import raster

CAM_C = np.array([0.0, 1.0, 44.786])
NEAR, FAR, VFOV, ASPECT = 26.5, 1000.0, math.radians(30), 400 / 240.0


def lz11_decompress(src):
    assert src[0] == 0x11
    size = src[1] | src[2] << 8 | src[3] << 16
    pos = 4
    if size == 0:
        size = struct.unpack_from('<I', src, 4)[0]; pos = 8
    out = bytearray()
    while len(out) < size:
        flags = src[pos]; pos += 1
        for bit in range(8):
            if len(out) >= size:
                break
            if flags & (0x80 >> bit):
                b0 = src[pos]; ind = b0 >> 4
                if ind == 0:
                    b1, b2 = src[pos + 1], src[pos + 2]
                    ln = ((b0 & 0xF) << 4 | b1 >> 4) + 0x11; disp = ((b1 & 0xF) << 8 | b2) + 1; pos += 3
                elif ind == 1:
                    b1, b2, b3 = src[pos + 1], src[pos + 2], src[pos + 3]
                    ln = ((b0 & 0xF) << 12 | b1 << 4 | b2 >> 4) + 0x111; disp = ((b2 & 0xF) << 8 | b3) + 1; pos += 4
                else:
                    b1 = src[pos + 1]
                    ln = ind + 1; disp = ((b0 & 0xF) << 8 | b1) + 1; pos += 2
                for _ in range(ln):
                    out.append(out[-disp])
            else:
                out.append(src[pos]); pos += 1
    return bytes(out)


class Reader:
    def __init__(self, data):
        if data[:4] == b'CBMD':
            off = struct.unpack_from('<I', data, 8)[0]
            data = lz11_decompress(data[off:])
        assert data[:4] == b'CGFX', data[:4]
        self.d = data

    u32 = lambda s, o: struct.unpack_from('<I', s.d, o)[0]
    i32 = lambda s, o: struct.unpack_from('<i', s.d, o)[0]
    f32 = lambda s, o: struct.unpack_from('<f', s.d, o)[0]

    def rel(self, o):
        v = self.i32(o)
        return o + v if v else 0

    def cstr(self, o):
        return self.d[o:self.d.index(b'\0', o)].decode('latin1') if o else None

    def dict_entries(self, o):
        n, p = self.u32(o), self.rel(o + 4)
        if not p:
            return []
        assert self.d[p:p + 4] == b'DICT'
        return [(self.cstr(self.rel(p + 0x1c + i * 16 + 8)), self.rel(p + 0x1c + i * 16 + 12)) for i in range(n)]

    def list_ptrs(self, o):
        n, p = self.u32(o), self.rel(o + 4)
        return [self.rel(p + 4 * i) for i in range(n)]


SWZ = [0x00, 0x01, 0x04, 0x05, 0x10, 0x11, 0x14, 0x15, 0x02, 0x03, 0x06, 0x07, 0x12, 0x13, 0x16, 0x17,
       0x08, 0x09, 0x0C, 0x0D, 0x18, 0x19, 0x1C, 0x1D, 0x0A, 0x0B, 0x0E, 0x0F, 0x1A, 0x1B, 0x1E, 0x1F,
       0x20, 0x21, 0x24, 0x25, 0x30, 0x31, 0x34, 0x35, 0x22, 0x23, 0x26, 0x27, 0x32, 0x33, 0x36, 0x37,
       0x28, 0x29, 0x2C, 0x2D, 0x38, 0x39, 0x3C, 0x3D, 0x2A, 0x2B, 0x2E, 0x2F, 0x3A, 0x3B, 0x3E, 0x3F]


def decode_texture(raw, w, h, fmt):
    bpp = {0: 4, 1: 3, 2: 2, 3: 2, 4: 2}[fmt]
    img = np.zeros((h, w, 4))
    i = 0
    for ty in range(h // 8):
        for tx in range(w // 8):
            tile = raw[i:i + 64 * bpp]; i += 64 * bpp
            for y in range(8):
                for x in range(8):
                    p = tile[SWZ[y * 8 + x] * bpp:(SWZ[y * 8 + x] + 1) * bpp]
                    if fmt == 3:      # RGB565
                        v = p[0] | p[1] << 8
                        c = ((v >> 11) * 255 / 31, (v >> 5 & 63) * 255 / 63, (v & 31) * 255 / 31, 255)
                    elif fmt == 4:    # RGBA4
                        v = p[0] | p[1] << 8
                        c = ((v >> 12) * 17, (v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17)
                    elif fmt == 0:    # RGBA8 (stored ABGR)
                        c = (p[3], p[2], p[1], p[0])
                    else:
                        c = (p[2], p[1], p[0], 255)
                    img[ty * 8 + y, tx * 8 + x] = c
    return img[::-1] / 255.0          # stored bottom-up (pycgfx flips on write): back to image orientation


def parse(path):
    R = Reader(open(path, 'rb').read())
    textures = {}
    for name, to in R.dict_entries(0x14 + 8 + 1 * 8):
        if R.u32(to) != 0x20000011:
            continue
        h, w, fmt = R.u32(to + 0x18), R.u32(to + 0x1C), R.u32(to + 0x34)
        img = R.rel(to + 0x38)
        n, p = R.u32(img + 8), R.rel(img + 0xC)
        textures[name] = decode_texture(R.d[p:p + n], w, h, fmt)
    (mname, mdl), = R.dict_entries(0x14 + 8)
    base = mdl + 0xB4
    sk = R.rel(mdl + 0xE0)
    bones = []
    for i, (bn, bo) in enumerate(R.dict_entries(sk + 0x18)):
        bones.append(dict(name=bn, parent=R.i32(bo + 0xC), scale=struct.unpack_from('<3f', R.d, bo + 0x20),
                          rot=struct.unpack_from('<3f', R.d, bo + 0x2C), pos=struct.unpack_from('<3f', R.d, bo + 0x38),
                          billboard=R.u32(bo + 0xD4)))
    mats = []
    for mn, mo in R.dict_entries(base + 8):
        fs = R.rel(mo + 0x288)
        tev = []
        for s in range(6):
            o = fs + 0x2C + s * 28
            tev.append(dict(src_rgb=struct.unpack_from('<h', R.d, o + 4)[0], src_a=struct.unpack_from('<h', R.d, o + 6)[0],
                            op=R.u32(o + 12), comb_rgb=struct.unpack_from('<h', R.d, o + 16)[0],
                            comb_a=struct.unpack_from('<h', R.d, o + 18)[0], const=R.d[o + 20:o + 24]))
        at = R.u32(fs + 0x2C + 6 * 28)
        blend = R.u32(mo + 0x12C + 28)
        ti = R.rel(mo + 0x274)
        tex, wrap = None, ('clamp', 'clamp')
        if ti:
            ref = R.rel(ti + 8)
            tex = R.cstr(R.rel(ref + 0x18))
            head = R.u32(ti + 0x10 + 2 * 8 + 4)
            wm = {0: 'clamp', 1: 'clamp', 2: 'wrap', 3: 'mirror'}
            wrap = (wm[(head >> 12) & 3], wm[(head >> 8) & 3])
        mats.append(dict(name=mn, flags=R.u32(mo + 0x18), layer=R.u32(mo + 0x20), depth=R.u32(mo + 0x118),
                         blend_src=(blend >> 16) & 0xF, blend_dst=(blend >> 20) & 0xF,
                         atest=dict(on=at & 1, func=(at >> 4) & 7, ref=(at >> 8) & 0xFF), tev=tev, tex=tex, wrap=wrap,
                         cull=R.u32(mo + 0x108)))
    shapes = R.list_ptrs(base + 0x10)
    meshes = []
    for mo in R.list_ptrs(base):
        so = shapes[R.u32(mo + 0x18)]
        off = np.array(struct.unpack_from('<3f', R.d, so + 0x20))
        ps = R.rel(R.rel(so + 0x30))
        bone = R.u32(R.rel(ps + 4)) if R.u32(ps) else 0
        streams = {}
        for j in range(R.u32(so + 0x38)):
            va = R.rel(R.rel(so + 0x3C) + 4 * j)
            if R.u32(va) != 0x40000001:
                continue
            usage = R.u32(va + 4)
            n, p = R.u32(va + 0x14), R.rel(va + 0x18)
            fmt, comps, scale = R.u32(va + 0x24), R.u32(va + 0x28), R.f32(va + 0x2C)
            dt = {0x1406: '<f4', 0x1400: 'i1', 0x1401: 'u1', 0x1402: '<i2', 0x1403: '<u2'}[fmt]
            arr = np.frombuffer(R.d[p:p + n], dt).astype(np.float64).reshape(-1, comps) * scale
            streams[usage] = arr
        prim = R.list_ptrs(ps + 0xC)[0]
        idx = []
        for io in R.list_ptrs(prim):
            fmt = R.u32(io)
            n, p = R.u32(io + 8), R.rel(io + 0xC)
            idx.append(np.frombuffer(R.d[p:p + n], '<u2' if fmt == 0x1403 else 'u1').astype(np.int64))
        pos = streams[0] + off
        meshes.append(dict(name=R.cstr(R.rel(mo + 0xC)), mat=R.u32(mo + 0x1C), bone=bone, pos=pos,
                           uv=streams.get(4), col=streams.get(3), idx=np.concatenate(idx).reshape(-1, 3)))
    anims = {}
    for an, ao in R.dict_entries(0x14 + 8 + 9 * 8):
        fsz, loop = R.f32(ao + 0x14), R.u32(ao + 0x10)
        members = {}
        for bn, mo in R.dict_entries(ao + 0x18):
            fl = R.u32(mo)
            slots = {}
            for i, sname in enumerate(['sx', 'sy', 'sz', 'rx', 'ry', 'rz', 'rw', 'px', 'py', 'pz']):
                if sname == 'rw' or fl & (0x10000 << i):
                    continue
                if fl & (0x40 << i):
                    slots[sname] = [('const', R.f32(mo + 0x14 + 4 * i))]
                    continue
                c = R.rel(mo + 0x14 + 4 * i)
                segs = []
                for q in range(R.u32(c + 0x10)):
                    sg = R.rel(c + 0x14 + 4 * q)
                    sfl = R.u32(sg + 8)
                    if sfl & 1:
                        segs.append(('const', R.f32(sg + 0xC)))
                        continue
                    interp, quant = (sfl >> 2) & 7, (sfl >> 5) & 7
                    assert quant == 6, 'only StepLinear64 decoded'
                    keys = [struct.unpack_from('<2f', R.d, sg + 0x14 + 8 * z) for z in range(R.u32(sg + 0xC))]
                    segs.append(('keys', interp, keys))
                slots[sname] = segs
            members[bn] = slots
        anims[an] = dict(frame_size=fsz, loop=loop, members=members)
    return dict(textures=textures, bones=bones, materials=mats, meshes=meshes, anims=anims)


def eval_slot(segs, f):
    seg = segs[0]
    if seg[0] == 'const':
        return seg[1]
    _, interp, keys = seg
    fr = np.array([k[0] for k in keys]); va = np.array([k[1] for k in keys])
    if f <= fr[0]:
        return va[0]
    if f >= fr[-1]:
        return va[-1]
    j = np.searchsorted(fr, f) - 1
    if interp == 0:
        return va[j]
    t = (f - fr[j]) / (fr[j + 1] - fr[j])
    return va[j] + t * (va[j + 1] - va[j])


def rx(a):
    c, s = math.cos(a), math.sin(a); return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])


def ry(a):
    c, s = math.cos(a), math.sin(a); return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def rz(a):
    c, s = math.cos(a), math.sin(a); return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


def bone_world(m, frame, turn_deg, billboard_model):
    """4x4 column-vector world matrices for every bone at `frame` (60 Hz frames)."""
    an = next(iter(m['anims'].values())) if m['anims'] else None
    out = []
    for b in m['bones']:
        s = np.array(b['scale'], float); r = np.array(b['rot'], float); t = np.array(b['pos'], float)
        if an and b['name'] in an['members']:
            sl = an['members'][b['name']]
            f = max(frame, 0.0) % an['frame_size'] if an['frame_size'] else max(frame, 0.0)
            for i, k in enumerate(('sx', 'sy', 'sz')):
                if k in sl: s[i] = eval_slot(sl[k], f)
            for i, k in enumerate(('rx', 'ry', 'rz')):
                if k in sl: r[i] = eval_slot(sl[k], f)
            for i, k in enumerate(('px', 'py', 'pz')):
                if k in sl: t[i] = eval_slot(sl[k], f)
        L = np.eye(4)
        L[:3, :3] = rz(r[2]) @ ry(r[1]) @ rx(r[0]) @ np.diag(s)
        L[:3, 3] = t
        if b['parent'] < 0:
            W = np.eye(4); W[:3, :3] = ry(math.radians(turn_deg))     # the HOME Menu's turn of the model
            W = W @ L
        else:
            W = out[b['parent']] @ L
        if b['billboard'] == 5 and billboard_model != 'none':
            cols = W[:3, :3]
            sc = np.linalg.norm(cols, axis=0)
            y = cols[:, 1] / sc[1] if billboard_model == 'keep-y' else np.array([0.0, 1.0, 0.0])
            zc = np.array([0.0, 0.0, 1.0])            # toward the HOME camera (view direction, non-viewpoint)
            z = zc - y * (zc @ y); z /= np.linalg.norm(z)
            x = np.cross(y, z)
            W = W.copy(); W[:3, :3] = np.stack([x, y, z], 1) * sc
        out.append(W)
    return out


def home_proj():
    f = 1 / math.tan(VFOV / 2)
    V = np.eye(4); V[3, :3] = -CAM_C
    P = np.zeros((4, 4)); P[0, 0] = f / ASPECT; P[1, 1] = f
    P[2, 2] = (FAR + NEAR) / (NEAR - FAR); P[2, 3] = -1; P[3, 2] = 2 * FAR * NEAR / (NEAR - FAR)
    return V @ P


def tev_eval(m, tex, vcol):
    """PICA TEV stages 0..5 with default operands. Sources: 0 primary (vertex colour), 1 fragment primary
    (lighting: modelled as 1 = unlit stand-in), 2 fragment secondary (0), 3 texture0, 14 constant, 15 previous."""
    n = len(vcol)
    prev = np.zeros((n, 4))
    one = np.ones((n, 4))
    for st in m['tev']:
        def src(code, k):
            sid = (code >> (4 * k)) & 0xF
            if sid == 0: return vcol
            if sid == 1: return one
            if sid == 2: return np.zeros((n, 4))
            if sid == 3: return tex
            if sid == 14: return np.tile(np.frombuffer(st['const'], 'u1') / 255.0, (n, 1))
            if sid == 15: return prev
            return one
        out = prev.copy()
        for chans, code, comb in ((slice(0, 3), st['src_rgb'], st['comb_rgb']), (slice(3, 4), st['src_a'], st['comb_a'])):
            a, b, c = src(code, 0)[:, chans], src(code, 1)[:, chans], src(code, 2)[:, chans]
            if comb == 0: r = a
            elif comb == 1: r = a * b
            elif comb == 2: r = a + b
            elif comb == 3: r = a + b - 0.5
            elif comb == 4: r = a * c + b * (1 - c)
            elif comb == 5: r = a - b
            elif comb == 8: r = a * b + c
            elif comb == 9: r = (a + b) * c
            else: r = a
            out[:, chans] = np.clip(r, 0, 1)
        prev = out
    return prev


def render(m, frame, W=400, H=240, turn=0.0, billboard='keep-y', clear=(0, 0, 0)):
    worlds = bone_world(m, frame, turn, billboard)
    P = home_proj()
    tg = raster.Target(W, H, clear)
    order = sorted(range(len(m['meshes'])), key=lambda i: (m['materials'][m['meshes'][i]['mat']]['layer'], i))
    for i in order:
        me = m['meshes'][i]
        mat = m['materials'][me['mat']]
        Wb = worlds[me['bone']]
        pos = (np.hstack([me['pos'], np.ones((len(me['pos']), 1))]) @ Wb.T)[:, :3]
        tex = m['textures'].get(mat['tex']) if mat['tex'] else None
        col = me['col'] if me['col'] is not None else np.ones((len(pos), 4))
        if col.shape[1] == 3:
            col = np.hstack([col, np.ones((len(col), 1))])
        blend = not (mat['blend_src'] == 1 and mat['blend_dst'] == 0)
        d = dict(pos=pos, uv=me['uv'], col=col, idx=me['idx'], tex=tex, wrap=mat['wrap'],
                 mode='blend' if blend else 'opaque', ztest=bool(mat['depth'] & 1), zwrite=bool(mat['depth'] & 2),
                 combine=lambda t0, sh, mat=mat: tev_eval(mat, t0, sh), cull='none')
        if mat['atest']['on']:
            d['alpha_ref'] = mat['atest']['ref'] / 255.0 + 1e-6
            d['mode'] = 'cutout' if not blend else 'blend_test'
        tg.draw_home(P, d) if hasattr(tg, 'draw_home') else _draw(tg, P, d)
    return tg.image()


def _draw(tg, P, d):
    if d['mode'] == 'blend_test':
        # alpha test, then blend (PICA order): drop texels below the reference, blend the rest
        ref = d['alpha_ref']
        comb = d['combine']

        def c2(t0, sh):
            c = comb(t0, sh)
            c[c[:, 3] < ref, 3] = -1.0     # marked for discard
            return c
        d = dict(d, mode='blend', combine=c2, discard_negative_alpha=True)
    tg.draw(P, d)


def oval_mask(W=400, H=240):
    """Inscribed ellipse used by the siblings as a stand-in for the HOME banner's rounded mask."""
    y, x = np.mgrid[0:H, 0:W]
    return ((x + 0.5 - W / 2) / (W / 2)) ** 2 + ((y + 0.5 - H / 2) / (H / 2)) ** 2 <= 1.0


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('cgfx')
    ap.add_argument('--frames', default='0')
    ap.add_argument('--out', default='frame')
    ap.add_argument('--turn', type=float, default=0.0)
    ap.add_argument('--billboard', default='keep-y')
    a = ap.parse_args()
    m = parse(a.cgfx)
    print('bones', [(b['name'], b['parent'], b['billboard']) for b in m['bones']])
    print('meshes', [(me['name'], m['materials'][me['mat']]['name'], me['bone'], len(me['pos']), len(me['idx'])) for me in m['meshes']])
    print('materials', [(x['name'], x['layer'], x['depth'], x['blend_src'], x['blend_dst'], x['atest'], x['tex'], x['wrap']) for x in m['materials']])
    print('textures', {k: v.shape for k, v in m['textures'].items()})
    print('anims', {k: (v['frame_size'], v['loop'], list(v['members'])) for k, v in m['anims'].items()})
    for f in [float(x) for x in a.frames.split(',')]:
        img = render(m, f, turn=a.turn, billboard=a.billboard)
        Image.fromarray(img).save('%s_%05.1f.png' % (a.out, f))
