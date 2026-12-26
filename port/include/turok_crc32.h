/* turok_crc32.h -- CRC-32 as zlib computes it: what every pack's tables and entries carry (crc32.c). */
#ifndef TUROK_CRC32_H
#define TUROK_CRC32_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

uint32_t turokCrc32(const uint8_t *p, size_t n);

#ifdef __cplusplus
}
#endif

#endif
