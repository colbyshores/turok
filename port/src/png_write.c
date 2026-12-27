/* png_write.c -- write an RGBA8 picture as a PNG (png_write.h). The pixels are stored, not compressed, so the file
 * needs no library and two equal pictures are equal files. */
#if !defined(PLATFORM_3DS)
#include "png_write.h"
#include "turok_crc32.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t) (v >> 24); p[1] = (uint8_t) (v >> 16); p[2] = (uint8_t) (v >> 8); p[3] = (uint8_t) v;
    return p + 4;
}

/* One chunk. `buf` holds the four letters of its type, then `len` bytes. */
static void chunk(FILE *f, const uint8_t *buf, size_t len)
{
    uint8_t b[4];
    be32(b, (uint32_t) len);
    fwrite(b, 1, 4, f);
    fwrite(buf, 1, 4 + len, f);
    be32(b, turokCrc32(buf, 4 + len));
    fwrite(b, 1, 4, f);
}

int png_write(const char *path, const uint8_t *rgba, int w, int h)
{
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    const size_t row = (size_t) w * 4, raw = (size_t) h * (1 + row);
    uint8_t head[4 + 13] = { 'I', 'H', 'D', 'R' }, *z, *p;
    uint32_t a = 1, b = 0;                       /* zlib's Adler-32 of the raw rows */
    size_t left = 0, done = 0, i;
    int y;
    FILE *f;
    if (w <= 0 || h <= 0) return -1;
    z = (uint8_t *) malloc(4 + 2 + raw + (raw / 65535 + 1) * 5 + 4);
    f = z ? fopen(path, "wb") : NULL;
    if (!f) { free(z); return -1; }
    be32(be32(head + 4, (uint32_t) w), (uint32_t) h);
    head[12] = 8; head[13] = 6;                  /* 8 bits a channel, RGBA */
    memcpy(z, "IDAT\x78\x01", 6);
    p = z + 6;
    for (y = h - 1; y >= 0; y--) {               /* a row: the filter byte 0, then the pixels */
        for (i = 0; i <= row; i++) {
            const uint8_t v = i ? rgba[(size_t) y * row + i - 1] : 0;
            if (!left) {                         /* a stored deflate block of up to 65535 bytes */
                left = raw - done < 65535 ? raw - done : 65535;
                *p++ = done + left == raw;
                *p++ = (uint8_t) left;  *p++ = (uint8_t) (left >> 8);
                *p++ = (uint8_t) ~left; *p++ = (uint8_t) (~left >> 8);
            }
            *p++ = v; left--; done++;
            a = (a + v) % 65521; b = (b + a) % 65521;
        }
    }
    p = be32(p, (b << 16) | a);
    fwrite(sig, 1, sizeof sig, f);
    chunk(f, head, 13);
    chunk(f, z, (size_t) (p - z) - 4);
    chunk(f, (const uint8_t *) "IEND", 0);
    free(z);
    return fclose(f) ? -1 : 0;
}
#endif /* !PLATFORM_3DS */
