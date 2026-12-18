/* turok_cvt.h -- float to 16-bit integer conversion with the N64's result on every target.
 *
 * The N64 converts with trunc.w.s and stores the low halfword, and the 3DS with vcvt.s32.f32 and
 * sxth: a value outside -32768..32767 wraps modulo 65536. The 32-bit x86 PC build does float math
 * on the x87, where a direct (short) cast is a single FISTP to a 16-bit destination, and every
 * out-of-range value becomes -32768 instead. Code that relies on the wrap (the sky's texture
 * coordinates, the envelope rate's fraction word) then gets a different number on the PC only.
 *
 * Converting through int keeps the wrap on all three targets: the 32-bit FISTP holds the value and
 * the narrowing keeps its low halfword. On the N64 and the 3DS the generated code is unchanged.
 * tools/fcast_census.sh finds a conversion that still overflows. */
#ifndef TUROK_CVT_H
#define TUROK_CVT_H

#define TUROK_F2S16(f) ((short) (int) (f))

#endif
