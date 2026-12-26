"""The paint of a robot: every texel is a brightness that is looked up in the original's own colours.

A material is a ramp of colours measured on the original textures (dark to light, one per paint job) and a way to get a brightness:
the sky and the horizon a polished shell mirrors, ambient occlusion from the finished model, worn edges, dirt in the corners, the
painter's own light and dark from the enlarged original, and what the recipe draws on (seams, bolts). So the colours are the
original's, and the detail is as sharp as the texture. The 3DS texture is the PC model seen from the coarse one."""
import os
import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter, map_coordinates
import looks, soft_raster
from robot_mesh import unit
from weld import fill_gutters

LUM = np.array([0.30, 0.59, 0.11])
# ramp, brightness of the bare material, contrast of the mirrored sky, gloss, wear of edges, grain, share of the original's paint,
# how much darker than its middle a plate is at its rim (the original's airbrush)
MATERIAL = {
    'copper': ('copper', 74, 0.26, 62, 50, 0.022, 0.60, 0.66),
    'steel': ('metal', 64, 0.32, 44, 46, 0.022, 0.40, 0.0),
    'teal': ('metal', 60, 0.36, 62, 46, 0.02, 0.0, 0.0),
    'silver': ('metal', 98, 0.36, 78, 40, 0.02, 0.25, 0.30),
    'slate': ('metal', 70, 0.26, 26, 44, 0.03, 0.40, 0.30),
    'dark': ('metal', 23, 0.30, 18, 26, 0.03, 0.0, 0.0),
    'rubber': ('metal', 15, 0.25, 14, 8, 0.03, 0.0, 0.0),
    'ivory': ('bone', 104, 0.26, 62, 46, 0.03, 0.55, 0.55),
    'umber': ('bone', 26, 0.30, 20, 26, 0.03, 0.0, 0.0),
    'cyanpaint': ('cyan', 92, 0.30, 60, 50, 0.02, 0.0, 0.35),
    'gem': ('gem', 0, 0, 0, 0, 0, 0, 0), 'visor': ('visor', 0, 0, 0, 0, 0, 0, 0),
    'chrome': ('metal', 100, 0.55, 90, 0, 0.0, 0.0, 0.0),                     # only seen in the 3DS picture of what it leaves out
}


def load(data, texset, frame, enlarged=True):
    """An original picture, enlarged if there is such a file, as floats, its rows as the texture coordinates count them."""
    name = f'tex_n64_{texset:04d}_{frame:02d}.png'
    big = os.path.join(os.environ.get('ROBOT_ENLARGED', ''), name)
    if enlarged and os.environ.get('ROBOT_ENLARGED') and os.path.exists(big):
        return np.asarray(Image.open(big).convert('RGB'), float)[::-1]       # the archive's own are upside down
    return np.asarray(Image.open(f'{data}/robots/{name}').convert('RGB'), float)


def ramp(a, key):
    """256 colours by brightness: the mean colour of the texels near each brightness, run out to a highlight."""
    order = np.argsort(key)
    bins = [q for q in np.array_split(order, 24) if len(q)]
    x = np.array([key[q].mean() for q in bins])
    c = np.array([a[q].mean(0) for q in bins])
    top = c[-1] + (np.array([255, 250, 246]) - c[-1]) * 0.75
    x, c = np.r_[0, x, 255], np.concatenate([c[:1] * 0.3, c, top[None]])
    x = np.maximum.accumulate(x + np.arange(len(x)) * 1e-6)
    out = np.stack([np.interp(np.arange(256), x, c[:, k]) for k in range(3)], 1)
    return gaussian_filter(out, (7, 0), mode='nearest')


