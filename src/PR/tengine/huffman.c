/*----------------------------------------------------------------------------
 * PROPACK Unpacker 'C' Source Code
 *
 * Copyright (c) 1995 Rob Northen Computing, UK. All Rights Reserved.
 *
 * File: HUFFMAN.C
 *
 * Date: 07-APR-95
 *----------------------------------------------------------------------------*/

#include "stdafx.h"
#include "pp.h"

BYTE BitBuffBits,
     *InputPtr,
     *OutputPtr;

WORD FirstEntry,
	 SecondEntry;

huffman RawHuffmanTable[16],
		PosHuffmanTable[16],
		LenHuffmanTable[16];

void InitHuffmanTable(HUFFMAN_tableptr Table, BYTE TableSize);
void MakeHuffmanCodes(HUFFMAN_tableptr Table, BYTE n);
ULONG SwapBits(ULONG InBits, BYTE n);

void InitHuffmanTable(HUFFMAN_tableptr Table, BYTE TableSize)
{
    while (TableSize--) {
        Table->Frequency = 0;
        Table->EntryPtr = USHRT_MAX;
        Table->Code = 0;
        Table->CodeLen = 0;
        Table++;
    }
}

void MakeHuffmanCodes(HUFFMAN_tableptr Table, BYTE n)
{
    WORD huff_bits = 1,
         i;

    ULONG huff_code = 0,
         huff_base = 0x80000000;

    HUFFMAN_tableptr tableptr;

    while (huff_bits <= 16) {
		tableptr = Table;
        for (i = 0; i < n; i++) {
            if (tableptr->CodeLen == huff_bits) {
                tableptr->Code = SwapBits(huff_code / huff_base, huff_bits);
                huff_code += huff_base;
            }
            tableptr++;
        }
        huff_bits++;
        huff_base >>= 1;
    }
}


ULONG SwapBits(ULONG InBits, BYTE n)
{
	ULONG OutBits = 0;

	while (n--) {
        OutBits <<= 1;
        if (InBits & 1)
            OutBits |= 1;
        InBits >>= 1;
    }

    return OutBits;
}


