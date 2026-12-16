"""Reader for the TUROK_BANNER_DUMP stream (port/src/turok_bannerdump.c).

Matrices are the interpreter's flat row-vector layout: a point is transformed as [x y z 1] @ M.
"""
import glob, os, struct
import numpy as np

VTX = np.dtype([('x', '<i2'), ('y', '<i2'), ('z', '<i2'), ('flag', '<u2'),
                ('s', '<i2'), ('t', '<i2'), ('cn', 'u1', 4)])
DYN = np.dtype([('x', '<f4'), ('y', '<f4'), ('z', '<f4'), ('u', '<f4'), ('v', '<f4'), ('rgba', 'u1', 4)])
MAT = struct.Struct('<QHHI4s4sffff4shhBBBBBBBB')   # tbd_put_mat

TF_RGBA16, TF_RGBA32, TF_IA8, TF_IA16, TF_I8 = range(5)
MF_FOG, MF_LIGHTING, MF_CULL_BACK, MF_TEXGEN = 1, 2, 4, 8
MF_CLAMP_S, MF_CLAMP_T, MF_MIRROR_S, MF_MIRROR_T = 16, 32, 64, 128
MF_ALPHA_MASK = 1 << 10


def _mat(b, o):
    (th, comb, rend, flags, prim, env, tss, tst, tqs, tqt, fog, fmul, foff, gf, df, dt, du,
     cy2, dc, zm, dsp) = MAT.unpack_from(b, o)
    return dict(tex=th, combine=comb, render=rend, flags=flags, prim=tuple(prim), env=tuple(env),
                tex_scale=(tss, tst), tex_q=(tqs, tqt), fog=tuple(fog), fmul=fmul, foff=foff,
                gf=gf, df=df, dt=dt, du=du, cy2=cy2, dc=dc, zm=zm, dsp=dsp), o + MAT.size


def read_frame(path):
    b = open(path, 'rb').read()
    o, out = 0, []
    while o < len(b):
        tag, = struct.unpack_from('<I', b, o); o += 4
        if tag == 2:
            mh, culled = struct.unpack_from('<QI', b, o); o += 12
            mv = np.frombuffer(b, '<f4', 16, o).reshape(4, 4).copy(); o += 64
            pj = np.frombuffer(b, '<f4', 16, o).reshape(4, 4).copy(); o += 64
            m, o = _mat(b, o)
            n, = struct.unpack_from('<I', b, o); o += 4
            lc = np.frombuffer(b, '<f4', 24, o).reshape(8, 3).copy(); o += 96
            lk = np.frombuffer(b, 'u1', 24, o).reshape(8, 3).copy(); o += 24
            le, = struct.unpack_from('<I', b, o); o += 4
            la = np.frombuffer(b, '<f4', 6, o).reshape(2, 3).copy(); o += 24
            out.append(dict(kind='mesh', mesh=mh, culled=culled, mv=mv, proj=pj, mat=m,
                            lights=(n, lc[:n], lk[:n]), lookat=(le, la)))
        elif tag == 3:
            n, prim = struct.unpack_from('<II', b, o); o += 8
            mv = np.frombuffer(b, '<f4', 16, o).reshape(4, 4).copy(); o += 64
            pj = np.frombuffer(b, '<f4', 16, o).reshape(4, 4).copy(); o += 64
            m, o = _mat(b, o)
            v = np.frombuffer(b, DYN, n, o).copy(); o += n * DYN.itemsize
            out.append(dict(kind='dyn', prim=prim, mv=mv, proj=pj, mat=m, verts=v))
        else:
            raise ValueError('bad tag %d at %d in %s' % (tag, o - 4, path))
    return out


def read_mesh(d, h):
    b = open(os.path.join(d, 'mesh_%016x.bin' % h), 'rb').read()
    nv, ni = struct.unpack_from('<II', b, 0)
    v = np.frombuffer(b, VTX, nv, 8).copy()
    idx = np.frombuffer(b, '<u2', ni, 8 + nv * 16).copy()
    return v, idx


def read_tex(d, h):
    b = open(os.path.join(d, 'tex_%016x.bin' % h), 'rb').read()
    w, hh, fmt = struct.unpack_from('<III', b, 0)
    if fmt == TF_RGBA32:
        px = np.frombuffer(b, 'u1', w * hh * 4, 12).reshape(hh, w, 4).copy()
    else:
        raise NotImplementedError('tex fmt %d' % fmt)
    return px


def frames(d):
    return sorted(glob.glob(os.path.join(d, 'frame_*.bin')))


def eye_from_proj(p):
    """The eye is the point whose clip x, y and w are all 0: solve [e 1] @ P[:, (0,1,3)] = 0."""
    A = p[:3, [0, 1, 3]].T
    rhs = -p[3, [0, 1, 3]]
    return np.linalg.solve(A, rhs)


def cc_table(d):
    return np.frombuffer(open(os.path.join(d, 'cc.bin'), 'rb').read(), 'u1').reshape(-1, 16)