def ramps(look, data):
    """name -> one ramp per paint job"""
    out = {}
    for name, (sets, changes) in look.PALETTE.items():
        a = [np.concatenate([load(data, t, p % len(look.frames(t)) if name != 'head' else 0, False).reshape(-1, 3) for t in sets]) for p in range(look.paints)]
        differ = np.abs(a[0] - a[-1]).sum(1) > 12
        m = np.ones(len(differ), bool) if changes is None else differ if changes else ~differ & (np.ptp(a[0], 1) < 30)  # the red light in a grey face is not its colour
        key = a[0][m] @ LUM
        out[name] = [ramp(x[m], key) for x in a]
    return out


def lamp(colour, x):
    """A lit pane: x = 0 at its edge, 1 in the middle; nearly white in the middle, dark at the rim."""
    x = np.clip(x, 0, 1)[:, None]
    white = np.minimum(255, colour * 0.6 + 105)
    return np.where(x < 0.3, colour * (0.4 + 0.6 * x / 0.3), colour + (white - colour) * np.clip((x - 0.5) / 0.5, 0, 1) ** 1.2)


def lights(look, data):
    """The colour of the visor in each of its frames: the strongest of its texels."""
    if not look.lights:
        return [np.array(look.lamp, float)]
    out = []
    for f in range(look.lights[1]):
        c = load(data, look.lights[0], f, False).reshape(-1, 3)
        s = np.ptp(c, 1) * c.max(1)
        out.append(c[np.argsort(s)[-30:]].mean(0))
    return out


def occlusion(tri, p, n, size=1024, directions=192):
    """How much of the sky each point sees, 0..1, from depth pictures of the model from all sides."""
    i = np.arange(directions) + 0.5
    phi, z = np.pi * (1 + 5 ** 0.5) * i, 1 - 2 * i / directions
    d = np.stack([np.cos(phi) * np.sqrt(1 - z * z), np.sin(phi) * np.sqrt(1 - z * z), z], 1)
    seen, all_ = np.zeros(len(p), np.float32), np.zeros(len(p), np.float32)
    far = 14.0                                                                # what is farther off than this does not darken
    for w in d:
        x = unit(np.cross(w, [0.3, 0.5, 0.81]))
        r = np.stack([x, np.cross(w, x), -w])                                 # looking along -w, at the side that faces w
        q = tri.reshape(-1, 3) @ r.T
        lo, hi = q.min(0), q.max(0)
        k = (size - 2) / max(hi[0] - lo[0], hi[1] - lo[1])
        t = (q - lo) * [k, k, 1] + [1, 1, 0]
        depth = soft_raster.raster(t.reshape(-1, 3, 3), size, size)[2]
        c = n @ w
        m = np.nonzero(c > 0.03)[0]
        s = ((p[m] + n[m] * 0.10) @ r.T - lo) * [k, k, 1] + [1, 1, 0]
        gap = s[:, 2] - depth[np.clip(s[:, 1].astype(int), 0, size - 1), np.clip(s[:, 0].astype(int), 0, size - 1)]
        open_ = np.where(gap < 0.22, 1.0, np.clip(gap / far, 0, 1) ** 2)
        seen[m] += (c[m] * open_).astype(np.float32)
        all_[m] += c[m].astype(np.float32)
    return seen / np.maximum(all_, 1e-6)


def edges(v, f, crease):
    """How sharply the surface turns at the three sides of every triangle (the side opposite each corner): 1 = a right angle outward,
    negative = a crease. A side nobody shares counts as flat, and so does one that is shaded smooth (crease: degrees, per triangle)."""
    n = unit(np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]]))
    _, at = np.unique(np.round(v * 1000).astype(np.int64), axis=0, return_inverse=True)
    g = at.reshape(-1)[f]
    side = {}
    for c in range(3):
        for t, (a, b) in enumerate(zip(g[:, (c + 1) % 3].tolist(), g[:, (c + 2) % 3].tolist())):
            side.setdefault((min(a, b), max(a, b)), []).append((t, c))
    out, smooth = np.zeros((len(f), 3)), 1 - np.cos(np.radians(crease))
    for pair in side.values():
        if len(pair) == 2:
            (t, c), (u, d) = pair
            turn = 1 - float(n[t] @ n[u])
            if turn < smooth[t]:
                continue
            bulge = float(n[t] @ (v[f[u, d]] - v[f[t, c]]))                   # the other triangle falls away: a ridge
            out[t, c] = out[u, d] = turn if bulge < 0 else -turn
    return out


