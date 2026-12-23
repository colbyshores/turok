"""Reader for actor_dump's obj_NNNN.bin, and the engine's pose arithmetic (romstruc.c CGameObjectInstance__DoDrawWalk).

Matrices are numpy 4x4 in the engine's row-vector convention: point' = point @ local @ parent."""
import struct
import numpy as np

FLAT, SELF_ILLUM, TWO_SIDED, TEXTURE_MAP, REFLECT, DECAL, PRELIT, MASK, TRANSPARENT, INTERSECT, PSEUDO, MIRROR, SHADE_ALPHA = \
    (1 << i for i in range(13))
NO_TEXTURE = 0xffffffff


class Section:
    __slots__ = ('texset', 'flags', 'color', 'black', 'mult', 'pos', 'uv', 'normal', 'alpha', 'tris')


class Node:
    __slots__ = ('children', 'part_index', 'parts')


class Anim:
    __slots__ = ('type', 'frames', 'pos', 'rot', 'moves')     # pos [node][frame][3], rot [node][frame][4] = x y z t


class Actor:
    """nodes, anims, parent (node index or -1), order (depth first, as the engine draws)."""

    def __init__(self, path):
        self.b, self.o = open(path, 'rb').read(), 0
        if self._u() != 0x31524341:
            raise ValueError(f'{path}: not an actor_dump file')
        self.nodes = [self._node() for _ in range(self._u())]
        self.anims = [self._anim() for _ in range(self._u())]
        if self.o != len(self.b):
            raise ValueError(f'{path}: {len(self.b) - self.o} bytes left over')
        del self.b
        self.parent, self.order = [-1] * len(self.nodes), []
        if self.nodes:
            self._walk(0)

    def _walk(self, n):
        if n in self.order:
            raise ValueError(f'node {n} is reached twice')
        self.order.append(n)
        for c in self.nodes[n].children:
            self.parent[c] = n
            self._walk(c)

    def _u(self):
        v = struct.unpack_from('<I', self.b, self.o)[0]
        self.o += 4
        return v

    def _arr(self, dtype, n):
        a = np.frombuffer(self.b, dtype, n, self.o)
        self.o += a.nbytes
        return a

    def _node(self):
        n = Node()
        n.children = self._arr('<u4', self._u()).tolist()
        n.part_index = self._arr('<u4', self._u()).tolist()
        n.parts = [[self._section() for _ in range(self._u())] for _ in range(self._u())]
        return n

    def _section(self):
        s = Section()
        s.texset, s.flags = self._u(), self._u()
        s.color, s.black = self._arr('u1', 4), self._arr('u1', 4)
        s.mult = (self._u(), self._u())
        v = self._arr(np.dtype([('p', '<i2', 3), ('t', '<i2', 2), ('n', 'i1', 3), ('a', 'u1')]), self._u())
        s.pos, s.uv, s.normal, s.alpha = v['p'], v['t'], v['n'], v['a']
        s.tris = self._arr('<u2', self._u()).reshape(-1, 3)
        return s

    def _anim(self):
        a = Anim()
        a.type, a.frames = self._u(), self._u()
        a.pos, a.rot, a.moves = [], [], []
        for _ in self.nodes:
            a.moves.append(bool(self._u()))
            a.pos.append(self._arr('<f4', 3 * a.frames).reshape(-1, 3))
            a.rot.append(self._arr('<i2', 4 * a.frames).reshape(-1, 4) / 32767.0)
        return a

    def part(self, node, model):
        """The sections CGeometry__DrawPart draws for a model index (its modulo rule included)."""
        n = self.nodes[node]
        return n.parts[n.part_index[model % len(n.part_index)]] if n.part_index and model >= 0 else []

    def joints_between(self, a, b):
        """How many joints apart two nodes are in the tree."""
        up = []
        while a >= 0:
            up.append(a)
            a = self.parent[a]
        n = 0
        while b not in up:
            b, n = self.parent[b], n + 1
        return n + up.index(b)

    def pose(self, anim, frame, root_xz=False):
        """World matrix of every node. The root's x and y are dropped as the engine drops them (its RemoveRootXZ)."""
        out = [None] * len(self.nodes)
        for n in self.order:
            m = np.eye(4)
            m[:3, :3] = quat_matrix(anim.rot[n][frame])
            m[3, :3] = anim.pos[n][frame]
            if n == 0 and not root_xz:
                m[3, 0] = m[3, 1] = 0
            out[n] = m if self.parent[n] < 0 else m @ out[self.parent[n]]
        return out


def quat_matrix(q):
    """CQuatern__ToMatrix (quatern.c), row-vector convention."""
    x, y, z, w = np.asarray(q, float) / max(np.linalg.norm(q), 1e-9)
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)],
                     [2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)],
                     [2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)]])
