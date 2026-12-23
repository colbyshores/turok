#!/usr/bin/env python3
"""Pack built looks into enemy_models.pak (port/include/turok_models.h).

usage: pack_models.py <pc|3ds> <out.pak> <look> [look ...]      (build_actor.py and looks.py made them)
PC: both levels are `pc`. 3DS: `close` and `mid`, which share the close level's textures. Textures are ETC1 with mips (tex3ds), cached."""
import hashlib, json, os, struct, subprocess, sys, tempfile, zlib
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, '..', 'hd')]
import pica_etc1, rom_actor

DATA = os.environ.get('HD_ENEMIES_DATA', '/mnt/nas/Development/turok/run-data/hd-enemies')
TEX3DS = os.environ.get('TEX3DS', '/opt/devkitpro/tools/bin/tex3ds')
NODES, BONES = 64, 19


def etc1(path):
    """The image as a PICA ETC1 chain: (data, w, h, levels). Cached by content."""
    raw = open(path, 'rb').read()
    cache = f'{DATA}/etc1/{hashlib.sha1(raw).hexdigest()}.etc1'
    if not os.path.exists(cache):
        os.makedirs(os.path.dirname(cache), exist_ok=True)
        with tempfile.TemporaryDirectory() as d:
            subprocess.run([TEX3DS, '-f', 'etc1', '-q', 'medium', '-m', 'gaussian', '-z', 'none', '-r', '-o', f'{d}/o', path],
                           check=True, capture_output=True)
            data = open(f'{d}/o', 'rb').read()
        if data[0] != 0 or int.from_bytes(data[1:4], 'little') != len(data) - 4:
            raise SystemExit(f'{path}: unexpected tex3ds output')
        open(cache + '.tmp', 'wb').write(data[4:])
        os.replace(cache + '.tmp', cache)
    data = open(cache, 'rb').read()
    w, h = Image.open(path).size
    n, size, a, b = 0, 0, w, h
    while a >= 8 and b >= 8:
        size += pica_etc1.level_bytes(a, b, False)
        n, a, b = n + 1, a >> 1, b >> 1
    return data[:size], w, h, n