class Texels:
    """The painted texels of one texture of one level: where each lies on the model."""

    def __init__(self, mesh, group, size, only):
        """only: the triangles that are painted (the right limb takes the left one's paint)."""
        self.size, self.mesh = size, mesh
        self.t = np.nonzero((mesh['group'] == group) & only)[0]
        uv = mesh['uv'][self.t] * size
        i, b, _ = soft_raster.raster(np.concatenate([uv, np.zeros((len(uv), 3, 1))], 2), size, size)
        self.mask = i >= 0
        self.tri, self.b = self.t[i[self.mask]], b[self.mask]
        self.p, self.n = self.of(mesh['v']), unit(self.of(mesh['n']))
        self.part = mesh['part'][self.tri]

    def of(self, values):
        """A value per vertex, at the texels."""
        x = values[self.mesh['f'][self.tri]]
        return np.einsum('pk,pk...->p...', self.b, x)

    def near_edges(self, sharp, reach):
        """The sharpness of the triangle's own sides, fading over `reach` units from them."""
        q = self.mesh['v'][self.mesh['f'][self.tri]]
        area = np.linalg.norm(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]), axis=1)
        out = np.zeros(len(self.tri))
        for c in range(3):
            d = self.b[:, c] * area / np.maximum(np.linalg.norm(q[:, (c + 1) % 3] - q[:, (c + 2) % 3], axis=1), 1e-9)
            e = sharp[self.tri, c] * np.exp(-(d / reach) ** 2)
            out = np.where(np.abs(e) > np.abs(out), e, out)
        return out

    def image(self, colour):
        img = np.zeros((self.size, self.size, 3))
        img[self.mask] = colour
        return fill_gutters(img, self.mask)


def once(kit, mesh):
    """Triangles of the first part of each name: a texture is painted from them, the others share it."""
    first = {}
    for i, p in enumerate(kit.parts):
        first.setdefault(p.name, i)
    return np.isin(mesh['part'], list(first.values()))


def painters_light(look, actor, bind, kit, x, data):
    """The brightness of the enlarged original where each texel lies on it, over its mean on that part; 1 where it has none."""
    out = np.ones(len(x.p))
    for node in sorted({p.node for p in kit.parts}):
        m = np.isin(x.part, [i for i, p in enumerate(kit.parts) if p.node == node])
        ss = [s for s in look.part(actor, node) if look.is_body(node, s) and not s.flags & looks.REFLECT and len(s.tris) and s.texset != looks.NO_TEXTURE]
        if not m.any() or not ss:
            continue
        b = bind[node]
        tri = np.concatenate([s.pos[s.tris] @ b[:3, :3] + b[3, :3] for s in ss])
        uv = np.concatenate([s.uv[s.tris] / 16384.0 for s in ss])
        which = np.concatenate([np.full(len(s.tris), i) for i, s in enumerate(ss)])
        p, n = x.p[m], x.n[m]
        _, t, w = soft_raster.cast(p + n * 2.5, -n, tri, 6.0)
        lum = np.full(len(p), np.nan)
        for i, s in enumerate(ss):
            k = (t >= 0) & (which[t] == i)
            q = np.einsum('pk,pkc->pc', w[k], uv[t[k]])
            px = load(data, s.texset, 0) @ LUM
            h = px.shape[0]
            px = gaussian_filter(px, h / 64)                                  # its light, not its pixels
            lum[k] = map_coordinates(px, [q[:, 1] % 1 * h - 0.5, q[:, 0] % 1 * px.shape[1] - 0.5], order=1, mode='nearest')
        part = x.part[m]
        for i in np.unique(part):
            k = part == i
            if np.isfinite(lum[k]).mean() > 0.5:
                mean = np.nanmean(lum[k])
                lum[k] = np.where(np.isfinite(lum[k]), lum[k], mean) / max(mean, 8)
            else:
                lum[k] = 1
        out[m] = np.clip(lum, 0.35, 2.2)
    return out


