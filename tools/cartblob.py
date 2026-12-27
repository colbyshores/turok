"""Reads the cart data inside the retail ROM: the block directories (CIndexedSet, CUnindexedSet) and the RNC packed
blocks. The decoder is a port of src/PR/tengine/unpack.c."""
import struct

ROM_CART_OFFSET = 0x1F00
ROM_CART_SIZE = 6489336


class RncError(Exception):
    pass


class RncDecoder:
    """Decodes one RNC block starting at `off` inside `data` (method 1 or 2).

    The bit-buffer refill in InputBitsM1 matches the *PC port* semantics: the
    runtime routes `*((ULONG*)InputPtr)` through `turok_rd_u32`, i.e. a native
    little-endian 4-byte read, so the port only decodes correctly with that
    byte order. We replicate the port (the ground-truth decoder) exactly.
    """

    def __init__(self, data, off):
        self.d = data
        if data[off:off + 3] != b"RNC":
            raise RncError("no RNC signature at %d" % off)
        self.method = data[off + 3]
        self.usize = struct.unpack_from(">I", data, off + 4)[0]
        self.csize = struct.unpack_from(">I", data, off + 8)[0]
        self.dataoff = off + 18
        self.inp = self.dataoff
        self.bitbuff = 0
        self.bitbits = 0

    # -- raw byte / dword readers (bounded, zero-padded at EOF) -------------
    def _byte(self, i):
        return self.d[i] if 0 <= i < len(self.d) else 0

    def _rd32le(self, i):
        return (self._byte(i) | (self._byte(i + 1) << 8)
                | (self._byte(i + 2) << 16) | (self._byte(i + 3) << 24))

    # -- bit readers --------------------------------------------------------
    def input_bits_m1(self, n):
        bits = 0
        mask = 1
        while n > 0:
            n -= 1
            if self.bitbits == 0:
                self.bitbuff = self._rd32le(self.inp)
                self.inp += 2
                self.bitbits = 16
            if self.bitbuff & 1:
                bits |= mask
            mask <<= 1
            self.bitbuff >>= 1
            self.bitbits -= 1
        return bits

    def input_bits_m2(self, n):
        bits = 0
        while n > 0:
            n -= 1
            if self.bitbits == 0:
                self.bitbuff = self._byte(self.inp)
                self.inp += 1
                self.bitbits = 8
            bits <<= 1
            if self.bitbuff & 0x80:
                bits += 1
            self.bitbuff = (self.bitbuff << 1) & 0xFFFFFFFF
            self.bitbits -= 1
        return bits

    # -- Huffman (huffman.c) ------------------------------------------------
    @staticmethod
    def _new_table():
        # [Frequency, EntryPtr, Code, CodeLen]
        return [[0, 0xFFFF, 0, 0] for _ in range(16)]

    @staticmethod
    def _swap_bits(v, n):
        o = 0
        while n > 0:
            n -= 1
            o <<= 1
            if v & 1:
                o |= 1
            v >>= 1
        return o

    def _make_codes(self, table, n):
        huff_bits = 1
        huff_code = 0
        huff_base = 0x80000000
        while huff_bits <= 16:
            for i in range(n):
                t = table[i]
                if t[3] == huff_bits:
                    t[2] = self._swap_bits(huff_code // huff_base, huff_bits)
                    huff_code += huff_base
            huff_bits += 1
            huff_base >>= 1

    def _input_huffman_table(self, table):
        for t in table:
            t[0], t[1], t[2], t[3] = 0, 0xFFFF, 0, 0
        n = self.input_bits_m1(5)
        if n != 0:
            n = min(n, 16)
            for i in range(n):
                table[i][3] = self.input_bits_m1(4)
            self._make_codes(table, n)

    def _input_value(self, table):
        idx = 0
        bits = 0
        while True:
            if idx >= 16:
                raise RncError("huffman table walk overran 16 entries")
            t = table[idx]
            if t[3] != 0 and (self.bitbuff & ((1 << t[3]) - 1)) == t[2]:
                break
            idx += 1
            bits += 1
        self.input_bits_m1(t[3])
        if bits < 2:
            return bits
        return self.input_bits_m1(bits - 1) | (1 << (bits - 1))

    # -- methods ------------------------------------------------------------
    def _unpack_m1(self):
        self.input_bits_m1(2)  # lock and key bits
        out = bytearray()
        while len(out) < self.usize:
            raw = self._new_table()
            pos = self._new_table()
            ln = self._new_table()
            self._input_huffman_table(raw)
            self._input_huffman_table(pos)
            self._input_huffman_table(ln)
            loop = self.input_bits_m1(16)
            while True:
                # Start: raw copy
                L = self._input_value(raw)
                for _ in range(L):
                    out.append(self._byte(self.inp))
                    self.inp += 1
                # refill: merge leftover low bits with the next 3 bytes
                leftover = self.bitbuff & ((1 << self.bitbits) - 1) if self.bitbits > 0 else 0
                val = ((self._byte(self.inp + 2) << 16) | (self._byte(self.inp + 1) << 8)
                       | self._byte(self.inp))
                self.bitbuff = ((val << self.bitbits) + leftover) & 0xFFFFFFFF
                loop -= 1
                if loop == 0:
                    break
                # Again: back-reference copy
                P = len(out) - (self._input_value(pos) + 1)
                L = self._input_value(ln) + 2
                for _ in range(L):
                    out.append(out[P])
                    P += 1
        return bytes(out)

    def _input_len_m2(self):
        L = self.input_bits_m2(1) + 4
        if self.input_bits_m2(1) == 0:
            return L
        return ((L - 1) << 1) + self.input_bits_m2(1)

    def _input_pos_m2(self):
        P = 0
        if self.input_bits_m2(1):
            P = self.input_bits_m2(1)
            if self.input_bits_m2(1):
                P = ((P << 1) + self.input_bits_m2(1)) | 4
                if self.input_bits_m2(1) == 0:
                    P = (P << 1) + self.input_bits_m2(1)
            elif P == 0:
                P = self.input_bits_m2(1) + 2
        v = (P << 8) + self._byte(self.inp) + 1
        self.inp += 1
        return v

    def _copy_back(self, out, dist, n):
        src = len(out) - dist
        if src < 0:
            raise RncError("back-ref before start of output (dist %d, have %d)"
                           % (dist, len(out)))
        for _ in range(n):
            out.append(out[src])
            src += 1

    def _unpack_m2(self):
        self.input_bits_m2(2)  # lock and key bits
        out = bytearray()
        while len(out) < self.usize:
            while True:
                while self.input_bits_m2(1) == 0:
                    out.append(self._byte(self.inp))
                    self.inp += 1
                if self.input_bits_m2(1):
                    if self.input_bits_m2(1) == 0:
                        L = 2
                        P = self._byte(self.inp) + 1
                        self.inp += 1
                    else:
                        if self.input_bits_m2(1) == 0:
                            L = 3
                        else:
                            L = self._byte(self.inp) + 8
                            self.inp += 1
                            if L == 8:
                                break
                        P = self._input_pos_m2()
                    self._copy_back(out, P, L)
                else:
                    L = self._input_len_m2()
                    if L == 9:
                        L = (self.input_bits_m2(4) << 2) + 12
                        for _ in range(L):
                            out.append(self._byte(self.inp))
                            self.inp += 1
                    else:
                        self._copy_back(out, self._input_pos_m2(), L)
            self.input_bits_m2(1)
        return bytes(out)

    def unpack(self):
        if self.method == 0:
            return self.d[self.dataoff:self.dataoff + self.usize]
        if self.method == 1:
            return self._unpack_m1()
        if self.method == 2:
            return self._unpack_m2()
        raise RncError("unknown RNC method %d" % self.method)


def rnc_block_at(data, off):
    """Return (payload_bytes, method) for whatever sits at `off`.

    Handles RNC-compressed blocks (method 0/1/2) and already-raw indexed sets
    (a block the authoring tool left uncompressed).
    """
    if data[off:off + 3] == b"RNC" and data[off + 3] in (0, 1, 2):
        dec = RncDecoder(data, off)
        return dec.unpack(), dec.method
    return None, None  # caller treats as raw


def be32(b, o):
    return struct.unpack_from(">I", b, o)[0]


def iset_header(block):
    """Decode a CIndexedSet header: (blockCount, offsets[blockCount+1])."""
    cnt = be32(block, 0)
    if cnt < 0 or 4 + 4 * (cnt + 1) > len(block) + 8:
        raise RncError("implausible indexed-set blockCount %d" % cnt)
    offs = [be32(block, 4 + 4 * i) for i in range(cnt + 1)]
    return cnt, offs


def uset_header(block):
    """Decode a CUnindexedSet header: (blockSize, blockCount)."""
    return be32(block, 0), be32(block, 4)
