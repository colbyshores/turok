// defs.h

#ifndef _INC_DEFS
#define _INC_DEFS

/////////////////////////////////////////////////////////////////////////////
// settings

#define	ENGLISH



#define 	FIFO_SIZE			0x10000	// must be at least 0x100 (256 bytes)

//												// and branch to geometry list for each node
#define	LINELIST_LEN		2048
/* The N64's display list budget. Nothing is written into these lists. */
#define	GLIST_LEN			(16384 - LINELIST_LEN)

#define	FRAME_FPS			15					// 3D anim playback fps

#define	REFRESHES_TO_FRAME_INC(nRefreshes, RefreshRate) (((nRefreshes)*FRAME_FPS)/RefreshRate)
#define	FRAME_INC_TO_SECONDS(frameInc) ((frameInc)*(1.0/FRAME_FPS))

#define	SECONDS_TO_FRAMES(secs)		((secs)*FRAME_FPS)
#define	DISPLAY_LIST_RESERVE_FRONTEND		3000


#define	COLLISION_MAX_INSTANCES	1024
/* The actors that run AI, receive events and are drawn. CScene__AddActiveAnimInstance leaves out what does
 * not fit, and an actor left out cannot be hit. The N64 had 64; with more of the level awake a crowded place
 * needs more. */
#if defined(PLATFORM_3DS)
#define	MAX_ACTIVE_ANIM_INSTANCES	128
#else
#define	MAX_ACTIVE_ANIM_INSTANCES	256
#endif
#define	STATICEVENTS_MAX_INSTANCES 64

/* the leaked source has a debug value of 2 here: with it a shot's muzzle flash evicts the bullet */
#define	PARTICLES_MAX_COUNT		128

/* The as-leaked value (32) is far too small: the now-active player + enemy skeletons need ~15
 * matrices each, so a couple of animated objects exhaust the per-frame pool. On the host we have
 * RAM to spare — give a generous budget so every animated object gets a valid matrix table
 * (objects past the pool got a NULL table and were silently skipped / drew stale). */
#define	MATTABLE_MATRICES			4096

#define	MAX_TRANSPARENT_INSTANCES	64

#define	TUROK_HEIGHT 		6.0
#define	TUROK_EYE_HEIGHT	(0.9*TUROK_HEIGHT)

#define	COLLISION_GREASE_FACTOR	0.25
#define	NEWGROUNDROT_FACTOR		0.125
#define	NEWSHADOWROT_FACTOR		0.4

#define	WORLD_LIMIT					(1400*SCALING_FACTOR)

/////////////////////////////////////////////////////////////////////////////
// custom render modes

// gouraud shading in primitive color

// like G_CC_DECALRGBA but multiplies alpha by primitive alpha
#define	G_CC_ROB_DECALRGBA_PRIMALPHA					\
		0, 0, 0, TEXEL0,										\
		TEXEL0, 0, PRIMITIVE, 0

// texture intensity determines color between primitive and environment colors
// alpha equals texture alpha multiplied by primitive alpha
#define	G_CC_ROB_PSEUDOCOLOR_PRIMALPHA				\
		PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT,	\
		TEXEL0, 0, PRIMITIVE, 0

// used for shadow
#define	G_CC_ROB_BLACK_PRIMALPHA						\
		0, 0, 0, 0,												\
		TEXEL0, 0, PRIMITIVE, 0

/////////////////////////////////////////////////////////////////////////////
// types

#define TRUE	1
#define FALSE	0

#define BOOL	int
#define BYTE	unsigned char
#define DWORD	unsigned long
#define WORD	unsigned short
#define INT32  signed long
#define UINT32 unsigned long
#define UINT	unsigned long

#define FLOAT	float
#define UINT16 unsigned short
#define INT16	signed short
#define INT8	signed char
#define UINT8	unsigned char

/////////////////////////////////////////////////////////////////////////////
// macros

#define CYCLES_TO_NSEC	OS_CYCLES_TO_NSEC

extern DWORD		frame_number;

#define max(a, b)  MAX(a, b)
#define min(a, b)  MIN(a, b)
#define abs(n) (((n) < 0) ? -(n) : (n))
#define fabs(n) abs(n)
#define sqrt(n) sqrtf(n)
#define sin(n) sinf(n)
#define cos(n) cosf(n)
#define floor(n) ((n >= 0) ? ((int)(n)) : ((((int)(n)) == n) ? ((int)(n)) : (((int)(n)) - 1)))
#define ceil(n) ((n <= 0) ? ((int)(n)) : ((((int)(n)) == n) ? ((int)(n)) : (((int)(n)) + 1)))
int BinarySearch(DWORD Keys[], int nItems, DWORD SearchKey);
BOOL BinaryRange(DWORD Keys[], int nItems, DWORD SearchKey, int *pFirst, int *pLast);
int GetBitStreamSize(int nBits);
BOOL GetBitStreamFlag(BYTE Bits[], int nBit);
void SetBitStreamFlag(BYTE Bits[], int nBit, BOOL Set);

#define ANGLE_PI				3.14159265358979323846f
#define ANGLE_DTOR(deg)	   ((deg)*(ANGLE_PI/180.0f))
#define ANGLE_RTOD(radian) (((radian)*180.0f)/ANGLE_PI)
#define ANGLE_COS_60			0.5f
#define ANGLE_LEDGE_COSINE ANGLE_COS_60
#define SQR(a)					((a) * (a))

#define INVERSE_SQR_TWEEN(t) 	(1.0f - ((1.0f-(t))*(1.0f-(t))))
#define COSINE_TWEEN(Tween)	(0.5f - (cos((Tween) * ANGLE_PI) / 2.0f))


#define CQuatern__Blend(pqThis, u, pqA, pqB) CQuatern__BlendThreshold(pqThis, u, pqA, pqB)

// replace with OS_K0_TO_PHYSICAL(p) if appropriate
#define RSP_ADDRESS(p) (p)
#define RDP_ADDRESS(p) (p)

#define RANDOM(range)		 (RandomSwapWord() % (range))
#define SOUND_RANDOM(range) (SoundRandomSwapWord() % (range))

// fxmode constants
#define	MIN_COL		0
#define	MAX_COL		255

#define	MIN_OPAQ		0
#define	MAX_OPAQ		255

#define	MIN_TRANS	255
#define	MAX_TRANS	0



/////////////////////////////////////////////////////////////////////////////
#endif // _INC_DEFS