def drawn(kit, x):
    """What the recipe draws on the parts: brightness factors of seams (dark, with a lit lower lip), bright lines and bolts."""
    out = np.ones(len(x.p))
    for node, kind, pts, normals, r in kit.marks:
        m = np.nonzero(np.isin(x.part, [i for i, p in enumerate(kit.parts) if p.node == node]))[0]
        m = m[np.abs(x.p[m] - pts.mean(0)).max(1) < np.ptp(pts, 0).max() / 2 + 3 * r + 1.5]
        q = x.p[m]
        if kind in ('seam', 'line'):
            best = np.full(len(q), 1e9)
            for a, b in zip(pts[:-1], pts[1:]):
                d = b - a
                t = np.clip((q - a) @ d / max(d @ d, 1e-9), 0, 1)
                best = np.minimum(best, np.linalg.norm(q - a - t[:, None] * d, axis=1))
            if kind == 'line':
                out[m] *= 1 + 2.2 * np.clip(1.4 - best / r, 0, 1)
                continue
            out[m] *= 1 - 0.78 * np.clip(1.4 - best / r, 0, 1)
            out[m] *= 1 + 0.30 * np.exp(-((best - 1.9 * r) / (0.5 * r)) ** 2)
        else:
            for c, n in zip(pts, normals):
                e = q - c
                d = np.linalg.norm(e, axis=1)
                k = d < 1.7 * r
                up = e[k, 2] / r                                               # lit from above
                out[m[k]] *= np.where(d[k] < r, 1.05 + 0.45 * up, 1 - 0.65 * np.clip((1.7 * r - d[k]) / (0.5 * r), 0, 1))
    return out


def brightness(kit, x, ao, ridge, painter, inner):
    """(ramp index per texel is by material) brightness 0..255 before the colours."""
    out = np.zeros(len(x.p))
    material = np.array([p.material for p in kit.parts])[x.part]
    up = x.n[:, 2]
    # what polished sheet shows of its surroundings: sky above, a dark horizon, floor below
    sky = np.interp(up, [-1, -0.55, -0.12, 0.02, 0.22, 0.62, 1], [-0.30, 0.05, -0.55, -0.75, 0.35, 1.0, 0.55])
    shine = np.exp(-((up - 0.56) / 0.17) ** 2)
    noise = lambda s, seed: looks.noise3(x.p, s, seed)
    broad, fine, dirt = noise(7.0, 1), noise(0.45, 2), noise(2.3, 3)
    brushed = looks.noise3(x.p * [1, 1, 6], 1.1, 5)
    chips = np.clip((noise(0.9, 7) + 0.6 * noise(0.35, 8) + 0.25) * 2.2, 0, 1)
    for name in np.unique(material):
        k = material == name
        _, base, mirror, gloss, wear, grain, share, rim = MATERIAL[name]
        l = base * (1 + mirror * sky[k]) + gloss * shine[k]
        l *= 1 + grain * (1.3 * broad[k] + fine[k] + 0.8 * brushed[k])
        l *= 1 + share * (painter[k] - 1)
        l *= 1 - rim + 1.55 * rim * np.clip(inner[k] * 1.25, 0, 1) ** 0.75
        a = ao[k]
        l *= (0.22 + 0.78 * a ** 1.25) * 1.12
        l -= base * 0.35 * np.clip(1 - a * 1.5, 0, 1) * np.clip(dirt[k] + 0.6, 0, 1)
        e = np.clip(ridge[k] / 0.35, 0, 1)
        l += wear * e * (0.55 + 0.45 * chips[k]) * (0.4 + 0.6 * a)
        l *= 1 - 0.45 * np.clip(-ridge[k] / 0.35, 0, 1)
        out[k] = l
    out = out * drawn(kit, x)
    return np.clip(np.where(out > 165, 165 + 70 * (1 - np.exp(-(out - 165) / 70)), out), 0, 255), material      # highlights roll off


