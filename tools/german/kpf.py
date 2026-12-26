"""Reader for the mod's archive (robotsde.kpf, a zip for the 2015 remaster). Everything in it is data: it is parsed, never run.

A model holds the German cart's geometry unchanged: node tree, part table, vertices and triangles in the cart's own order, with
positions in the cart's steps, normals as n/127 and texture coordinates as uv/16384. A section names a material; a material of
another object ("surf_476_0100A" on the triceratops) is the exporter sharing one it has already written."""
import io
import re
import struct
import zipfile

import numpy as np
from PIL import Image


class Section:
    __slots__ = ('material', 'tris', 'pos', 'uv', 'normal')


class Material:
    __slots__ = ('image', 'reflect', 'glow')


class Kpf:
    def __init__(self, path):
        self.zip = zipfile.ZipFile(path)
        self.materials = {}
        for name in self.zip.namelist():
            if name.endswith('.kmat'):
                self._materials(self.zip.read(name).decode('latin-1'))

    def _materials(self, text):
        for name, body in re.findall(r'material (\w+)\s*\{(.*?\n)\}', text, re.S):
            m = Material()
            m.image = re.search(r'"diffuse" \d+ "([^"]+)"', body).group(1)
            shader = re.search(r'shader "([^"]+)"', body).group(1).split('/')[-1]
            if shader not in ('world', 'worldSphereMap', 'colorOverlay'):
                raise ValueError(f'{name}: unknown shader {shader}')
            m.reflect, m.glow = shader == 'worldSphereMap', shader == 'colorOverlay'
            self.materials[name] = m

    def names(self, prefix):
        return sorted(n for n in self.zip.namelist() if n.startswith(prefix) and not n.endswith('/'))

    def image(self, name):
        """RGBA, top row first as the cart stores it: the archive's images are upside down."""
        return np.asarray(Image.open(io.BytesIO(self.zip.read(name))).convert('RGBA'))[::-1]

    def wave(self, name):
        """A wave at the cart's 11025 Hz: the archive holds each of them four times oversampled, every fourth sample exact."""
        d = self.zip.read(f'sounds/waves/{name}.wav')
        if d[:4] != b'RIFF' or struct.unpack_from('<HHI', d, 20) != (1, 1, 44100) or d[36:40] != b'data':
            raise ValueError(f'{name}.wav: not 44.1 kHz mono PCM')
        n = struct.unpack_from('<I', d, 40)[0]
        return np.frombuffer(d, '<i2', n // 2, 44)[3::4]

    def model(self, name):
        """[(children, part of each model index, parts)] of every node; a part is a list of sections."""
        d, o = self.zip.read(f'models/{name}.bin'), 28

        def u32():
            nonlocal o
            o += 4
            return struct.unpack_from('<I', d, o - 4)[0]

        def u16s(n):
            nonlocal o
            o += 2 * n
            return np.frombuffer(d, '<u2', n, o - 2 * n)

        def section():
            nonlocal o
            s, end = Section(), d.index(b'\0', o)
            s.material, o = d[o:end].decode().split('/')[-1], end + 1
            s.tris = u16s(3 * u32()).reshape(-1, 3)
            n = u32()
            v = np.frombuffer(d, '<f4', 8 * n, o).reshape(-1, 8)
            o += 32 * n
            s.pos, s.uv, s.normal = (exact(a, k) for a, k in ((v[:, :3], 1), (v[:, 3:5], 16384), (v[:, 5:8], 127)))
            return s

        nodes = []
        for _ in range(u32()):
            nkids, nindex, nparts = u32(), u32(), u32()
            kids, index = u16s(nkids).tolist(), u16s(nindex).tolist()
            nodes.append((kids, index, [[section() for _ in range(u32())] for _ in range(nparts)]))
        if o != len(d):
            raise ValueError(f'{name}: {len(d) - o} bytes left over')
        return nodes


def exact(a, scale):
    """The integers these floats were made from; anything that is not a whole step is a misread file."""
    r = np.round(a * scale)
    if len(a) and np.abs(a * scale - r).max() > 0.02:
        raise ValueError(f'values are not whole steps of 1/{scale}')
    return r.astype(int)