def pack_look(name, levels):
    import looks
    look = looks.LOOKS[name]
    d = f'{DATA}/build/{name}'
    actor = rom_actor.Actor(f'{DATA}/rom/obj_{look.object:04d}.bin')
    nn = len(actor.nodes)
    lods = [dict(np.load(f'{d}/{l}.npz')) for l in levels]
    bind = np.load(f'{d}/bind.npz')['pose']
    bones = sorted({int(x) for z in lods for x in np.concatenate([z['a'], z['b'][z['w'] > 0]])})
    if len(bones) > BONES:
        raise SystemExit(f'{name}: {len(bones)} bones, a draw can name {BONES}')
    at = {n: k for k, n in enumerate(bones)}
    unit = 2.0 ** np.floor(np.log2(32000 / max(np.abs(z['v']).max() for z in lods)))

    part, body = [0xFF] * NODES, [0] * NODES
    sections = [look.part(actor, n) for n in range(nn)]
    for n in range(nn):
        node = actor.nodes[n]
        for i, s in enumerate(sections[n]):
            if len(s.tris) and look.is_body(n, s):
                body[n] |= 1 << i
        if len(node.parts) > 1:
            part[n] = next(i for i, p in enumerate(node.parts) if p is sections[n])
        if body[n] == 0:
            part[n] = 0xFF
    part = look.any_part(part)

    def lit(n):
        return next((i for i, s in enumerate(sections[n]) if body[n] >> i & 1 and s.texset != rom_actor.NO_TEXTURE), None)
    rep = [next((n, lit(n)) for n in look.representatives(g) if lit(n) is not None) for g in range(look.groups)]

    blob = bytearray()
    head = struct.calcsize('<H4BHf') + NODES + 2 * NODES + 8 + 20 + BONES * 48 + BONES * 24 + 2 * 2 * 16 + 4
    blob += bytes(head)
    held = {}

    def add(b, al=4):                                              # the same bytes twice (a repeated head) are stored once
        if b not in held:
            blob.extend(bytes(-len(blob) % al))
            held[b] = len(blob)
            blob.extend(b)
        return held[b]

    if len({str(z['texture']) for z in lods}) != 1:
        raise SystemExit(f'{name}: the levels do not share a texture')
    meshes, lo, hi = [], np.full((BONES, 3), 1e9), np.full((BONES, 3), -1e9)
    for l, z in enumerate(lods):
        if l and levels[l] == levels[0]:
            meshes += meshes[:2]
            continue
        for g in range(2):
            if g >= look.groups:
                meshes.append((0, 0, 0, 0))
                continue
            m = z['group'] == g
            f, uv = z['f'][m], np.clip(z['uv'][m], 0, 1)
            rows = np.concatenate([f.reshape(-1, 1), np.round(uv.reshape(-1, 2) * 32767).astype(int)], 1)
            uniq, inv = np.unique(rows, axis=0, return_inverse=True)
            i = uniq[:, 0]
            v = np.zeros(len(uniq), np.dtype([('p', '<i2', 3), ('c', '<u2'), ('t', '<i2', 2), ('n', 'i1', 3), ('a', 'u1')]))
            v['p'] = np.round(z['v'][i] * unit)
            a, b, w = z['a'][i], z['b'][i], np.clip(np.round(z['w'][i] * 62), 0, 31).astype(int)
            pa = np.array([at[x] for x in a])
            pb = np.array([at[x] if k else at[y] for x, y, k in zip(b, a, w)])
            v['c'] = pa | pb << 5 | w << 10
            v['t'] = uniq[:, 1:]
            v['n'] = np.round(z['n'][i] * 127)
            v['a'] = 255
            meshes.append((len(v), add(v.tobytes()), f.size, add(inv.astype('<u2').tobytes())))
            for q, k in ((pa, w >= 0), (pb, w > 0)):
                np.minimum.at(lo, q[k], z['v'][i][k])
                np.maximum.at(hi, q[k], z['v'][i][k])

    skins = []
    for s, frame_of in look.skins.items():
        g = int(s.startswith('head'))
        want = [0xFF] * NODES
        for n in range(nn):
            if body[n] and look.group(n) == g:
                sets = {x.texset for i, x in enumerate(sections[n]) if body[n] >> i & 1}
                if any(len(look.frames(t)) > 1 for t in sets if t != rom_actor.NO_TEXTURE):
                    want[n] = frame_of(n)
        skins.append((g, s, want))
    with ThreadPoolExecutor(4) as ex:
        tex = list(ex.map(lambda k: etc1(f'{d}/{levels[0]}_{k[1]}.png'), skins))
    recs = b''
    for (g, s, want), (data, w, h, n) in zip(skins, tex):
        recs += struct.pack('<BBHHHII', g, n, w, h, 0, add(data, 16), len(data)) + bytes(want)
    skins_at = add(recs)

    inv = np.linalg.inv(bind)
    empty = hi < lo
    lo[empty] = hi[empty] = 0
    out = struct.pack('<H4BHf', look.object, nn, len(bones), len(lods), look.groups, len(skins), unit)
    out += bytes(part) + struct.pack(f'<{NODES}H', *body)
    out += bytes([r[0] for r in rep] + [0] * (4 - len(rep))) + bytes([r[1] for r in rep] + [0] * (4 - len(rep)))
    out += bytes(bones + [0] * (20 - len(bones)))
    for k in range(BONES):
        out += (inv[bones[k]][:, :3].T if k < len(bones) else np.zeros((3, 4))).astype('<f4').tobytes()
    out += ((lo + hi) / 2).astype('<f4').tobytes() + ((hi - lo) / 2).astype('<f4').tobytes()
    out += b''.join(struct.pack('<4I', *m) for m in meshes) + struct.pack('<I', skins_at)
    assert len(out) == head, (len(out), head)
    blob[:head] = out
    return look.object, bytes(blob), bytes(part)


def main():
    kind, path, names = sys.argv[1], sys.argv[2], sys.argv[3:]
    levels = {'pc': ('pc', 'pc'), '3ds': ('close', 'mid')}[kind]
    cart = int(open(f'{DATA}/tex/cart_id.txt').read(), 16)
    packed = [pack_look(n, levels) for n in names]
    index, data, off = b'', b'', 32 + 80 * len(packed)
    for obj, blob, part in packed:
        pad = -(off + len(data)) % 16
        data += bytes(pad)
        index += struct.pack('<HHIII', obj, 0, off + len(data), len(blob), zlib.crc32(blob)) + part
        data += blob
    size = off + len(data)
    with open(path + '.tmp', 'wb') as f:
        f.write(struct.pack('<8sIIIIII', b'TRKMDLP1', 1, cart, len(packed), size, zlib.crc32(index), 0) + index + data)
    os.replace(path + '.tmp', path)
    print(f'{path}: {len(packed)} looks, {size / 1024:.0f} KB;', ', '.join(f'{n} {len(p[1]) / 1024:.0f} KB' for n, p in zip(names, packed)))


main()