def coloured(l, material, table, paint, extra):
    out = np.zeros((len(l), 3))
    i = np.clip(l, 0, 255)
    for name in np.unique(material):
        k = material == name
        kind = MATERIAL[name][0]
        if kind in ('gem', 'visor'):
            out[k] = extra[kind][k]
        else:
            r = table[kind][paint]
            out[k] = np.stack([np.interp(i[k], np.arange(256), r[:, c]) for c in range(3)], 1)
    return out


def depth_inside(x):
    """How far each texel is from the rim of its part's rectangle or plate: 0 at the rim, 1 in the middle of the part."""
    from scipy.ndimage import distance_transform_edt
    part = np.full((x.size, x.size), -1)
    part[x.mask] = x.part
    border = np.ones(part.shape, bool)
    border[1:-1, 1:-1] = part[1:-1, 1:-1] < 0
    for a, b in ((part[1:], part[:-1]), (part[:, 1:], part[:, :-1])):
        border[:a.shape[0], :a.shape[1]] |= a != b
    d = distance_transform_edt(~border)[x.mask]
    top = np.zeros(x.part.max() + 1)
    np.maximum.at(top, x.part, d)
    return d / np.maximum(top[x.part], 1)


def softened(x, values, r):
    """A value per texel, blurred over its neighbours in the texture."""
    a, w = np.zeros((x.size, x.size)), np.zeros((x.size, x.size))
    a[x.mask], w[x.mask] = values, 1
    return (gaussian_filter(a, r) / np.maximum(gaussian_filter(w, r), 1e-6))[x.mask]


def paint(look, actor, bind, kits, meshes, out, data, say):
    table, lamps = ramps(look, data), lights(look, data)
    gems = [lamps[0], np.array([250, 225, 30.0])]
    pc, kit = meshes['pc'], kits[0]
    tri = pc['v'][pc['f']]
    sharp = edges(pc['v'], pc['f'], np.array([p.crease for p in kit.parts])[pc['part']])
    first = once(kit, pc)
    pictures = {}
    for g, name in enumerate(look.painted):
        x = Texels(pc, g, look.texture_size['pc'][g], first)
        ao = softened(x, occlusion(tri, x.p, x.n), 1.2)
        inner = np.where(np.array([p.rim for p in kit.parts])[x.part], depth_inside(x), 0.6)
        say(name, f'{x.mask.mean():.0%} of the texture used, occlusion {ao.mean():.2f}')
        painter = softened(x, painters_light(look, actor, bind, kit, x, data), 5)
        l, material = brightness(kit, x, ao, x.near_edges(sharp, 0.24), painter, inner)
        for f in range(look.paints if g == 0 else len(lamps)):
            c = coloured(l, material, table if g == 0 else dict(table, metal=[table['head'][0]] * look.paints), f if g == 0 else 0,
                         dict(gem=lamp(gems[min(f, 1)], inner * 1.2), visor=lamp(lamps[f if g else 0], inner * 1.2)))
            pictures[name, f] = x.image(c)
            save(pictures[name, f], f'{out}/pc_{name}{f}.png')
    say('PC painted')
    coarse(look, kits, meshes, pictures, lamps, data, out)
    say('3DS painted')


def save(img, path):
    Image.fromarray(np.clip(np.round(img), 0, 255).astype(np.uint8)).save(path)


