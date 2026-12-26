#ifndef __ADPCM2_H__
#define	__ADPCM2_H__
//*****************************************************************************
//	ADPCM.H
//*****************************************************************************

//*****************************************************************************
//	Defines
//*****************************************************************************

//---	The number of available filters
#define	MAX_FILTERS	4

//---	Coefficients for the various Filter types
#define	F0CA	0
#define	F0CB	0
#define	F1CA	0.9375
#define	F1CB	0
#define	F2CA	1.90625
#define	F2CB	-0.9375
#define	F3CA	1.796875
#define	F3CB	-0.8125

#define	BLOCK		4 					// Block Size for ADPCM Data
#define	BITS		3					// Number of Bits / Sample to use in Encoding

#define	BITM		((1<<BITS)-1)		// BitMask from BITS
#define	BIT_SIGN	(1<<(BITS-1))		// Position of Sign Bit


//*****************************************************************************
//	Prototypes
//*****************************************************************************

extern s32		adpcmGetBufferSize(s32 NumSignals, s32 SampleLen) ;

extern s32		adpcmEncode (u8 *ADPCMBuffer, s16 **RawBuffers, s32 NumSignals, s32 SampleLen) ;
extern s32		adpcmDecode (s16 **RawBuffers, u8 *ADPCMBuffer, s32 NumSignals, s32 MaxSamples) ;

#endif /*__ADPCM2_H__*/
