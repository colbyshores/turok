//------------------------------------------------------------------------
// BOOT.C - Written by Biscuit. This is the bootstrap loader for the remaining
// game code. It will first, load in 8 bytes from the start of main game code
// to the correct place. If it does not have the RNC2 header, it will load the full
// code amount defined by _codeSegmentRomEnd - _codeSegmentRomStart to the location
// _codeSegmentStart. If the RNC header is present, the second word defines the size
// of the compressed data block and that is loaded to _codeSegmentStart at which point
// it will be RNC decompressed. Once this is done. The entrypoint boot is called.
// Note:
// This section of code is seperate from the main game code but may include some
// functions required by the main game but cannot utilize ANY function calls from the
// main game since that code has not yet been loaded.
//

#include "stdafx.h"
#include "tengine.h"

#include "debug.h"


extern void boot(void);
extern u8 _codeSegmentStart[];
extern u8 _codeSegmentEnd[];
extern u8 _codeSegmentDataStart[];
extern u8 _codeSegmentDataEnd[];
extern u8 _codeSegmentRomStart[];
extern u8 _codeSegmentRomEnd[];
extern u8 _codeSegmentBssStart[];
extern u8 _codeSegmentBssEnd[];

extern u8 _mempoolSegmentStart[];
extern u8 _mempoolSegmentEnd[];