def coarse(look, kits, meshes, pictures, lamps, data, out, over=4):
    """The 3DS textures: from every texel of the coarse model, what lies there on the PC model, four samples a side."""
    pc, low = meshes['pc'], meshes['close']
    tri = pc['v'][pc['f']]
    node = np.array([p.node for p in kits[0].parts])[pc['part']]
    shines = np.array([p.material == 'visor' for p in kits[0].parts])[pc['part']]
    first = once(kits[1], low)
    mirrors = {}                                                             # what a mirror shows on average, dark to light
    for slot, texset in look.mirrors.values():
        px = [load(data, texset, p % len(look.frames(texset)), False).reshape(-1, 3) for p in range(look.paints)]
        mirrors[slot] = [ramp(x, px[0] @ LUM) for x in px], min(0.82, (px[0] @ LUM).mean() / 100)
    for g, name in enumerate(look.painted):
        size = look.texture_size['close'][g]
        x = Texels(low, g, size * over, first)
        pane, inner = np.array([p.material == 'visor' for p in kits[1].parts])[x.part], depth_inside(x)      # the light is painted, not looked up
        hit, weight = np.full(len(x.p), -1), np.zeros((len(x.p), 3))
        for n in sorted({kits[1].parts[i].node for i in np.unique(x.part)}):
            m = np.isin(x.part, [i for i, p in enumerate(kits[1].parts) if p.node == n])
            k = np.nonzero((node == n) & ~shines)[0]                          # nothing beside a light takes its red
            _, t, w = soft_raster.cast(x.p[m] + x.n[m] * 4.8, -x.n[m], tri[k], 8.5)
            hit[m] = np.where(t >= 0, k[t], -1)
            weight[m] = w
        ok = hit >= 0
        q, w = hit[ok], weight[ok]
        uv = np.einsum('pk,pkc->pc', w, pc['uv'][q])
        there = unit(np.einsum('pk,pkc->pc', w, pc['n'][pc['f'][q]]))
        there_at = np.einsum('pk,pkc->pc', w, pc['v'][pc['f'][q]])
        dark = np.ones(len(q))                                               # a mirror has no painted shadow of its own
        k = np.isin(pc['group'][q], list(mirrors))
        dark[k] = occlusion(tri, there_at[k], there[k], directions=96)
        # the engine lights the coarse face; what the fine one catches more or less than that goes into the picture
        light = lambda n: 0.62 + 0.38 * np.clip(n @ unit(np.array([0.1, 0.0, 1.0])), -0.6, 1)
        relief = np.clip(light(there) / light(x.n[ok]), 0.6, 1.5)
        for (kind, f), big in pictures.items():
            if kind != name:
                continue
            c = np.full((len(x.p), 3), np.nan)
            texel = np.zeros((len(q), 3))
            for gg, group in enumerate(look.painted):
                k = pc['group'][q] == gg
                src = big if group == name else pictures[group, 0]
                blurred = gaussian_filter(src, (0.7, 0.7, 0))
                s = src.shape[0]
                texel[k] = np.stack([map_coordinates(blurred[..., ch], [uv[k, 1] * s - 0.5, uv[k, 0] * s - 0.5], order=1, mode='nearest') for ch in range(3)], 1)
            for slot, (r, tone) in mirrors.items():
                k = pc['group'][q] == slot
                if k.any():                                                   # its tone, a glint, and the dark between two tubes or fingers
                    l = tone * (102 + 34 * there[k, 2] + 70 * np.exp(-((there[k, 2] - 0.3) / 0.16) ** 2))
                    l *= np.clip(0.12 + 1.15 * dark[k] ** 1.3, 0, 1.1)
                    texel[k] = np.stack([np.interp(l, np.arange(256), r[f if name == 'body' else 0][:, ch]) for ch in range(3)], 1)
            c[ok] = texel * relief[:, None]
            c[pane] = lamp(lamps[f % len(lamps)], inner[pane])
            filled = np.zeros(x.mask.shape, bool)
            filled[x.mask] = ok
            img = np.zeros((*x.mask.shape, 3))
            img[filled] = np.clip(c[ok], 0, 255)
            img = fill_gutters(img, filled)
            img = np.asarray(Image.fromarray(img.astype(np.uint8)).resize((size, size), Image.BOX), float)
            sharp = img + 0.35 * (img - gaussian_filter(img, (0.8, 0.8, 0)))
            save(sharp, f'{out}/close_{name}{f}.png')
