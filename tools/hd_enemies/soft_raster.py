"""Pictures and light on the CPU, for the robot builder: no display, no graphics card, no Blender. Built once with the host's cc."""
import ctypes, hashlib, os, subprocess, tempfile
import numpy as np

_lib = None


def lib():
    global _lib
    if _lib is None:
        src = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'soft_raster.c')
        so = f'{tempfile.gettempdir()}/soft_raster_{os.getuid()}_{hashlib.sha1(open(src, "rb").read()).hexdigest()[:12]}.so'
        if not os.path.exists(so):
            subprocess.run(['cc', '-O3', '-ffast-math', '-shared', '-fPIC', '-o', f'{so}.{os.getpid()}', src, '-lm'], check=True)
            os.replace(f'{so}.{os.getpid()}', so)
        _lib = ctypes.CDLL(so)
    return _lib


def raster(tri, w, h, cull=False):
    """tri: (n, 3, 3) x and y in pixels, z smaller = nearer. Per pixel: triangle (-1 = none), weights of the three corners, depth."""
    tri = np.ascontiguousarray(tri, np.float32)
    z, i, b = np.full((h, w), 1e30, np.float32), np.full((h, w), -1, np.int32), np.zeros((h, w, 2), np.float32)
    p = lambda a: a.ctypes.data_as(ctypes.c_void_p)
    lib().raster(len(tri), p(tri), w, h, p(z), p(i), p(b), int(cull))
    return i, np.concatenate([1 - b.sum(2, keepdims=True), b], 2), z


def cast(origin, direction, tri, reach):
    """The first of the triangles (n, 3, 3) each ray meets within reach: (distance, triangle or -1, weights of its corners)."""
    o, d, tri = (np.ascontiguousarray(x, np.float32) for x in (origin, direction, tri))
    t, i, b = np.empty(len(o), np.float32), np.empty(len(o), np.int32), np.zeros((len(o), 2), np.float32)
    p = lambda a: a.ctypes.data_as(ctypes.c_void_p)
    lib().cast(len(o), p(o), p(d), len(tri), p(tri), ctypes.c_float(reach), p(t), p(i), p(b))
    return t, i, np.c_[1 - b.sum(1), b]
