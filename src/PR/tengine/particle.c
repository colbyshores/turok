// particle.c
//

#include "stdafx.h"
#include "particle.h"
#include "tengine.h"
#include "tmove.h"
#include "cartdir.h"
#include "audio.h"
#include "sfx.h"
#include "regtype.h"
#include "scene.h"
#include "aidoor.h"
#include "boss.h"
#include "fx.h"

#include "debug.h"
#ifdef PLATFORM_PORT
#include "turok_fx.h"       /* the heat warp's particle classification (seam 6) */
#include "turok_german.h"
#endif

/* Todo 9 (GBI-free): matrix/pop emits. DL=1 keeps the GBI word (the walk feeds the
 * native stack); DL=0 feeds the native stack directly at build time and each staged
 * draw snapshots its MP at stage time. Flags are the build's G_MTX_* == native flags
 * (tools/check_gbi_flags.sh). The address argument is the RAW host pointer (the feed
 * decodes the Mtx bytes now); the DL form re-wraps it in RSP_ADDRESS. */
#ifdef PLATFORM_PORT
#define TUROK_MATRIX(pp, a, f)      turok_native_walk_matrix_n64((int)(f), (const void *)(a))
#define TUROK_POP_MATRIX(pp)        turok_native_walk_pop()
#else
#define TUROK_MATRIX(pp, a, f)      gSPMatrix((*(pp))++, RSP_ADDRESS(a), (f))
#define TUROK_POP_MATRIX(pp)        gSPPopMatrix((*(pp))++, G_MTX_MODELVIEW)
#endif



/////////////////////////////////////////////////////////////////////////////
// Angle defines for a pentagon
/////////////////////////////////////////////////////////////////////////////
#define COS0	1
#define COS72	0.3090169f
#define COS144	-0.8090169f
#define COS216	-0.8090169f
#define COS288	0.3090169f

#define SIN0	0
#define SIN72	0.9510565f
#define SIN144	0.5877852f
#define SIN216	-0.5877852f
#define SIN288	-0.9510565f


/////////////////////////////////////////////////////////////////////////////
// Tek arrow swoosh
/////////////////////////////////////////////////////////////////////////////

// Arrow
CSwooshEdgeVertexInfo ExploArrowSwooshVertices[] =
{
	// Cross line 1
	// Pos							Color					Alpha
	{{{-1,		0,			0}, {100,100,255},	MAX_OPAQ/4},	// Start
	 {{0,			0,			0}, {0,	0,	 255}, 	MIN_OPAQ}},		// end

	{{{1,			0,			0}, {100,100,255},	MAX_OPAQ/4},	// Start
	 {{0,			0,			0}, {0,	0,	 255}, 	MIN_OPAQ}},		// end

	// Cross line 2
	// Pos							Color					Alpha
	{{{0,			-1,		0}, {100,100,255},	MAX_OPAQ/4},	// Start
	 {{0,			0,			0}, {0,	0,	 255}, 	MIN_OPAQ}},		// end

	{{{0,			1,			0}, {100,100,255},	MAX_OPAQ/4},	// Start
	 {{0,			0,			0}, {0,	0,	 255}, 	MIN_OPAQ}},		// end
} ;

CSwooshInfo ExploArrowSwoosh1Info =
{
	SECONDS_TO_FRAMES(4),			// Total time on screen
	SECONDS_TO_FRAMES(3),			// Total time before fade swoosh out
	SECONDS_TO_FRAMES(1), 			// Total edge life time
	0,										// Object node
	0.2f,									// Scale
	NULL,									// General flags
	2,										// No of edge vertices
	&ExploArrowSwooshVertices[0]	// Edge vertices
} ;

CSwooshInfo ExploArrowSwoosh2Info =
{
	SECONDS_TO_FRAMES(4),			// Total time on screen
	SECONDS_TO_FRAMES(3),			// Total time before fade swoosh out
	SECONDS_TO_FRAMES(1), 			// Total edge life time
	0,										// Object node
	0.2f,									// Scale
	NULL,									// General flags
	2,										// No of edge vertices
	&ExploArrowSwooshVertices[2]	// Edge vertices
} ;


/////////////////////////////////////////////////////////////////////////////
// Chrono swoosh
/////////////////////////////////////////////////////////////////////////////

CSwooshEdgeVertexInfo ChronoSwooshVertices[] =
{
	// Outer pentagon
	// Pos									Color					Alpha
	{{{COS0*1,		SIN0*1,		0}, {100,100,255},	MAX_OPAQ/4},	// Start
	 {{COS0*0,		SIN0*0,		0}, {0,	0,	50},		MIN_OPAQ}},		// end

	{{{COS72*1,		SIN72*1,		0}, {100,100,255},	MAX_OPAQ/4},	// Start
	 {{COS72*0, 	SIN72*0,		0}, {0,	0,	50},		MIN_OPAQ}},		// end

	{{{COS144*1,	SIN144*1,	0}, {100,100,255},	MAX_OPAQ/4},	// Start
	 {{COS144*0,	SIN144*0,	0}, {0,	0,	50},		MIN_OPAQ}},		// end

	{{{COS216*1, 	SIN216*1,	0}, {100,100,255},	MAX_OPAQ/4},	// Start
	 {{COS216*0,	SIN216*0,	0}, {0,	0,	50},		MIN_OPAQ}},		// end

	{{{COS288*1, 	SIN288*1,	0}, {100,100,255},	MAX_OPAQ/4},	// Start
	 {{COS288*0,	SIN288*0,	0}, {0,	0,	50},		MIN_OPAQ}},		// end

	// Inner pentagon
	// Pos									Color					Alpha
	{{{COS0*1,		SIN0*1,		0}, {255,255,255},	MAX_OPAQ/2},	// Start
	 {{COS0*0,		SIN0*0,		0}, {255,255,255},	MIN_OPAQ}},		// end

	{{{COS72*1,		SIN72*1,		0}, {255,255,255},	MAX_OPAQ/2},	// Start
	 {{COS72*0, 	SIN72*0,		0}, {255,255,255},	MIN_OPAQ}},		// end

	{{{COS144*1,	SIN144*1,	0}, {255,255,255},	MAX_OPAQ/2},	// Start
	 {{COS144*0,	SIN144*0,	0}, {255,255,255},	MIN_OPAQ}},		// end

	{{{COS216*1, 	SIN216*1,	0}, {255,255,255},	MAX_OPAQ/2},	// Start
	 {{COS216*0,	SIN216*0,	0}, {255,255,255},	MIN_OPAQ}},		// end

	{{{COS288*1, 	SIN288*1,	0}, {255,255,255},	MAX_OPAQ/2},	// Start
	 {{COS288*0,	SIN288*0,	0}, {255,255,255},	MIN_OPAQ}},		// end
} ;


CSwooshInfo ChronoSwoosh1Info =
{
	SECONDS_TO_FRAMES(6),		// Total time on screen
	SECONDS_TO_FRAMES(4),		// Total time before fade swoosh out
	SECONDS_TO_FRAMES(1),		// Total edge life time
	0,									// Object node
	1.0f,								// Scale
	SWOOSH_CLOSE_EDGES,			// General flags
	5,									// No of edge vertices
	&ChronoSwooshVertices[0]	// Edge vertices
} ;

CSwooshInfo ChronoSwoosh2Info =
{
	SECONDS_TO_FRAMES(6),		// Total time on screen
	SECONDS_TO_FRAMES(4),		// Total time before fade swoosh out
	SECONDS_TO_FRAMES(1),		// Total edge life time
	0,									// Object node
	0.5f,								// Scale
	SWOOSH_CLOSE_EDGES,			// General flags
	5,									// No of edge vertices
	&ChronoSwooshVertices[5]	// Edge vertices
} ;

/////////////////////////////////////////////////////////////////////////////
// Campaigner big  Swoosh
/////////////////////////////////////////////////////////////////////////////


CSwooshEdgeVertexInfo CampSwooshVertices[] =
{
	// Cross line 1
	// Pos							Color					Alpha
	{{{-1,		0,			0}, {255,240,200},	MAX_OPAQ/2},	// Start
	 {{0,			0,			0}, {0,	0,	 0}, 	MIN_OPAQ}},		// end

	{{{1,			0,			0}, {255,240,200},	MAX_OPAQ/2},	// Start
	 {{0,			0,			0}, {0,	0,	 0}, 	MIN_OPAQ}},		// end

	// Cross line 2
	// Pos							Color					Alpha
	{{{0,			-1,		0}, {255,240,200},	MAX_OPAQ/2},	// Start
	 {{0,			0,			0}, {0,	0,	 0}, 	MIN_OPAQ}},		// end

	{{{0,			1,			0}, {255,240,200},	MAX_OPAQ/2},	// Start
	 {{0,			0,			0}, {0,	0,	 0}, 	MIN_OPAQ}},		// end
} ;

CSwooshInfo CampSwoosh1Info =
{
	SECONDS_TO_FRAMES(4),			// Total time on screen
	SECONDS_TO_FRAMES(3),			// Total time before fade swoosh out
	SECONDS_TO_FRAMES(1), 			// Total edge life time
	0,										// Object node
	3,									// Scale
	NULL,									// General flags
	2,										// No of edge vertices
	&CampSwooshVertices[0]	// Edge vertices
} ;

CSwooshInfo CampSwoosh2Info =
{
	SECONDS_TO_FRAMES(4),			// Total time on screen
	SECONDS_TO_FRAMES(3),			// Total time before fade swoosh out
	SECONDS_TO_FRAMES(1), 			// Total edge life time
	0,										// Object node
	3,									// Scale
	NULL,									// General flags
	2,										// No of edge vertices
	&CampSwooshVertices[2]	// Edge vertices
} ;


/////////////////////////////////////////////////////////////////////////////
// Plasma Rifle Pulse Swoosh
/////////////////////////////////////////////////////////////////////////////

CSwooshEdgeVertexInfo plasmaSwooshVertices[] =
{
	// Outer pentagon
	// Pos									Color					Alpha
	{{{COS0*1,		SIN0*1,		0}, {255,255,255},	MAX_OPAQ/4},	// Start
	 {{COS0*0,		SIN0*0,		0}, {200,	255,	200},		MIN_OPAQ}},		// end

	{{{COS72*1,		SIN72*1,		0}, {255,255,255},	MAX_OPAQ/4},	// Start
	 {{COS72*0, 	SIN72*0,		0}, {200,	255,	200},		MIN_OPAQ}},		// end

	{{{COS144*1,	SIN144*1,	0}, {255,255,255},	MAX_OPAQ/4},	// Start
	 {{COS144*0,	SIN144*0,	0}, {200,	255,	200},		MIN_OPAQ}},		// end

	{{{COS216*1, 	SIN216*1,	0}, {255,255,255},	MAX_OPAQ/4},	// Start
	 {{COS216*0,	SIN216*0,	0}, {200,	255,	200},		MIN_OPAQ}},		// end

	{{{COS288*1, 	SIN288*1,	0}, {255,255,255},	MAX_OPAQ/4},	// Start
	 {{COS288*0,	SIN288*0,	0}, {200,	255,	200},		MIN_OPAQ}},		// end


} ;


CSwooshInfo PlasmaSwooshInfo =
{
	SECONDS_TO_FRAMES(.4f),		// Total time on screen
	SECONDS_TO_FRAMES(.2f),		// Total time before fade swoosh out
	SECONDS_TO_FRAMES(.15f),		// Total edge life time
	0,									// Object node
	.4f,								// Scale
	SWOOSH_CLOSE_EDGES,			// General flags
	5,									// No of edge vertices
	&plasmaSwooshVertices[0]		// Edge vertices
} ;


/////////////////////////////////////////////////////////////////////////////
// Generic220 swoosh
/////////////////////////////////////////////////////////////////////////////

CSwooshEdgeVertexInfo Generic220SwooshVertices[] =
{
	// Pos							Color					Alpha
	{{{-2,		0,			0}, {255,255,255},	MIN_OPAQ},	// Start
	 {{0,			0,			0}, {255,255,255}, 	MIN_OPAQ}},		// end

	{{{0,			0,			0}, {255,255,255},	MAX_OPAQ/5},	// Start
	 {{0,			0,			0}, {255,255,255}, 	MIN_OPAQ}},		// end

	{{{2,			0,			0}, {255,255,255},	MIN_OPAQ},	// Start
	 {{0,			0,			0}, {255,255,255}, 	MIN_OPAQ}},		// end
} ;

CSwooshInfo Generic220SwooshInfo =
{
	SECONDS_TO_FRAMES(2),			// Total time on screen
	SECONDS_TO_FRAMES(1),			// Total time before fade swoosh out
	SECONDS_TO_FRAMES(1), 			// Total edge life time
	0,										// Object node
	4,										// Scale
	NULL,									// General flags
	2,										// No of edge vertices
	Generic220SwooshVertices		// Edge vertices
} ;

/////////////////////////////////////////////////////////////////////////////
// Demon Beam Swoosh
/////////////////////////////////////////////////////////////////////////////

CSwooshEdgeVertexInfo demonSwooshVertices[] =
{
	// Outer pentagon
	// Pos									Color					Alpha
	{{{COS0*1,		SIN0*1,		0}, {255,200,100},	MAX_OPAQ/2},	// Start
	 {{COS0*0,		SIN0*0,		0}, {20,	20,	20},		MIN_OPAQ}},		// end

	{{{COS72*1,		SIN72*1,		0}, {255,200,100},	MAX_OPAQ/2},	// Start
	 {{COS72*0, 	SIN72*0,		0}, {20,	20,	20},		MIN_OPAQ}},		// end

	{{{COS144*1,	SIN144*1,	0}, {255,200,100},	MAX_OPAQ/2},	// Start
	 {{COS144*0,	SIN144*0,	0}, {20,	20,	20},		MIN_OPAQ}},		// end

	{{{COS216*1, 	SIN216*1,	0}, {255,200,100},	MAX_OPAQ/2},	// Start
	 {{COS216*0,	SIN216*0,	0}, {20,	20,	20},		MIN_OPAQ}},		// end

	{{{COS288*1, 	SIN288*1,	0}, {255,200,100},	MAX_OPAQ/2},	// Start
	 {{COS288*0,	SIN288*0,	0}, {20,	20,	20},		MIN_OPAQ}},		// end


} ;


CSwooshInfo DemonSwooshInfo =
{
	SECONDS_TO_FRAMES(1),		// Total time on screen
	SECONDS_TO_FRAMES(.5f),		// Total time before fade swoosh out
	SECONDS_TO_FRAMES(.3f),		// Total edge life time
	0,									// Object node
	.4f,								// Scale
	SWOOSH_CLOSE_EDGES,			// General flags
	5,									// No of edge vertices
	demonSwooshVertices		// Edge vertices
} ;


/////////////////////////////////////////////////////////////////////////////
// Generic232 swoosh
/////////////////////////////////////////////////////////////////////////////

CSwooshEdgeVertexInfo Generic232SwooshVertices[] =
{
	// Pos							Color					Alpha
	{{{-2,		0,			0}, {255,240,100},	MIN_OPAQ},	// Start
	 {{0,			0,			0}, {255,240,100 }, 	MIN_OPAQ}},		// end

	{{{0,			0,			0}, {255,255,255},	MAX_OPAQ/2},	// Start
	 {{0,			0,			0}, {255,255,255}, 	MIN_OPAQ}},		// end

	{{{2,			0,			0}, {255,240,100},	MIN_OPAQ},	// Start
	 {{0,			0,			0}, {255,240,100}, 	MIN_OPAQ}},		// end
} ;

CSwooshInfo Generic232SwooshInfo =
{
	SECONDS_TO_FRAMES(2),			// Total time on screen
	SECONDS_TO_FRAMES(1),			// Total time before fade swoosh out
	SECONDS_TO_FRAMES(1), 			// Total edge life time
	0,										// Object node
	4,										// Scale
	NULL,									// General flags
	3,										// No of edge vertices
	Generic232SwooshVertices		// Edge vertices
} ;


/////////////////////////////////////////////////////////////////////////////
// Generic222 swoosh
/////////////////////////////////////////////////////////////////////////////

CSwooshEdgeVertexInfo Generic222SwooshVertices[] =
{
	// Pos							Color					Alpha
	{{{-2,		0,			0}, {255,255,255},	MIN_OPAQ},	// Start
	 {{0,			0,			0}, {255,	255,	 255}, 	MIN_OPAQ}},		// end
	{{{0,		0,			0}, {200,230,255},	MAX_OPAQ/2},	// Start
	 {{0,			0,			0}, {255,	255,	 255}, 	MIN_OPAQ}},		// end

	{{{2,			0,			0}, {255,	255,  255},	MIN_OPAQ},	// Start
	 {{0,			0,			0}, {255,255,255}, 	MIN_OPAQ}},		// end
} ;

CSwooshInfo Generic222SwooshInfo =
{
	SECONDS_TO_FRAMES(4),			// Total time on screen
	SECONDS_TO_FRAMES(3),			// Total time before fade swoosh out
	SECONDS_TO_FRAMES(1), 			// Total edge life time
	0,										// Object node
	.6f,									// Scale
	NULL,									// General flags
	2,										// No of edge vertices
	Generic222SwooshVertices		// Edge vertices
} ;

/////////////////////////////////////////////////////////////////////////////
// Generic247 swoosh
/////////////////////////////////////////////////////////////////////////////

CSwooshEdgeVertexInfo Generic247SwooshVertices[] =
{
	// Pos							Color					Alpha
	{{{-2,		-1,			0}, {255,255,255},	MIN_OPAQ},	// Start
	 {{0,			0,			0}, {255,	255,	 255}, 	MIN_OPAQ}},		// end
	{{{0,		0,			0}, {200,230,255},	MAX_OPAQ/4},	// Start
	 {{0,			0,			0}, {255,	255,	 255}, 	MIN_OPAQ}},		// end

	{{{2,			1,			0}, {255,	255,  255},	MIN_OPAQ},	// Start
	 {{0,			0,			0}, {255,255,255}, 	MIN_OPAQ}},		// end
} ;

CSwooshInfo Generic247SwooshInfo =
{
	SECONDS_TO_FRAMES(3),			// Total time on screen
	SECONDS_TO_FRAMES(2),			// Total time before fade swoosh out
	SECONDS_TO_FRAMES(1), 			// Total edge life time
	0,										// Object node
	.6f,									// Scale
	NULL,									// General flags
	3,										// No of edge vertices
	Generic247SwooshVertices		// Edge vertices
} ;


/////////////////////////////////////////////////////////////////////////////
// Generic231 swoosh
/////////////////////////////////////////////////////////////////////////////

CSwooshEdgeVertexInfo Generic231SwooshVertices[] =
{
	// Pos							Color					Alpha
	{{{-2,		0,			0}, {255,255,255},	MIN_OPAQ},	// Start
	 {{0,			0,			0}, {255,	255,	 255}, 	MIN_OPAQ}},		// end
	{{{0,		0,			0}, {255,220,220},	MAX_OPAQ/4},	// Start
	 {{0,			0,			0}, {255,	255,	 255}, 	MIN_OPAQ}},		// end

	{{{2,			0,			0}, {255,	255,  255},	MIN_OPAQ},	// Start
	 {{0,			0,			0}, {255,255,255}, 	MIN_OPAQ}},		// end
} ;

CSwooshInfo Generic231SwooshInfo =
{
	SECONDS_TO_FRAMES(1),			// Total time on screen
	SECONDS_TO_FRAMES(.5f),			// Total time before fade swoosh out
	SECONDS_TO_FRAMES(.5f), 			// Total edge life time
	0,										// Object node
	2,									// Scale
	NULL,									// General flags
	2,										// No of edge vertices
	Generic231SwooshVertices		// Edge vertices
} ;

/////////////////////////////////////////////////////////////////////////////
// Generic225 swoosh
/////////////////////////////////////////////////////////////////////////////

CSwooshEdgeVertexInfo Generic225SwooshVertices[] =
{
	// Pos							Color					Alpha
	{{{-2,		0,			0}, {255,255,255},	MIN_OPAQ},	// Start
	 {{0,			0,			0}, {255,	255,	 255}, 	MIN_OPAQ}},		// end
	{{{0,		0,			0}, {200,230,255},	MAX_OPAQ/4},	// Start
	 {{0,			0,			0}, {255,	255,	 255}, 	MIN_OPAQ}},		// end

	{{{2,			0,			0}, {255,	255,  255},	MIN_OPAQ},	// Start
	 {{0,			0,			0}, {255,255,255}, 	MIN_OPAQ}},		// end
} ;

CSwooshInfo Generic225SwooshInfo =
{
	SECONDS_TO_FRAMES(4),			// Total time on screen
	SECONDS_TO_FRAMES(3),			// Total time before fade swoosh out
	SECONDS_TO_FRAMES(1), 			// Total edge life time
	0,										// Object node
	.7f,									// Scale
	NULL,									// General flags
	2,										// No of edge vertices
	Generic225SwooshVertices		// Edge vertices
} ;


/////////////////////////////////////////////////////////////////////////////
// Rocket swoosh
/////////////////////////////////////////////////////////////////////////////

CSwooshEdgeVertexInfo RocketSwooshVertices[] =
{
	// Pos							Color					Alpha
	{{{-1,		0,			0}, {255,255,255},	MAX_OPAQ/5},	// Start
	 {{0,			0,			0}, {255,255, 255}, 	MIN_OPAQ}},		// end

	{{{1,			0,			0}, {255,255, 255},	MAX_OPAQ/5},	// Start
	 {{0,			0,			0}, {255,255,255}, 	MIN_OPAQ}},		// end

} ;

CSwooshInfo RocketSwooshInfo =
{
	SECONDS_TO_FRAMES(15),			// Total time on screen
	SECONDS_TO_FRAMES(14),			// Total time before fade swoosh out
	SECONDS_TO_FRAMES(2), 			// Total edge life time
	0,										// Object node
	0.2f,									// Scale
	NULL,									// General flags
	2,										// No of edge vertices
	RocketSwooshVertices				// Edge vertices
} ;


/////////////////////////////////////////////////////////////////////////////
// TREX Laser
/////////////////////////////////////////////////////////////////////////////

CSwooshEdgeVertexInfo TRexSwooshVertices[] =
{
	// Outer pentagon
	// Pos									Color					Alpha
	{{{COS0*1,		SIN0*1,		0}, {255,100,100},	MAX_OPAQ/4},	// Start
	 {{COS0*0,		SIN0*0,		0}, {50,	0,	0},		MIN_OPAQ}},		// end

	{{{COS72*1,		SIN72*1,		0}, {255,100,100},	MAX_OPAQ/4},	// Start
	 {{COS72*0, 	SIN72*0,		0}, {50,	0,	0},		MIN_OPAQ}},		// end

	{{{COS144*1,	SIN144*1,	0}, {255,100,100},	MAX_OPAQ/4},	// Start
	 {{COS144*0,	SIN144*0,	0}, {50,	0,	0},		MIN_OPAQ}},		// end

	{{{COS216*1, 	SIN216*1,	0}, {255,100,100},	MAX_OPAQ/4},	// Start
	 {{COS216*0,	SIN216*0,	0}, {50,	0,	0},		MIN_OPAQ}},		// end

	{{{COS288*1, 	SIN288*1,	0}, {255,100,100},	MAX_OPAQ/4},	// Start
	 {{COS288*0,	SIN288*0,	0}, {50,	0,	0},		MIN_OPAQ}},		// end

	// Inner pentagon
	// Pos									Color					Alpha
	{{{COS0*1,		SIN0*1,		0}, {255,255,255},	MAX_OPAQ/2},	// Start
	 {{COS0*0,		SIN0*0,		0}, {255,255,255},	MIN_OPAQ}},		// end

	{{{COS72*1,		SIN72*1,		0}, {255,255,255},	MAX_OPAQ/2},	// Start
	 {{COS72*0, 	SIN72*0,		0}, {255,255,255},	MIN_OPAQ}},		// end

	{{{COS144*1,	SIN144*1,	0}, {255,255,255},	MAX_OPAQ/2},	// Start
	 {{COS144*0,	SIN144*0,	0}, {255,255,255},	MIN_OPAQ}},		// end

	{{{COS216*1, 	SIN216*1,	0}, {255,255,255},	MAX_OPAQ/2},	// Start
	 {{COS216*0,	SIN216*0,	0}, {255,255,255},	MIN_OPAQ}},		// end

	{{{COS288*1, 	SIN288*1,	0}, {255,255,255},	MAX_OPAQ/2},	// Start
	 {{COS288*0,	SIN288*0,	0}, {255,255,255},	MIN_OPAQ}},		// end
} ;


CSwooshInfo TRexSwoosh1Info =
{
	SECONDS_TO_FRAMES(2),		// Total time on screen
	SECONDS_TO_FRAMES(1),		// Total time before fade swoosh out
	SECONDS_TO_FRAMES(1),		// Total edge life time
	0,									// Object node
	1.0f,								// Scale
	SWOOSH_CLOSE_EDGES,			// General flags
	5,									// No of edge vertices
	&TRexSwooshVertices[0]	// Edge vertices
} ;

CSwooshInfo TRexSwoosh2Info =
{
	SECONDS_TO_FRAMES(2),		// Total time on screen
	SECONDS_TO_FRAMES(1),		// Total time before fade swoosh out
	SECONDS_TO_FRAMES(1),		// Total edge life time
	0,									// Object node
	0.5f,								// Scale
	SWOOSH_CLOSE_EDGES,			// General flags
	5,									// No of edge vertices
	&TRexSwooshVertices[5]	// Edge vertices
} ;


/////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////


/////////////////////////////////////////////////////////////////////////////

// globals
Vtx					particle_vtxs[4];
CMtxF					mf_particle_facescreen,
						mf_particle_facescreen_yaxis,
						mf_particle_faceup;
CEnemyAttributes	particle_attributes;

// glare globals
CVector3				v_particle_glare_pos;
BYTE					particle_glare_color[4];
CParticle			*p_particle_glare;


// CParticle implementation
/////////////////////////////////////////////////////////////////////////////

#define		CParticle__GetOrientationMatrix(pThis) ((pThis)->m_mOrientation[even_odd])
CMtxF*		CParticle__GetAlignmentRotation(CParticle *pThis);
void			CParticle__BlowupGrenade(CParticle *pThis);
void			CParticle__ImpactEffect(CParticle *pThis, int nObjType);
void			CParticle__CalculateOrientationMatrix(CParticle *pThis,
																  float *pDistanceFromPlayer /*=NULL*/,
																  BOOL *pIntersectWithGround  /*=NULL*/);

/////////////////////////////////////////////////////////////////////////////
// CParticle

void CParticle__Construct(CParticle *pThis)
{
	pThis->ah.ih.m_CollisionHeightOffset = 0;
	pThis->ah.ih.m_pEA = &particle_attributes;
	pThis->ah.ih.m_Type = I_PARTICLE;
	pThis->m_dwFlags = 0;
}

void CParticle__Delete(CParticle *pThis)
{
	CParticleSystem	*pSystem;

	pSystem = &GetApp()->m_Scene.m_ParticleSystem;
	CParticleSystem__DeallocateParticle(pSystem, pThis);
}

void CParticle__Spawn(CParticle *pThis, int nType, BOOL Blood)
{
	CParticleSystem	*pSystem;
	CQuatern				qRot;
	CVector3				vVelocity,
							vOrigin, vRotated, vOffset,
							vPos, vDesired;
	CMtxF					*pmfAlign, mfRotate;
	CGameRegion			*pRegion;

	pSystem = &GetApp()->m_Scene.m_ParticleSystem;

	if (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_RETAINVELOCITY)
		vVelocity = pThis->m_CI.vCollisionVelocity;
	else
		vVelocity = pThis->ah.m_vVelocity;

	qRot = CVector3__GetDirectionRotation(&vVelocity);

	if (		(SF2FLOAT(pThis->m_pEffect->m_RotationPivotX) == 0)
			&&	(SF2FLOAT(pThis->m_pEffect->m_RotationPivotY) == 0) )
	{
		vPos = pThis->ah.ih.m_vPos;
		pRegion = pThis->ah.ih.m_pCurrentRegion;
	}
	else
	{
		vOrigin.x = -SF2FLOAT(pThis->m_pEffect->m_RotationPivotX);
		vOrigin.y = -SF2FLOAT(pThis->m_pEffect->m_RotationPivotY);
		vOrigin.z = 0;

		CMtxF__RotateZ(mfRotate, pThis->m_Rotation);
		CMtxF__VectorMult(mfRotate, &vOrigin, &vRotated);

		pmfAlign = CParticle__GetAlignmentRotation(pThis);
		CMtxF__VectorMult(*pmfAlign, &vRotated, &vOffset);

		CVector3__Add(&vDesired, &vOffset, &pThis->ah.ih.m_vPos);

		CInstanceHdr__GetNearPositionAndRegion(&pThis->ah.ih,
															vDesired,
															&vPos,
															&pRegion,
															INTERSECT_BEHAVIOR_IGNORE, INTERSECT_BEHAVIOR_IGNORE);
	}

	CParticleSystem__CreateParticle(pSystem, pThis->m_pSource, nType,
											  vVelocity,
											  qRot,
											  vPos, pRegion, PARTICLE_NOEDGE, Blood);
}

CMtxF* CParticle__GetAlignmentRotation(CParticle *pThis)
{
	static CMtxF	mfAlign;
	CQuatern			qAlign;
	CMtxF				*pmfAlign,
						mfTemp;
	float				angle;

	switch (pThis->m_Alignment)
	{
		case PARTICLE_UP:
			pmfAlign = &mf_particle_faceup;
			break;

		case PARTICLE_GROUND:
			qAlign = CGameRegion__GetGroundRotation(pThis->ah.ih.m_pCurrentRegion);
			CQuatern__ToMatrix(&qAlign, mfTemp);
			CMtxF__PostMult(mfAlign, mf_particle_faceup, mfTemp);
			pmfAlign = &mfAlign;
			break;

		case PARTICLE_CEILING:
			qAlign = CGameRegion__GetCeilingRotation(pThis->ah.ih.m_pCurrentRegion);
			CQuatern__ToMatrix(&qAlign, mfTemp);
			CMtxF__PostMult(mfAlign, mf_particle_faceup, mfTemp);
			pmfAlign = &mfAlign;
			break;

		case 0:
		case 1:
		case 2:
			angle = CGameRegion__GetEdgeAngle(pThis->ah.ih.m_pCurrentRegion, pThis->m_Alignment);
			CMtxF__RotateY(mfAlign, angle) ;
			pmfAlign = &mfAlign;
			break;

		case PARTICLE_SCREENY:
			pmfAlign = &mf_particle_facescreen_yaxis;
			break;

		case PARTICLE_SCREEN:
		case PARTICLE_NOEDGE:
		default:
			pmfAlign = &mf_particle_facescreen;
			break;
	}

	return pmfAlign;
}

void CParticle__SpawnWallCollision(CParticle *pThis, int nType)
{
	CParticleSystem	*pSystem;
	CQuatern				qRot;
	CVector3				vVelocity;
	CROMRegionSet		*pRegionSet;


	pSystem = &GetApp()->m_Scene.m_ParticleSystem;

	if (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_RETAINVELOCITY)
		vVelocity = pThis->m_CI.vCollisionVelocity;
	else
		vVelocity = pThis->ah.m_vVelocity;

	qRot = CVector3__GetDirectionRotation(&vVelocity);

	// Start of FUCKED!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
	// special fudge to stop blood splats on walls while in caves
	// if the cave music is on for this region don't allow blood splats on walls
	// technically speaking this should check the pEffect of the new nType but Thomas assures me
	// the particle hitting the wall will always be a blood type anyway so we don't need to bother.
	if (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_BLOODEFFECT)
	{
		pRegionSet = CScene__GetRegionAttributes(&GetApp()->m_Scene, pThis->ah.ih.m_pCurrentRegion);
		if (pRegionSet)
		{
			if (pRegionSet->m_AmbientSounds == REG_AMBIENTCAVES)
				return;
		}
	}
	// End of FUCKED!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!

	CParticleSystem__CreateParticle(pSystem, pThis->m_pSource, nType,
											  vVelocity,
											  qRot,
											  pThis->m_CI.vWallCollisionPos, pThis->m_CI.pWallCollisionRegion, pThis->m_CI.nWallCollisionEdge, TRUE);
}

void CParticle__SpawnGroundCollision(CParticle *pThis, int nType)
{
	CParticleSystem	*pSystem;
	CQuatern				qRot;
	CVector3				vVelocity;


	pSystem = &GetApp()->m_Scene.m_ParticleSystem;

	if (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_RETAINVELOCITY)
		vVelocity = pThis->m_CI.vCollisionVelocity;
	else
		vVelocity = pThis->ah.m_vVelocity;

	qRot = CVector3__GetDirectionRotation(&vVelocity);

	CParticleSystem__CreateParticle(pSystem, pThis->m_pSource, nType,
											  vVelocity,
											  qRot,
											  pThis->m_CI.vGroundCollisionPos, pThis->m_CI.pGroundCollisionRegion, PARTICLE_GROUND, TRUE);
}

void CParticle__SpawnCeilingCollision(CParticle *pThis, int nType)
{
	CParticleSystem	*pSystem;
	CQuatern				qRot;
	CVector3				vVelocity;


	pSystem = &GetApp()->m_Scene.m_ParticleSystem;

	if (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_RETAINVELOCITY)
		vVelocity = pThis->m_CI.vCollisionVelocity;
	else
		vVelocity = pThis->ah.m_vVelocity;

	qRot = CVector3__GetDirectionRotation(&vVelocity);

	CParticleSystem__CreateParticle(pSystem, pThis->m_pSource, nType,
											  vVelocity,
											  qRot,
											  pThis->m_CI.vGroundCollisionPos, pThis->m_CI.pGroundCollisionRegion, PARTICLE_CEILING, TRUE);
}

void CParticle__SpawnWaterSurfaceCollision(CParticle *pThis, int nType)
{
	CParticleSystem	*pSystem;
	CQuatern				qRot;
	CVector3				vVelocity;


	pSystem = &GetApp()->m_Scene.m_ParticleSystem;

	if (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_RETAINVELOCITY)
		vVelocity = pThis->m_CI.vCollisionVelocity;
	else
		vVelocity = pThis->ah.m_vVelocity;

	qRot = CVector3__GetDirectionRotation(&vVelocity);

	CParticleSystem__CreateParticle(pSystem, pThis->m_pSource, nType,
											  vVelocity,
											  qRot,
											  pThis->m_CI.vWaterCollisionPos, pThis->m_CI.pWaterCollisionRegion, PARTICLE_UP, TRUE);
}

// CParticleSystem implementation
/////////////////////////////////////////////////////////////////////////////

CParticle*				CParticleSystem__AllocateParticle(CParticleSystem *pThis, BYTE Priority);
void						CParticleSystem__DeallocateParticleByPriority(CParticleSystem *pThis, BYTE Priority);
CParticle*				CParticleSystem__FindMatchingSource(CParticleSystem *pThis,
																		   CInstanceHdr *pSource,
																		   CROMParticleEffect *pEffect /*=NULL*/);
void						CParticleSystem__AddParticleToDrawList(CParticleSystem *pThis, CParticle *pParticle);
void						CParticleSystem__DecompressParticles(CParticleSystem *pThis, CCacheEntry **ppceTarget);

/////////////////////////////////////////////////////////////////////////////
// CParticleSytem

void CParticleSystem__Construct(CParticleSystem *pThis)
{
	int	i, v;
	Vtx	*pV;



	p_particle_glare = NULL;

	pThis->m_pFreeHead = &pThis->m_Particles[0];
	pThis->m_pActiveHead = pThis->m_pActiveTail = NULL;
	pThis->m_pDrawHead = pThis->m_pDrawTail = NULL;

	for (i=0; i<(PARTICLES_MAX_COUNT-1); i++)
		pThis->m_Particles[i].m_pNext = &pThis->m_Particles[i+1];

	pThis->m_Particles[PARTICLES_MAX_COUNT-1].m_pNext	= NULL;

	CEnemyAttributes__SetDefaults(&particle_attributes);
	particle_attributes.m_dwTypeFlags     &= ~AI_TYPE_COLLISION;
	particle_attributes.m_dwTypeFlags     |= AI_TYPE_TRACKGROUND;
	particle_attributes.m_CollisionRadius  = 0*SCALING_FACTOR;
	particle_attributes.m_CollisionHeight = 0.0f;

	for (v=0; v<4; v++)
	{
		pV = &particle_vtxs[v];

		// 64 is max texture size
		switch (v)
		{
			case 0:
				pV->v.ob[0] = -1;
				pV->v.ob[1] = 1;
				pV->v.tc[0] = 64*(1 << 7);
				pV->v.tc[1] = 64*(1 << 7);
				break;
			case 1:
				pV->v.ob[0] = 1;
				pV->v.ob[1] = 1;
				pV->v.tc[0] = 0;
				pV->v.tc[1] = 64*(1 << 7);
				break;
			case 2:
				pV->v.ob[0] = 1;
				pV->v.ob[1] = -1;
				pV->v.tc[0] = 0;
				pV->v.tc[1] = 0;
				break;
			case 3:
				pV->v.ob[0] = -1;
				pV->v.ob[1] = -1;
				pV->v.tc[0] = 64*(1 << 7);
				pV->v.tc[1] = 0;
				break;
		}
		pV->v.ob[2] = 0;

		pV->v.flag = 0;

		pV->v.cn[0] = 255;
		pV->v.cn[1] = 255;
		pV->v.cn[2] = 255;
		pV->v.cn[3] = 255;
	}

	CMtxF__RotateX(mf_particle_faceup, ANGLE_PI/2) ;

	for (i=0; i<PARTICLES_MAX_COUNT; i++)
		CParticle__Construct(&pThis->m_Particles[i]);

   pThis->m_pceParticleEffects = NULL;
	pThis->m_pCache = NULL;
	pThis->m_pceTextureSetsIndex = NULL;
}

void CParticleSystem__DeallocateParticleByPriority(CParticleSystem *pThis, BYTE Priority)
{

// /*
	CParticle	*pParticle;

	pParticle = pThis->m_pActiveTail;
	while (pParticle)
	{
		if (pParticle->m_pEffect->m_Priority <= Priority)
		{
			CParticleSystem__DeallocateParticle(pThis, pParticle);
			break;
		}

		pParticle = pParticle->m_pLast;
	}
// */
}

CParticle* CParticleSystem__AllocateParticle(CParticleSystem *pThis, BYTE Priority)
{
	CParticle	*pParticle;

	if (!pThis->m_pFreeHead)
	{

		CParticleSystem__DeallocateParticleByPriority(pThis, Priority);
	}

	if (!pThis->m_pFreeHead)
		return NULL;

	// get first node in free list
	pParticle = pThis->m_pFreeHead;

	// remove from free list
	pThis->m_pFreeHead = pParticle->m_pNext;

	// add to head of active list
	if (pThis->m_pActiveHead)
		pThis->m_pActiveHead->m_pLast = pParticle;
	pParticle->m_pNext = pThis->m_pActiveHead;
	pThis->m_pActiveHead = pParticle;
	pParticle->m_pLast = NULL;

	// update tail of active list
	if (!pThis->m_pActiveTail)
		pThis->m_pActiveTail = pParticle;

	// No attatched swooshes
	pParticle->m_ActiveSwooshes = 0;

	// not in draw list yet
	pParticle->m_pDrawLast = pParticle->m_pDrawNext = NULL;

	pParticle->m_dwFlags |= PARTICLE_ALLOCATED;

	return pParticle;
}

void CParticleSystem__AddParticleToDrawList(CParticleSystem *pThis, CParticle *pParticle)
{

	CGameObjectInstance	*pPlayer;
	CVector3					vDelta;
	CParticle				*pMatch,
								*pCurrent, *pNext;


	pPlayer = CEngineApp__GetPlayer(GetApp());
	if (pPlayer)
		CVector3__Subtract(&vDelta, &pParticle->ah.ih.m_vPos, &pPlayer->ah.ih.m_vPos);
	else
		vDelta.x = vDelta.y = vDelta.z = 0;

	pParticle->m_DistanceSquared = CVector3__MagnitudeSquared(&vDelta);

	// find matching particle type in draw list
	pMatch = pThis->m_pDrawHead;
	while (pMatch)
	{
		if (pMatch->m_pEffect == pParticle->m_pEffect)
			break;

		pMatch = pMatch->m_pDrawNext;
	}

	if (pMatch)
	{
		// add within matching particles in sorted order

		pCurrent = NULL;
		pNext = pMatch;
		while (pNext)
		{
			if (		(pNext->m_pEffect != pParticle->m_pEffect)
					|| (pNext->m_DistanceSquared < pParticle->m_DistanceSquared) )
			{
				break;
			}

			pCurrent = pNext;
			pNext = pNext->m_pDrawNext;
		}

		if (pCurrent)
		{
			// add after pCurrent
			pParticle->m_pDrawNext = pCurrent->m_pDrawNext;
			if (pCurrent->m_pDrawNext)
				pCurrent->m_pDrawNext->m_pDrawLast = pParticle;
			pParticle->m_pDrawLast = pCurrent;
			pCurrent->m_pDrawNext = pParticle;

			// update tail of list
			if (pThis->m_pDrawTail == pCurrent)
				pThis->m_pDrawTail = pParticle;
		}
		else
		{
			// add before pMatch
			pParticle->m_pDrawNext = pMatch;
			pParticle->m_pDrawLast = pMatch->m_pDrawLast;
			if (pMatch->m_pDrawLast)
				pMatch->m_pDrawLast->m_pDrawNext = pParticle;
			pMatch->m_pDrawLast = pParticle;

			// update head of list
			if (pThis->m_pDrawHead == pMatch)
				pThis->m_pDrawHead = pParticle;
		}
	}
	else
	{
		if (pParticle->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_DRAWONBOTTOM)
		{
			// add to head of list
			if (pThis->m_pDrawHead)
				pThis->m_pDrawHead->m_pDrawLast = pParticle;
			pParticle->m_pDrawNext = pThis->m_pDrawHead;
			pThis->m_pDrawHead = pParticle;
			pParticle->m_pDrawLast = NULL;

			// update tail of list
			if (!pThis->m_pDrawTail)
				pThis->m_pDrawTail = pParticle;
		}
		else
		{
			// add to tail of list
			if (pThis->m_pDrawTail)
				pThis->m_pDrawTail->m_pDrawNext = pParticle;
			pParticle->m_pDrawLast = pThis->m_pDrawTail;
			pThis->m_pDrawTail = pParticle;
			pParticle->m_pDrawNext = NULL;

			// update head of list
			if (!pThis->m_pDrawHead)
				pThis->m_pDrawHead = pParticle;
		}
	}
}

void CParticleSystem__DeallocateParticle(CParticleSystem *pThis, CParticle *pParticle)
{

	if (!(pParticle->m_dwFlags & PARTICLE_ALLOCATED))
		return;

	// Leave permanent particles there
	if (pParticle->m_dwFlags & PARTICLE_PERMANENT)
		return ;

	// Stop creating swooshes on particle if there are any
	if (pParticle->m_ActiveSwooshes)
	{
		// Add the last one (works with impacts)
		CParticle__CalculateOrientationMatrix(pParticle, NULL, NULL);
		CFxSystem__CheckForAddingParticleSwooshEdge(&GetApp()->m_FxSystem, pParticle, &CParticle__GetOrientationMatrix(pParticle));

		// And now stop all future impacts
		CFxSystem__StopSwooshesOnParticle(&GetApp()->m_FxSystem, pParticle);
	}

	// was this particle glaring ?
	if (pParticle == p_particle_glare)
		p_particle_glare = NULL;

	pParticle->m_dwFlags &= ~PARTICLE_ALLOCATED;

	// remove from active list
	if (pParticle->m_pLast)
		pParticle->m_pLast->m_pNext = pParticle->m_pNext;
	if (pParticle->m_pNext)
		pParticle->m_pNext->m_pLast = pParticle->m_pLast;

	// update head of active list
	if (pThis->m_pActiveHead == pParticle)
		pThis->m_pActiveHead = pParticle->m_pNext;

	// update tail of active list
	if (pThis->m_pActiveTail == pParticle)
		pThis->m_pActiveTail = pParticle->m_pLast;

	// add to free list
	pParticle->m_pNext = pThis->m_pFreeHead;
	pThis->m_pFreeHead = pParticle;

	// remove from draw list
	if (pParticle->m_pDrawLast)
		pParticle->m_pDrawLast->m_pDrawNext = pParticle->m_pDrawNext;
	if (pParticle->m_pDrawNext)
		pParticle->m_pDrawNext->m_pDrawLast = pParticle->m_pDrawLast;

	// update head of draw list
	if (pThis->m_pDrawHead == pParticle)
		pThis->m_pDrawHead = pParticle->m_pDrawNext;

	// update tail of draw list
	if (pThis->m_pDrawTail == pParticle)
		pThis->m_pDrawTail = pParticle->m_pDrawLast;

}

void CParticleSystem__DeallocateAllParticles(CParticleSystem *pThis)
{
	CParticle	*pParticle, *pCurrent;

	pParticle = pThis->m_pActiveHead;
	while (pParticle)
	{
		pCurrent = pParticle;

		pParticle = pParticle->m_pNext;

		CParticleSystem__DeallocateParticle(pThis, pCurrent);
	}
}

CParticle* CParticleSystem__FindMatchingSource(CParticleSystem *pThis,
															  CInstanceHdr *pSource,
															  CROMParticleEffect *pEffect /*=NULL*/)
{
	CParticle	*pParticle;

	pParticle = pThis->m_pActiveHead;

	if (pEffect)
	{
		while (pParticle)
		{
			if ((pParticle->m_pSource == pSource) && (pParticle->m_pEffect == pEffect))
				return pParticle;

			pParticle = pParticle->m_pNext;
		}
	}
	else
	{
		while (pParticle)
		{
			if (pParticle->m_pSource == pSource)
				return pParticle;

			pParticle = pParticle->m_pNext;
		}
	}

	return NULL;
}


void CParticle__CheckForStartingSwoosh(CParticle *pThis)
{
	// Add swooshes
	switch (pThis->ah.ih.m_nObjType)
	{
		case PARTICLE_TYPE_ARROWEXPLOSIVE:
			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &ExploArrowSwoosh1Info) ;
			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &ExploArrowSwoosh2Info) ;
			break ;

		case PARTICLE_TYPE_CHRONOSCEPTER:
			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &ChronoSwoosh1Info) ;
			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &ChronoSwoosh2Info) ;
			break ;

		case PARTICLE_TYPE_GENERIC220:
			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &Generic220SwooshInfo) ;
			break ;

		case PARTICLE_TYPE_GENERIC232:
			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &Generic232SwooshInfo) ;
			break ;

		case PARTICLE_TYPE_GENERIC222:
			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &Generic222SwooshInfo) ;
			break ;

		case PARTICLE_TYPE_GENERIC225:
			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &Generic225SwooshInfo) ;
			break ;

		case PARTICLE_TYPE_GENERIC231:
			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &Generic231SwooshInfo) ;
			break ;

 		case PARTICLE_TYPE_GENERIC258:
 			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &DemonSwooshInfo) ;
 			break ;

		case PARTICLE_TYPE_GENERIC247:
			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &Generic247SwooshInfo) ;
			break ;

		case PARTICLE_TYPE_GENERIC46:
			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &CampSwoosh1Info) ;
			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &CampSwoosh2Info) ;
			break ;

 		case PARTICLE_TYPE_PLASMA1:
 			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &PlasmaSwooshInfo) ;
 			break ;

		case PARTICLE_TYPE_ROCKET:
			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &RocketSwooshInfo) ;
			break ;

		case PARTICLE_TYPE_EYEFIRE:
			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &TRexSwoosh1Info) ;
			CFxSystem__AddParticleSwoosh(&GetApp()->m_FxSystem, pThis, &TRexSwoosh2Info) ;
			break ;
	}
}


#ifdef PLATFORM_PORT
/* What comes out of the weapon in the player's hand (tmove.c, aiweap.c): shots, flashes, charges and shells. An enemy
 * uses some of the types too, so the source must be the player. s_shotTrail: a shot is leaving its own smoke behind. */
static BOOL	s_shotTrail = FALSE;
static BOOL CParticle__LeavesPlayersGun(CInstanceHdr *pSource, int nType)
{
	CGameObjectInstance	*pPlayer = CEngineApp__GetPlayer(GetApp());

	if (!pPlayer || (pSource != &pPlayer->ah.ih))
		return FALSE;
	if (s_shotTrail)
		return TRUE;
	if ((nType >= PARTICLE_TYPE_ARROW) && (nType <= PARTICLE_TYPE_SHOTGUN_SHELL))
		return TRUE;
	if ((nType >= PARTICLE_TYPE_WEFFECT_ASSAULTRIFLE) && (nType <= PARTICLE_TYPE_WEFFECT_TECHWEAPON2))
		return TRUE;
	switch (nType)
	{
		case PARTICLE_TYPE_ARROWEXPLOSIVE:
		case PARTICLE_TYPE_SARROWFLASH:
		case PARTICLE_TYPE_SARROWFIZZLE:
		case PARTICLE_TYPE_AUTOSHOTGUN:
		case PARTICLE_TYPE_SHOTGUNEXPLOSIVE:
		case PARTICLE_TYPE_SHOTGUN_EXPLOSIVE_SHELL:
		case PARTICLE_TYPE_MINIGUN_BULLET:
		case PARTICLE_TYPE_LHGUN_PULSE:
		case PARTICLE_TYPE_ROCKET:
		case PARTICLE_TYPE_WEFFECT_ROCKET:
		case PARTICLE_TYPE_SHOCKWAVE_CHARGE:
		case PARTICLE_TYPE_SHOCKWAVEPULSE1:
		case PARTICLE_TYPE_SHOCKWAVEPULSE2:
		case PARTICLE_TYPE_SHOCKWAVEPULSE3:
		case PARTICLE_TYPE_SHOCKWAVEPULSE4:
		case PARTICLE_TYPE_SHOCKWAVEPULSE5:
		case PARTICLE_TYPE_WEFFECT_SHOCKWAVEPULSE:
		case PARTICLE_TYPE_CHRONOSCEPTER:
		case PARTICLE_TYPE_CHRONOSCEPTERCHARGE:
		case PARTICLE_TYPE_WEFFECT_CHRONOSCEPTER:
			return TRUE;
	}
	return FALSE;
}
#endif

/* The player's blood option; the German version has none. */
static BOOL CParticleSystem__BloodOn(void)
{
	return GetApp()->m_Options.m_Blood && !turokGerman();
}

void CParticleSystem__CreateParticle(CParticleSystem *pThis, CInstanceHdr *pSource,
												 int nType,
												 CVector3 vBaseVelocity, CQuatern qRotateDirection,
												 CVector3 vPos, CGameRegion *pRegion,
												 int nEdge, BOOL Blood)
{
	CIndexedSet				isTextureSetsIndex;
	CMtxF						mfRot;
	CVector3					vDirection, vRotDir,
								vPosRand, vRotPosRand,
								vDelta;
	CParticle				*pParticle;

	signed char				randHue;
	CCollisionInfo2		*pCI;
	int						cParticle, nParticles,
								alignment,
								cEffect, nEffects,
								nFrames,
								first, last;
	CROMParticleEffect	*effects, *pEffect;
	BOOL						create;
	float						groundHeight;
	CIndexedSet				isParticleEffects;
	void						*pbTypes, *pbParticles;
	CUnindexedSet			usTypes,
								usParticles;
	DWORD						*types;
	CQuatern					qUseRotate;
	BYTE						randSat, randBri,
								r, g, b,
								r2, g2, b2;
	CGameObjectInstance	*pPlayer;
	float						distanceSquared;
	ROMAddress				*rpTextureSets;
#ifdef PLATFORM_PORT
	BOOL						playerShot;
#endif


#define	PARTICLE_THRESHOLD_DISTANCE				(20*SCALING_FACTOR)
#define	PARITCLE_THRESHOLD_DISTANCE_SQUARED		(PARTICLE_THRESHOLD_DISTANCE*PARTICLE_THRESHOLD_DISTANCE)

	if (GetApp()->m_bPause)
		return;

	if (!(pThis->m_pceParticleEffects && pThis->m_pceTextureSetsIndex))
		return;

#ifdef PLATFORM_PORT
	playerShot = CParticle__LeavesPlayersGun(pSource, nType);
#endif

	CIndexedSet__ConstructFromRawData(&isParticleEffects,
												 CCacheEntry__GetData(pThis->m_pceParticleEffects),
												 FALSE);

	pbTypes = CIndexedSet__GetBlock(&isParticleEffects, CART_PARTICLEEFFECTS_usTypes);
	CUnindexedSet__ConstructFromRawData(&usTypes, pbTypes, FALSE);
	types = CUnindexedSet__GetBasePtr(&usTypes);
	nEffects = CUnindexedSet__GetBlockCount(&usTypes);

	if (BinaryRange(types, nEffects, nType, &first, &last))
	{
		pbParticles = CIndexedSet__GetBlock(&isParticleEffects, CART_PARTICLEEFFECTS_usParticles);
		CUnindexedSet__ConstructFromRawData(&usParticles, pbParticles, FALSE);
		effects = (CROMParticleEffect*) CUnindexedSet__GetBasePtr(&usParticles);

		CIndexedSet__ConstructFromRawData(&isTextureSetsIndex,
													 CCacheEntry__GetData(pThis->m_pceTextureSetsIndex),
													 FALSE);

		for (cEffect=first; cEffect<=last; cEffect++)
		{
			pEffect = &effects[cEffect];

			create = TRUE;

			if ((pEffect->m_dwFlags & PARTICLE_BEHAVIOR_CREATEONCE) && pSource)
				if (CParticleSystem__FindMatchingSource(pThis, pSource, pEffect))
					create = FALSE;

			pPlayer = CEngineApp__GetPlayer(GetApp());
			if (pPlayer)
				CVector3__Subtract(&vDelta, &vPos, &pPlayer->ah.ih.m_vPos);
			else
				vDelta.x = vDelta.y = vDelta.z = 0;

			distanceSquared = CVector3__MagnitudeSquared(&vDelta);

			if (pEffect->m_dwFlags & PARTICLE_BEHAVIOR_PLAYONLYWHENNEAR)
			{
				if (distanceSquared >= PARITCLE_THRESHOLD_DISTANCE_SQUARED)
					create = FALSE;
			}
			else if (pEffect->m_dwFlags & PARTICLE_BEHAVIOR_PLAYONLYWHENFAR)
			{
				if (distanceSquared <= PARITCLE_THRESHOLD_DISTANCE_SQUARED)
					create = FALSE;
			}

			switch (pEffect->m_Alignment)
			{
				case PARTICLE_ALIGN_YAXIS:
					alignment = PARTICLE_SCREENY;
					break;

				case PARTICLE_ALIGN_SCREEN:
					alignment = PARTICLE_SCREEN;
					break;

				case PARTICLE_ALIGN_UP:
					alignment = PARTICLE_UP;
					break;

				case PARTICLE_ALIGN_GROUND:
					switch (nEdge)
					{
						case PARTICLE_GROUND:
						case PARTICLE_CEILING:
						case PARTICLE_UP:
							alignment = nEdge;
							break;

						default:
							groundHeight = CGameRegion__GetGroundHeight(pRegion, vPos.x, vPos.z);
							if ((vPos.y - groundHeight) <= 0.01f)
								alignment = PARTICLE_GROUND;
							else
								create = FALSE;
							break;
					}
					break;

				case PARTICLE_ALIGN_WALL:
					if (nEdge >= 0)
						alignment = nEdge;
					else
						create = FALSE;
					break;

				case PARTICLE_ALIGN_AUTO:
					alignment = nEdge;
					break;

				default:
			}

			// is blood in options menu enabled ?
			if (		(pEffect->m_dwFlags & PARTICLE_BEHAVIOR_BLOODEFFECT)
					&& (!CParticleSystem__BloodOn() || !Blood) )
			{
				create = FALSE;
			}

			// is impact effect enabled ?
			if (		(pEffect->m_dwFlags & PARTICLE_BEHAVIOR_IMPACTEFFECT)
					&&	CParticleSystem__BloodOn() )
			{
				create = FALSE;
			}

			if (create)
			{
				if (pEffect->m_dwFlags & PARTICLE_BEHAVIOR_GLOBALCOORD)
				{
					CMtxF__Identity(mfRot);
				}
				else
				{
					if (pEffect->m_dwFlags & PARTICLE_BEHAVIOR_AIMATPLAYER)
						qUseRotate = CInstanceHdr__GetAimAtTarget(pSource, vPos);
					else
						qUseRotate = qRotateDirection;

					CQuatern__ToMatrix(&qUseRotate, mfRot);
				}

				nParticles = pEffect->m_nParticles + CParticle__GetRandom(pEffect->m_nParticleRandom);

				for (cParticle=0; cParticle<nParticles; cParticle++)
				{
					nFrames = pEffect->m_nParticleFrames + CParticle__GetRandom(pEffect->m_nParticleFrameRandom);
					if (nFrames)
					{
						pParticle = CParticleSystem__AllocateParticle(pThis, pEffect->m_Priority);
						if (pParticle)
						{
							rpTextureSets = CCacheEntry__GetRequestedAddress(pThis->m_pceTextureSetsIndex);
							if (		(pEffect->m_dwFlags & PARTICLE_BEHAVIOR_BLOODEFFECT)
									&&	(GetApp()->m_Options.m_Blood == BLOOD_GREEN) )
							{
								// set version to swap red and green entries in palette
								rpTextureSets = (ROMAddress*) ((DWORD)rpTextureSets | CACHE_BLOCK_VERSION(1));
							}

							CTextureLoader__ConstructFromIndex(&pParticle->m_TextureLoader,
																		  &isTextureSetsIndex,
																		  rpTextureSets,
																		  pEffect->m_nTextureSet);

							pParticle->ah.ih.m_nObjType = nType;
							pParticle->m_pEffect = pEffect;

							pParticle->m_Alignment = alignment;
							pParticle->m_pSource = pSource;

							pParticle->m_cFrame		= - (float) CParticle__GetRandom(pEffect->m_nParticleDelayFramesRandom);
							pParticle->m_cFramePos  = 0.0f;

							pParticle->m_nFrames		= nFrames;

							pParticle->m_FPS = pEffect->m_FPS;

							pParticle->m_dwFlags &= ~(PARTICLE_HASHITGROUND | PARTICLE_HASHITWALL);
#ifdef PLATFORM_PORT
							pParticle->m_dwFlags &= ~PARTICLE_PLAYERSHOT;
							if (playerShot)
								pParticle->m_dwFlags |= PARTICLE_PLAYERSHOT;
#endif

							pParticle->m_cAnimFrame = 0;

							pParticle->m_nRandomFrame = -1;

							pParticle->m_Size			= SF2FLOAT(pEffect->m_Size)   + CParticle__GetRandomFloat(SF2FLOAT(pEffect->m_SizeRandom));

							if (GetApp()->m_dwCheatFlags & CHEATFLAG_QUACKMODE)
								pParticle->m_Size *= 0.35f;

							pParticle->m_SizeScaler	= SF2FLOAT(pEffect->m_Scaler) + CParticle__GetRandomFloat(SF2FLOAT(pEffect->m_ScalerRandom));

							pParticle->m_AlphaScaler = 255;

							vDirection.x = SF2FLOAT(pEffect->m_DirectionX);
							vDirection.y = SF2FLOAT(pEffect->m_DirectionY);
							vDirection.z = SF2FLOAT(pEffect->m_DirectionZ);

							vDirection = CVector3__RandomizeDirectionX(&vDirection, SF2FLOAT(pEffect->m_SprayX));
							vDirection = CVector3__RandomizeDirectionY(&vDirection, SF2FLOAT(pEffect->m_SprayY));
							vDirection = CVector3__RandomizeDirectionZ(&vDirection, SF2FLOAT(pEffect->m_SprayZ));

							vPosRand.x = SF2FLOAT(pEffect->m_PosX) + CParticle__GetRandomFloat(SF2FLOAT(pEffect->m_PosRandomX));
							vPosRand.y = SF2FLOAT(pEffect->m_PosY) + CParticle__GetRandomFloat(SF2FLOAT(pEffect->m_PosRandomY));
							vPosRand.z = SF2FLOAT(pEffect->m_PosZ) + CParticle__GetRandomFloat(SF2FLOAT(pEffect->m_PosRandomZ));

							if (pEffect->m_WallBehavior == INTERSECT_BEHAVIOR_IGNORE)
								pParticle->ah.ih.m_pCurrentRegion = NULL;
							else
								pParticle->ah.ih.m_pCurrentRegion	= pRegion;

							pParticle->ah.ih.m_vPos					= vPos;

							if ((vPosRand.x != 0) || (vPosRand.y != 0) || (vPosRand.z != 0))
							{
								CMtxF__VectorMult(mfRot, &vPosRand, &vRotPosRand);
								CVector3__Add(&vRotPosRand, &vPos, &vRotPosRand);

								CInstanceHdr__GetNearPositionAndRegion(&pParticle->ah.ih,
																					vRotPosRand,
																					&pParticle->ah.ih.m_vPos,
																					&pParticle->ah.ih.m_pCurrentRegion,
																					pEffect->m_GroundBehavior,
																					pEffect->m_InstanceBehavior);
							}

							if ((vDirection.x != 0) || (vDirection.y != 0) || (vDirection.z != 0))
							{
								CMtxF__VectorMult(mfRot, &vDirection, &vRotDir);
								vDirection = CVector3__RandomizeDirection(&vRotDir, SF2FLOAT(pEffect->m_DirectionSpray));
							}

							// delay velocity ?
								// Check for starting swoosh
								CParticle__CheckForStartingSwoosh(pParticle) ;


								// set particle velocity with no velocity delay
								CVector3__MultScaler(&pParticle->ah.m_vVelocity, &vDirection,
															SF2FLOAT(pEffect->m_Velocity) + CParticle__GetRandomFloat(SF2FLOAT(pEffect->m_VelocityRandom)));

							if (pEffect->m_dwFlags & PARTICLE_BEHAVIOR_ADDSOURCEVELOCITY)
								CVector3__Add(&pParticle->ah.m_vVelocity, &pParticle->ah.m_vVelocity, &vBaseVelocity);

							if (GetApp()->m_dwCheatFlags & CHEATFLAG_QUACKMODE)
								pParticle->m_Rotation = 0;

							pParticle->m_Rotation = SF2FLOAT(pEffect->m_Rotation) + CParticle__GetRandomFloat(SF2FLOAT(pEffect->m_RotationRandom));
							pParticle->m_RotationInc = SF2FLOAT(pEffect->m_RotationInc) + CParticle__GetRandomFloat(SF2FLOAT(pEffect->m_RotationIncRandom));

							// colors
							if (pEffect->m_RandomizeHue)
								randHue = (signed char) (RANDOM(pEffect->m_RandomizeHue) - pEffect->m_RandomizeHue/2);
							else
								randHue = 0;

							if (pEffect->m_RandomizeSaturation)
								randSat = (BYTE) RANDOM(pEffect->m_RandomizeSaturation);
							else
								randSat = 0;

							if (pEffect->m_RandomizeBrightness)
								randBri = (BYTE) RANDOM(pEffect->m_RandomizeBrightness);
							else
								randBri = 0;

							if (		(pEffect->m_dwFlags & PARTICLE_BEHAVIOR_BLOODEFFECT)
									&&	(GetApp()->m_Options.m_Blood == BLOOD_GREEN) )
							{
								r = pEffect->m_WhiteColor[1];
								g = pEffect->m_WhiteColor[0];
								b = pEffect->m_WhiteColor[2];
							}
							else
							{
								r = pEffect->m_WhiteColor[0];
								g = pEffect->m_WhiteColor[1];
								b = pEffect->m_WhiteColor[2];
							}

							GetOffsetHue(randHue, r, g, b, &r2, &g2, &b2);
							GetReducedSaturation(randSat, r2, g2, b2, &r, &g, &b);
							GetReducedBrightness(randBri, r, g, b, &r2, &g2, &b2);

							pParticle->m_WhiteColor[0] = r2;
							pParticle->m_WhiteColor[1] = g2;
							pParticle->m_WhiteColor[2] = b2;

							if (		(pEffect->m_dwFlags & PARTICLE_BEHAVIOR_BLOODEFFECT)
									&&	(GetApp()->m_Options.m_Blood == BLOOD_GREEN) )
							{
								r = pEffect->m_BlackColor[1];
								g = pEffect->m_BlackColor[0];
								b = pEffect->m_BlackColor[2];
							}
							else
							{
								r = pEffect->m_BlackColor[0];
								g = pEffect->m_BlackColor[1];
								b = pEffect->m_BlackColor[2];
							}

							GetOffsetHue(randHue, r, g, b, &r2, &g2, &b2);
							GetReducedSaturation(randSat, r2, g2, b2, &r, &g, &b);
							GetReducedBrightness(randBri, r, g, b, &r2, &g2, &b2);

							pParticle->m_BlackColor[0] = r2;
							pParticle->m_BlackColor[1] = g2;
							pParticle->m_BlackColor[2] = b2;


							pCI = &pParticle->m_CI;
							CCollisionInfo__SetParticleDefaults(pCI);

							pCI->WallBehavior				= pEffect->m_WallBehavior;
							pCI->InstanceBehavior		= pEffect->m_InstanceBehavior;
							pCI->GroundBehavior			= pEffect->m_GroundBehavior;
							pCI->GravityAcceleration 	= SF2FLOAT(pEffect->m_Gravity)        + CParticle__GetRandomFloat(SF2FLOAT(pEffect->m_GravityRandom));
							pCI->BounceReturnEnergy  	= SF2FLOAT(pEffect->m_BounceEnergy);
							pCI->GroundFriction      	= SF2FLOAT(pEffect->m_GroundFriction);

							pCI->AirFriction				= SF2FLOAT(pEffect->m_AirFriction);
							pCI->WaterFriction			= SF2FLOAT(pEffect->m_WaterFriction);

							if (pEffect->m_dwFlags & PARTICLE_BEHAVIOR_BOUNCEONLYONCE)
								pCI->dwFlags |= COLLISIONFLAG_ENDONBOUNCE;

							if (pEffect->m_Visibility != PARTICLE_VISIBLE_INVISIBLE)
								CParticleSystem__AddParticleToDrawList(pThis, pParticle);

							if (pEffect->m_dwFlags & PARTICLE_BEHAVIOR_GLARE)
							{
								v_particle_glare_pos = pParticle->ah.ih.m_vPos;
								particle_glare_color[0] = pParticle->m_WhiteColor[0];
								particle_glare_color[1] = pParticle->m_WhiteColor[1];
								particle_glare_color[2] = pParticle->m_WhiteColor[2];
								p_particle_glare = pParticle;
							}
						}
						else
						{
							break;
						}
					}
				}
			}
		}

		CUnindexedSet__Destruct(&usParticles);
		CIndexedSet__Destruct(&isTextureSetsIndex);
	}

	CIndexedSet__Destruct(&isParticleEffects);
	CUnindexedSet__Destruct(&usTypes);
}

void CParticleSystem__Advance(CParticleSystem *pThis)
{
	CParticle	*pParticle, *pCurrent;
	float			prevFrameInc;

	prevFrameInc = frame_increment;
	frame_increment *= particle_speed_scaler;

	pParticle = pThis->m_pActiveHead;
	while (pParticle)
	{
		pCurrent = pParticle;
		pParticle = pParticle->m_pNext;

		if ((pCurrent->m_cFrame < pCurrent->m_nFrames) && (pCurrent->m_nFrames != 1) &&
			 (!(pCurrent->m_dwFlags & PARTICLE_DELETE)))
		{
			if (CBoundsRect__InRect(&actor_bounds_rect, &pCurrent->ah.ih.m_vPos))
			{
				CParticle__Advance(pCurrent);

				pCurrent->m_cFrame += frame_increment;
			}
			else
			{
				CParticleSystem__DeallocateParticle(pThis, pCurrent);
			}
		}
		else
		{
			CParticle__Done(pCurrent);
			CParticleSystem__DeallocateParticle(pThis, pCurrent);
		}
	}

	frame_increment = prevFrameInc;
}

void CParticleSystem__DetonateGrenade(CParticleSystem *pThis)
{
	CParticle	*pParticle;

	pParticle = pThis->m_pActiveTail;
	while (pParticle)
	{
		if (pParticle->ah.ih.m_nObjType == PARTICLE_TYPE_GRENADE)
		{
			pParticle->m_cFrame = pParticle->m_nFrames;
			break;
		}

		pParticle = pParticle->m_pLast;
	}
}

void CParticleSystem__DetonateAllGrenades(CParticleSystem *pThis)
{
	CParticle	*pParticle;
	int			time;

	time = 1;

	pParticle = pThis->m_pActiveTail;
	while (pParticle)
	{
		if (pParticle->ah.ih.m_nObjType == PARTICLE_TYPE_GRENADE)
		{
			time += 2;
			pParticle->m_cFrame = pParticle->m_nFrames - time;
		}

		pParticle = pParticle->m_pLast;
	}
}

void CParticleSystem__RequestData(CParticleSystem *pThis, CCartCache *pCache,
											 ROMAddress *rpParticleEffectsAddress,
											 DWORD ParticleEffectsSize,
											 CCacheEntry *pceTextureSetsIndex)
{
	pThis->m_pCache = pCache;
	pThis->m_pceTextureSetsIndex = pceTextureSetsIndex;

   pThis->m_pceParticleEffects = NULL;
	CCartCache__RequestBlock(pThis->m_pCache,
									 pThis, (pfnCACHENOTIFY) CParticleSystem__DecompressParticles, NULL,
									 &pThis->m_pceParticleEffects,
									 rpParticleEffectsAddress, ParticleEffectsSize,
									 "Particle Effects");
}

void CParticleSystem__DecompressParticles(CParticleSystem *pThis, CCacheEntry **ppceTarget)
{
	CIndexedSet				isParticleEffects;
	void						*pbParticles,
								*pbImpacts;
	CUnindexedSet			usParticles,
								usImpacts;
	CROMParticleEffect	*effects;
	CROMParticleImpact	*impacts;
	int						cEffect, nEffects;



	if (!CCacheEntry__Decompress(pThis->m_pceParticleEffects))
		return;

	CIndexedSet__ConstructFromRawData(&isParticleEffects,
												 CCacheEntry__GetData(pThis->m_pceParticleEffects),
												 FALSE);

	pbParticles = CIndexedSet__GetBlock(&isParticleEffects, CART_PARTICLEEFFECTS_usParticles);
	CUnindexedSet__ConstructFromRawData(&usParticles, pbParticles, FALSE);
	effects = (CROMParticleEffect*) CUnindexedSet__GetBasePtr(&usParticles);
	nEffects = CUnindexedSet__GetBlockCount(&usParticles);

	pbImpacts = CIndexedSet__GetBlock(&isParticleEffects, CART_PARTICLEEFFECTS_usImpacts);
	CUnindexedSet__ConstructFromRawData(&usImpacts, pbImpacts, FALSE);
	impacts = (CROMParticleImpact*) CUnindexedSet__GetBasePtr(&usImpacts);

#ifdef PLATFORM_PORT
	/* PORT: the whole CROMParticleEffect/CROMParticleImpact payload is big-endian in the cart, so swap
	 * every multi-byte field in place, once (this is the one-shot RNC decompress callback). Without
	 * this: m_pImpact index is byte-swapped -> &impacts[wild] -> SEGV in CParticle__EndLife;
	 * m_nParticles/SF physics are garbage -> wrong/no particles. BYTE fields (colors, behaviors,
	 * priority, randomize*) are endian-safe and left raw. SF = WORD. */
	{ int _e, _i, _c, _ni = CUnindexedSet__GetBlockCount(&usImpacts);
	  for (_i = 0; _i < _ni; _i++)
	    for (_c = 0; _c < PARTICLE_IMPACTS_AMT; _c++) {
	      impacts[_i].m_ImpactEventType   [_c] = ORDERBYTES(impacts[_i].m_ImpactEventType   [_c]);
	      impacts[_i].m_ImpactEventNumber [_c] = ORDERBYTES(impacts[_i].m_ImpactEventNumber [_c]);
	      impacts[_i].m_ImpactParticleType[_c] = ORDERBYTES(impacts[_i].m_ImpactParticleType[_c]);
	      impacts[_i].m_ImpactSoundType   [_c] = ORDERBYTES(impacts[_i].m_ImpactSoundType   [_c]); }
	  for (_e = 0; _e < nEffects; _e++) {
	    CROMParticleEffect *_p = &effects[_e];
	    _p->m_pImpact = (CROMParticleImpact*) ORDERBYTES((DWORD)(unsigned long) _p->m_pImpact);  /* swap index BEFORE fixup */
	    _p->m_dwFlags = ORDERBYTES(_p->m_dwFlags);
	    _p->m_nTextureSet = ORDERBYTES(_p->m_nTextureSet);
	    _p->m_nParticles = ORDERBYTES(_p->m_nParticles);
	    _p->m_nParticleRandom = ORDERBYTES(_p->m_nParticleRandom);
	    _p->m_nParticleFrames = ORDERBYTES(_p->m_nParticleFrames);
	    _p->m_nParticleFrameRandom = ORDERBYTES(_p->m_nParticleFrameRandom);
	    _p->m_nParticleDelayFramesRandom = ORDERBYTES(_p->m_nParticleDelayFramesRandom);
	    _p->m_BounceEnergy = ORDERBYTES(_p->m_BounceEnergy);
	    _p->m_DirectionSpray = ORDERBYTES(_p->m_DirectionSpray);
	    _p->m_SprayX = ORDERBYTES(_p->m_SprayX); _p->m_SprayY = ORDERBYTES(_p->m_SprayY); _p->m_SprayZ = ORDERBYTES(_p->m_SprayZ);
	    _p->m_DirectionX = ORDERBYTES(_p->m_DirectionX); _p->m_DirectionY = ORDERBYTES(_p->m_DirectionY); _p->m_DirectionZ = ORDERBYTES(_p->m_DirectionZ);
	    _p->m_Gravity = ORDERBYTES(_p->m_Gravity); _p->m_GravityRandom = ORDERBYTES(_p->m_GravityRandom);
	    _p->m_GroundFriction = ORDERBYTES(_p->m_GroundFriction); _p->m_FpsVelThreshold = ORDERBYTES(_p->m_FpsVelThreshold);
	    _p->m_AirFriction = ORDERBYTES(_p->m_AirFriction); _p->m_WaterFriction = ORDERBYTES(_p->m_WaterFriction);
	    _p->m_Size = ORDERBYTES(_p->m_Size); _p->m_SizeRandom = ORDERBYTES(_p->m_SizeRandom);
	    _p->m_Scaler = ORDERBYTES(_p->m_Scaler); _p->m_ScalerRandom = ORDERBYTES(_p->m_ScalerRandom);
	    _p->m_Velocity = ORDERBYTES(_p->m_Velocity); _p->m_VelocityRandom = ORDERBYTES(_p->m_VelocityRandom);
	    _p->m_PosRandomX = ORDERBYTES(_p->m_PosRandomX); _p->m_PosRandomY = ORDERBYTES(_p->m_PosRandomY); _p->m_PosRandomZ = ORDERBYTES(_p->m_PosRandomZ);
	    _p->m_Rotation = ORDERBYTES(_p->m_Rotation); _p->m_RotationRandom = ORDERBYTES(_p->m_RotationRandom);
	    _p->m_RotationInc = ORDERBYTES(_p->m_RotationInc); _p->m_RotationIncRandom = ORDERBYTES(_p->m_RotationIncRandom);
	    _p->m_RotationPivotX = ORDERBYTES(_p->m_RotationPivotX); _p->m_RotationPivotY = ORDERBYTES(_p->m_RotationPivotY);
	    _p->m_PosX = ORDERBYTES(_p->m_PosX); _p->m_PosY = ORDERBYTES(_p->m_PosY); _p->m_PosZ = ORDERBYTES(_p->m_PosZ);
	  } }
#endif

	for (cEffect=0; cEffect<nEffects; cEffect++)
		effects[cEffect].m_pImpact = &impacts[(int) effects[cEffect].m_pImpact];

	CIndexedSet__Destruct(&isParticleEffects);
	CUnindexedSet__Destruct(&usParticles);
	CUnindexedSet__Destruct(&usImpacts;);
}

// LEAVES IN 1 CYCLE MODE
#ifdef PLATFORM_PORT
/* PART-LEAN (#43/#28): a run of particles on one texture set repeats CTextureLoader__RequestTextureSet and GetTextureInfo. A request that
 * HITS only stores the resident entry (and ages it) and the info is a pure function of that entry, so the result is kept while no other cart
 * request has run in between: the memo is dropped at the start of every particle-system draw and on any failed request. */
static struct
{
	CCartCache		*pCache;
	ROMAddress		*rp;
	DWORD				size;
	CCacheEntry		*pce;
	CTextureInfo	info;
} s_partMemo;
unsigned long g_partMemoHits, g_partMemoMisses;   /* diag counters: requests skipped / performed */
#endif

#ifdef PLATFORM_PORT
/* FAR BAND for particles (split policy, draw distance above 1x): a particle outside the gameplay view rect/volume
 * but inside the VISUAL frustum is drawn too. CParticle__Draw writes m_cFrame (a run-once effect is ended early,
 * which ends the particle), m_nRandomFrame and m_cAnimFrame, so those are put back: the draw changes no state.
 * The stock test and its swoosh branch below run unchanged. Particles only exist inside the anim rect. */
static void CParticle__DrawFarBand(CParticle *pParticle, Gfx **ppDLP, CCartCache *pCache, CROMBounds *pBounds)
{
	float		cFrame;
	int			cAnimFrame, nRandomFrame;

	if (!CEngineApp__FarBand())
		return;
	if (		CBoundsRect__IsOverlappingBounds(&view_bounds_rect, pBounds)
			&& CViewVolume__IsOverlappingBounds(&view_volume, pBounds) )
		return;   /* drawn by the stock test */
	if (!CEngineApp__FarVisibleBounds(pBounds))
		return;

	cFrame = pParticle->m_cFrame;
	cAnimFrame = pParticle->m_cAnimFrame;
	nRandomFrame = pParticle->m_nRandomFrame;
	CParticle__Draw(pParticle, ppDLP, pCache);
	pParticle->m_cFrame = cFrame;
	pParticle->m_cAnimFrame = cAnimFrame;
	pParticle->m_nRandomFrame = nRandomFrame;
}

/* FAR EMITTERS (split policy, draw distance above 1x). A static instance with events (a torch, a brazier, steam,
 * foam) spawns its particles only while it overlaps the anim rect (it is on the static-events list), and a particle
 * dies when it leaves the rect. Beyond the rect the flame does not exist, so the scenery band drew the torch without
 * it and the flame popped in at the anim rect, well in front of the pushed-back fog. Each such emitter in the visual
 * frustum gets one billboard per particle effect its events spawn, built from the effect definition the way
 * CParticleSystem__CreateParticle builds a particle but with the mean in place of every random draw, at the point
 * the event fires, cycling through the particle's life so an animated flame still flickers.
 *
 * Game state is unchanged by construction: no particle is allocated, the RNG is not drawn, and only render state
 * is written (the scratch particle, the particle texture memo). The static's event table is read in place from the
 * cart image (CART_ROM_BYTES: the object index and the static events are raw blocks), so the cache is not asked for
 * them, and the texture set is only PEEKED (g_cartPeekOnly, see CGameObjectInstance__DrawStill): the resident one, or else
 * the far store's (cart.c CCartCache__FarStoreBlock), so a flame that has not been near yet still draws.
 * Nearest emitters first, at most FARVIS_EMITTERS_MAX of them and FARVIS_EMITTER_SPRITES_MAX billboards a frame.
 * The emitters are copied when the scenery band finds them (CParticleSystem__FarEmitterConsider) because a static
 * lives in its grid section's cache block, and they are drawn after the live particles, in the same state. */

typedef struct
{
	ROMAddress		*rpObjectIndex;
	Mtx				mOrientation;
	CGameRegion		*pRegion;
	float			d2;
} CFarEmitter;

static struct
{
	DWORD			frame;		/* frame_number the list was collected on */
	int				n;
	CFarEmitter		a[FARVIS_EMITTERS_MAX];
	float			clock;		/* particle time, as a live particle's m_cFrame advances (CParticleSystem__DrawFarEmitters) */
} s_farEmit;

/* The particle type a static event spawns, -1 for an event that spawns none. AI_SEvent_GenericN spawns
 * PARTICLE_TYPE_GENERICN; both id ranges come in runs of consecutive ids, and these are the runs the two share
 * (tools/test_far_emitter_types.py checks them against the headers and the handlers in ai.c). */
static int CParticle__StaticEventType(int nEvent)
{
	static const struct { short ev1, evN, type1; } runs[] =
	{
		{ AI_SEVENT_GENERIC1,	AI_SEVENT_GENERIC30,	PARTICLE_TYPE_GENERIC1		},
		{ AI_SEVENT_GENERIC31,	AI_SEVENT_GENERIC100,	PARTICLE_TYPE_GENERIC31		},
		{ AI_SEVENT_GENERIC101,	AI_SEVENT_GENERIC160,	PARTICLE_TYPE_GENERIC101	},
		{ AI_SEVENT_GENERIC161,	AI_SEVENT_GENERIC200,	PARTICLE_TYPE_GENERIC161	},
		{ AI_SEVENT_GENERIC201,	AI_SEVENT_GENERIC260,	PARTICLE_TYPE_GENERIC201	},
	};
	int c;

	if (nEvent == AI_SEVENT_WATER_FOAM)
		return PARTICLE_TYPE_WATER_FOAM;
	if (nEvent == AI_SEVENT_WATER_STEAM)
		return PARTICLE_TYPE_WATER_STEAM;
	for (c=0; c<(int) (sizeof(runs)/sizeof(runs[0])); c++)
		if (nEvent >= runs[c].ev1 && nEvent <= runs[c].evN)
			return runs[c].type1 + (nEvent - runs[c].ev1);
	return -1;
}

/* Called by the scenery band of CScene__DrawEnvironment for an active static with events that is in the visual
 * frustum but outside the anim rect. Keeps the nearest FARVIS_EMITTERS_MAX of the frame. */
void CParticleSystem__FarEmitterConsider(CGameStaticInstance *pStat)
{
	CVector3	*pvEye = &GetApp()->m_vTCorners[0];
	float		dx, dz, d2;
	int			c;

	if (s_farEmit.frame != frame_number)
	{
		s_farEmit.frame = frame_number;
		s_farEmit.n = 0;
	}
	dx = 0.5f*(pStat->m_Bounds.m_vMin.x + pStat->m_Bounds.m_vMax.x) - pvEye->x;
	dz = 0.5f*(pStat->m_Bounds.m_vMin.z + pStat->m_Bounds.m_vMax.z) - pvEye->z;
	d2 = dx*dx + dz*dz;
	c = CEngineApp__FarListSlot(s_farEmit.a, sizeof(CFarEmitter), offsetof(CFarEmitter, d2), &s_farEmit.n, FARVIS_EMITTERS_MAX, d2);
	if (c < 0)
		return;
	s_farEmit.a[c].rpObjectIndex = pStat->m_rpObjectIndexAddress;
	s_farEmit.a[c].mOrientation = pStat->m_mOrientation;
	s_farEmit.a[c].pRegion = pStat->ih.m_pCurrentRegion;
	s_farEmit.a[c].d2 = d2;
}

/* Build the particle an effect would spawn at vPos, at its birth, with the mean of each random term; FALSE when the
 * effect would not be spawned by a far static (near-only, blood or impact effects, and ground or wall alignment, which
 * need an edge) or spawns nothing on average. CParticle__AgeFar then ages it. */
static BOOL CParticle__BuildFar(CParticle *pThis, CROMParticleEffect *pEffect, int nType,
										  CIndexedSet *pisTextureSetsIndex, ROMAddress *rpTextureSets,
										  CVector3 *pvPos, CGameRegion *pRegion)
{
	int		alignment, nFrames, nRandom, nMin, nMax, n, nSum;
	float	coverage;

	if (pEffect->m_dwFlags & (PARTICLE_BEHAVIOR_PLAYONLYWHENNEAR | PARTICLE_BEHAVIOR_BLOODEFFECT | PARTICLE_BEHAVIOR_IMPACTEFFECT))
		return FALSE;
	switch (pEffect->m_Alignment)
	{
		case PARTICLE_ALIGN_YAXIS:	alignment = PARTICLE_SCREENY;	break;
		case PARTICLE_ALIGN_SCREEN:	alignment = PARTICLE_SCREEN;	break;
		case PARTICLE_ALIGN_UP:		alignment = PARTICLE_UP;		break;
		case PARTICLE_ALIGN_AUTO:	alignment = PARTICLE_NOEDGE;	break;	/* a static spawns with no edge (AI_DoParticle) */
		default:					return FALSE;
	}
	if (pEffect->m_WallBehavior == INTERSECT_BEHAVIOR_IGNORE)
		pRegion = NULL;
	else if (!pRegion && alignment == PARTICLE_UP)
		return FALSE;	/* the orientation build reads the ground height under it */

	/* Particles per event, averaged over the uniform count the RNG would pick (CParticle__GetRandom). An event fires
	 * about once a frame, so a particle that lives nFrames is on screen about mean*nFrames times over: one billboard
	 * at full alpha when that is 1 or more (once at most for a create-once effect), fainter for a sparse effect. */
	nRandom = pEffect->m_nParticleRandom;
	nMin = pEffect->m_nParticles + ((nRandom < 0) ? nRandom : 0);
	nMax = pEffect->m_nParticles + ((nRandom > 0) ? nRandom : 0);
	for (n=nMin, nSum=0; n<=nMax; n++)
		nSum += (n > 0) ? n : 0;
	nFrames = pEffect->m_nParticleFrames + pEffect->m_nParticleFrameRandom/2;
	if (!nSum || nFrames < 1)
		return FALSE;
	coverage = (float) nSum/(float) (nMax - nMin + 1);
	if (!(pEffect->m_dwFlags & PARTICLE_BEHAVIOR_CREATEONCE))
		coverage *= nFrames;

	memset(pThis, 0, sizeof(*pThis));
	CTextureLoader__ConstructFromIndex(&pThis->m_TextureLoader, pisTextureSetsIndex, rpTextureSets, pEffect->m_nTextureSet);
	pThis->ah.ih.m_Type = I_PARTICLE;
	pThis->ah.ih.m_nObjType = nType;
	pThis->ah.ih.m_pCurrentRegion = pRegion;
	pThis->ah.ih.m_vPos.x = pvPos->x + SF2FLOAT(pEffect->m_PosX) + 0.5f*SF2FLOAT(pEffect->m_PosRandomX);
	pThis->ah.ih.m_vPos.y = pvPos->y + SF2FLOAT(pEffect->m_PosY) + 0.5f*SF2FLOAT(pEffect->m_PosRandomY);
	pThis->ah.ih.m_vPos.z = pvPos->z + SF2FLOAT(pEffect->m_PosZ) + 0.5f*SF2FLOAT(pEffect->m_PosRandomZ);
	pThis->m_pEffect = pEffect;
	pThis->m_Alignment = alignment;
	pThis->m_nFrames = nFrames;
	pThis->m_FPS = pEffect->m_FPS;
	pThis->m_nRandomFrame = -1;
	pThis->m_AlphaScaler = (UINT8) (255.0f*min(1.0f, coverage));
	pThis->m_Size = SF2FLOAT(pEffect->m_Size) + 0.5f*SF2FLOAT(pEffect->m_SizeRandom);
	pThis->m_SizeScaler = SF2FLOAT(pEffect->m_Scaler) + 0.5f*SF2FLOAT(pEffect->m_ScalerRandom);
	pThis->m_Rotation = SF2FLOAT(pEffect->m_Rotation) + 0.5f*SF2FLOAT(pEffect->m_RotationRandom);
	pThis->m_RotationInc = SF2FLOAT(pEffect->m_RotationInc) + 0.5f*SF2FLOAT(pEffect->m_RotationIncRandom);
	memcpy(pThis->m_WhiteColor, pEffect->m_WhiteColor, sizeof(pThis->m_WhiteColor));
	memcpy(pThis->m_BlackColor, pEffect->m_BlackColor, sizeof(pThis->m_BlackColor));
	return TRUE;
}

/* Age a far billboard the way the live particle ages, from the particle time `clock` (its own phase added): every
 * logic step adds the step to m_cFrame, and m_cFrame*FPS/FRAME_FPS to the bitmap position (CParticle__Advance). A
 * live particle is spawned again one step after it ends: when its life is over, or, for a run-once animation, when
 * its last bitmap has been drawn (CParticle__Draw ends it there), so the billboard runs through that cycle. The life
 * frame and the bitmap therefore advance continuously at the live rate, and a run-once flame shows each bitmap once
 * per cycle, as the near flame does. nBitmaps is the texture set's bitmap count. FALSE when the size has shrunk away. */
static BOOL CParticle__AgeFar(CParticle *pThis, int nBitmaps, float clock)
{
	extern float		g_turok_anim_step;	/* the last logic step's frame_increment (tengine.c) */
	CROMParticleEffect	*pEffect = pThis->m_pEffect;
	float				step = (g_turok_anim_step > 0.0f) ? g_turok_anim_step : 1.0f,
						bitmapsPerFrame = pThis->m_FPS*(1.0f/FRAME_FPS)*particle_speed_scaler,
						life = (float) pThis->m_nFrames,
						age;
	int					cStep, nSteps;

	if (pEffect->m_Playback == PARTICLE_PLAYBACK_RUNONCE && bitmapsPerFrame > 0.0f && (nBitmaps - 1)/bitmapsPerFrame < life)
		life = (nBitmaps - 1)/bitmapsPerFrame;
	life += step;
	age = clock - life*(int) (clock/life);

	pThis->m_cFrame = age;
	pThis->m_cFramePos = age*bitmapsPerFrame;
	pThis->m_Rotation += pThis->m_RotationInc*age;
	if (pEffect->m_dwFlags & PARTICLE_BEHAVIOR_SCALELINEAR)
		pThis->m_Size = min(400*SCALING_FACTOR, pThis->m_Size + pThis->m_SizeScaler*SCALING_FACTOR*age);
	else
	{
		nSteps = (int) (age/step);
		for (cStep=0; cStep<nSteps; cStep++)
			pThis->m_Size += (min(400*SCALING_FACTOR, pThis->m_Size*pThis->m_SizeScaler) - pThis->m_Size)*step;
	}
	return pThis->m_Size > 0;
}

/* After CParticleSystem__Draw (CScene__DrawParticles): the billboards of this frame's far emitters (see FAR EMITTERS
 * above), in the particle draw state that function sets up, set up again here (the same values) because there may
 * have been no live particle to draw. */
void CParticleSystem__DrawFarEmitters(CParticleSystem *pThis, Gfx **ppDLP)
{
	static CParticle	s_far;		/* scratch: CParticle__Draw takes a particle */
	CFarEmitter			*pFar;
	CIndexedSet			isParticleEffects, isTextureSetsIndex, isObjectIndex;
	CUnindexedSet		usTypes, usParticles, usEvents;
	CROMParticleEffect	*effects;
	CROMEventEntry		*events;
	ROMAddress			*rpEvents, *rpTextureSets;
	DWORD				*types, eventsSize;
	CMtxF				mfOrient;
	CVector3			vOffset, vWorld;
	CTextureInfo		textureInfo;
	int					cEmitter, cEvent, nEvents, nEffects, nType, cEffect, first, last, nSprites = 0;

	if (s_farEmit.frame != frame_number || !s_farEmit.n || !(pThis->m_pceParticleEffects && pThis->m_pceTextureSetsIndex))
		return;
	/* particle time runs as a live particle's (CParticleSystem__Advance): by frame_increment on a logic step, 0 on a
	 * render-only present, scaled by particle_speed_scaler (slow in spiritual time, 0 while paused). It only has to
	 * run while far emitters are drawn: its phase is arbitrary, so a frame without any does not need to step it. */
	s_farEmit.clock += frame_increment*particle_speed_scaler;

	s_partMemo.pCache = NULL;
	CQuatern__ToMatrix(&GetApp()->m_qViewAlignNoZ, mf_particle_facescreen);
	CMtxF__RotateY(mf_particle_facescreen_yaxis, GetApp()->m_RotY);
	turok_native_walk_geometry_mode((uint32_t) (G_LIGHTING | G_CULL_BACK | G_TEXTURE_GEN), 0u);

	/* GetDataPtr: reading the two resident tables is not an access (no age, no LRU move) */
	CIndexedSet__ConstructFromRawData(&isParticleEffects, CCacheEntry__GetDataPtr(pThis->m_pceParticleEffects), FALSE);
	CUnindexedSet__ConstructFromRawData(&usTypes, CIndexedSet__GetBlock(&isParticleEffects, CART_PARTICLEEFFECTS_usTypes), FALSE);
	CUnindexedSet__ConstructFromRawData(&usParticles, CIndexedSet__GetBlock(&isParticleEffects, CART_PARTICLEEFFECTS_usParticles), FALSE);
	types = CUnindexedSet__GetBasePtr(&usTypes);
	nEffects = CUnindexedSet__GetBlockCount(&usTypes);
	effects = (CROMParticleEffect*) CUnindexedSet__GetBasePtr(&usParticles);
	CIndexedSet__ConstructFromRawData(&isTextureSetsIndex, CCacheEntry__GetDataPtr(pThis->m_pceTextureSetsIndex), FALSE);
	rpTextureSets = CCacheEntry__GetRequestedAddress(pThis->m_pceTextureSetsIndex);

	g_cartPeekOnly = TRUE;
	for (cEmitter=0; cEmitter<s_farEmit.n && nSprites<FARVIS_EMITTER_SPRITES_MAX; cEmitter++)
	{
		pFar = &s_farEmit.a[cEmitter];
		CIndexedSet__ConstructFromRawData(&isObjectIndex, CART_ROM_BYTES(pFar->rpObjectIndex), FALSE);
		rpEvents = CIndexedSet__GetROMAddressAndSize(&isObjectIndex, pFar->rpObjectIndex, CART_GRAPHOBJ_usStaticEvents, &eventsSize);
		CUnindexedSet__ConstructFromRawData(&usEvents, CART_ROM_BYTES(rpEvents), FALSE);
		events = (CROMEventEntry*) CUnindexedSet__GetBasePtr(&usEvents);
		nEvents = CUnindexedSet__GetBlockCount(&usEvents);
		CMtxF__FromMtx(mfOrient, pFar->mOrientation);

		for (cEvent=0; cEvent<nEvents && nSprites<FARVIS_EMITTER_SPRITES_MAX; cEvent++)
		{
			nType = CParticle__StaticEventType(ORDERBYTES(events[cEvent].m_nEvent));
			if (nType < 0 || !BinaryRange(types, nEffects, nType, &first, &last))
				continue;
			/* where CGameStaticInstance__SendEvents fires it */
			vOffset.x = ORDERBYTES(events[cEvent].m_vOffset.x);
			vOffset.y = ORDERBYTES(events[cEvent].m_vOffset.y);
			vOffset.z = ORDERBYTES(events[cEvent].m_vOffset.z);
			CMtxF__VectorMult(mfOrient, &vOffset, &vWorld);
			for (cEffect=first; cEffect<=last && nSprites<FARVIS_EMITTER_SPRITES_MAX; cEffect++)
			{
				if (!CParticle__BuildFar(&s_far, &effects[cEffect], nType, &isTextureSetsIndex, rpTextureSets, &vWorld, pFar->pRegion))
					continue;
				/* the bitmap count sets a run-once cycle (CParticle__AgeFar); the set is peeked, or built by the far store */
				if (!CTextureLoader__RequestTextureSet(&s_far.m_TextureLoader, pThis->m_pCache, "Particle Texture Set (far)"))
					continue;
				CTextureLoader__GetTextureInfo(&s_far.m_TextureLoader, &textureInfo);
				/* the phase is offset by the position so neighbouring torches do not flicker in step */
				if (!CParticle__AgeFar(&s_far, textureInfo.m_nBitmaps,
											  s_farEmit.clock + (float) (((int) vWorld.x*7 + (int) vWorld.z*13) & 63)))
					continue;
				CParticle__Draw(&s_far, ppDLP, pThis->m_pCache);
				nSprites++;
			}
		}
		CUnindexedSet__Destruct(&usEvents);
		CIndexedSet__Destruct(&isObjectIndex);
	}
	g_cartPeekOnly = FALSE;
	s_partMemo.pCache = NULL;	/* the memo may name a far store entry: never hand that to a live particle */

	CIndexedSet__Destruct(&isTextureSetsIndex);
	CUnindexedSet__Destruct(&usParticles);
	CUnindexedSet__Destruct(&usTypes);
	CIndexedSet__Destruct(&isParticleEffects);
}
#endif

void CParticleSystem__Draw(CParticleSystem *pThis, Gfx **ppDLP)
{
	CParticle		*pParticle;
	CROMBounds		bounds;
	float				diag, diagD2;

	if (pThis->m_pceParticleEffects)
		CCacheEntry__ResetAge(pThis->m_pceParticleEffects);

	if (pThis->m_pActiveHead)
	{

		/* ★ P5 (TUROK_GBI_DL) — the emits in this prologue are GBI-only: every particle stages its
		 * own native material (CParticle__Draw sets the key from current_combine_mode/
		 * current_render_mode and key.flags = MIRROR_S|MIRROR_T itself), so nothing native reads the
		 * dither/cycle-type/geometry-mode state. The two MATRIX builds below are NOT emits —
		 * CParticle__CalculateOrientationMatrix uses mf_particle_facescreen(_yaxis) — so they stay
		 * outside the gate. */

#ifdef PLATFORM_PORT
		s_partMemo.pCache = NULL;
#endif
		CQuatern__ToMatrix(&GetApp()->m_qViewAlignNoZ, mf_particle_facescreen);
		CMtxF__RotateY(mf_particle_facescreen_yaxis, GetApp()->m_RotY) ;


		/* ★ STATE HALF: e718ccc removed CParticleSystem__Draw's ClearGeometryMode(
		 * LIGHTING|CULL_BACK|TEXTURE_GEN) with the =1 branches. Each particle's explicit
		 * state is built from these ops; this walk call keeps the inherited geometry
		 * funnel mirror exact. FOG is intentionally NOT cleared here — the reference
		 * inherited it (S7 pattern, 36b1d65). */
		turok_native_walk_geometry_mode((uint32_t) (G_LIGHTING | G_CULL_BACK | G_TEXTURE_GEN), 0u);

		pParticle = pThis->m_pDrawHead;
		while (pParticle)
		{
			diag =  1.414213562373f*pParticle->m_Size;
			diagD2 = 0.5f*diag;

			bounds.m_vMin.x = pParticle->ah.ih.m_vPos.x - diagD2;
			bounds.m_vMax.x = pParticle->ah.ih.m_vPos.x + diagD2;
			bounds.m_vMin.y = pParticle->ah.ih.m_vPos.y - diagD2;
			bounds.m_vMax.y = pParticle->ah.ih.m_vPos.y + diag;
			bounds.m_vMin.z = pParticle->ah.ih.m_vPos.z - diagD2;
			bounds.m_vMax.z = pParticle->ah.ih.m_vPos.z + diagD2;

#ifdef PLATFORM_PORT
			CParticle__DrawFarBand(pParticle, ppDLP, pThis->m_pCache, &bounds);
#endif
			// draw particle if visible, if not visible, still add swooshes
			if (		CBoundsRect__IsOverlappingBounds(&view_bounds_rect, &bounds)
					&& CViewVolume__IsOverlappingBounds(&view_volume, &bounds) )
			{
				CParticle__Draw(pParticle, ppDLP, pThis->m_pCache);
			}
			else if (pParticle->m_ActiveSwooshes)
			{
				CParticle__CalculateOrientationMatrix(pParticle, NULL,NULL) ;
				CFxSystem__CheckForAddingParticleSwooshEdge(&GetApp()->m_FxSystem, pParticle, &CParticle__GetOrientationMatrix(pParticle)) ;
			}

			pParticle = pParticle->m_pDrawNext;
		}


	}
}

// process impact collision here
void CParticle__Advance(CParticle *pThis)
{
	float			newSize;

	if (pThis->m_cFrame < 0)
		return;

	if (pThis->m_pEffect->m_FpsVelThreshold)
		pThis->m_FPS = pThis->m_pEffect->m_FPS * min(1, CVector3__Magnitude(&pThis->ah.m_vVelocity) / SF2FLOAT(pThis->m_pEffect->m_FpsVelThreshold));

	pThis->m_cFramePos += frame_increment*pThis->m_FPS*(1.0f/FRAME_FPS)*particle_speed_scaler;

	if (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_SCALELINEAR)
	{
		pThis->m_Size += pThis->m_SizeScaler*SCALING_FACTOR*frame_increment;
		pThis->m_Size = min(400*SCALING_FACTOR, pThis->m_Size);
	}
	else
	{
		newSize = min(400*SCALING_FACTOR, pThis->m_Size*pThis->m_SizeScaler);
		pThis->m_Size += (newSize - pThis->m_Size)*frame_increment;
		if (pThis->m_Size < 0)
		{
			CParticle__Done(pThis);
			CParticle__Delete(pThis);
			return;
		}
	}

	if ((GetApp()->m_dwCheatFlags & CHEATFLAG_QUACKMODE) == 0)
	{
		pThis->m_Rotation += (pThis->m_RotationInc * frame_increment);
	}

	// update every frame particle stuff
	CParticle__EveryFrame(pThis);

	// don't do collision if particle has come to rest
	if (		((pThis->m_CI.GravityAcceleration == 0) || ((pThis->ah.ih.m_vPos.y == 0) && (pThis->m_CI.GravityAcceleration < 0)))
			&& (CVector3__MagnitudeSquared(&pThis->ah.m_vVelocity) < 0.001f) )
	{
		return;
	}

	CAnimInstanceHdr__Collision3(&pThis->ah, pThis->ah.ih.m_vPos, &pThis->m_CI);

	// update glare effect on particle ?
	if (pThis == p_particle_glare)
		v_particle_glare_pos = pThis->ah.ih.m_vPos;

	// velocity delay ?
//			// Check for starting swoosh
//
//
//			// TEMP - vDirection needs to rotate as turok changes view direction
//
//			// set particle velocity with no velocity delay

	// collision
	if (pThis->m_CI.pWaterCollisionRegion)
	{
		CParticle__WaterSurfaceCollision(pThis);

		pThis->m_dwFlags |= PARTICLE_HASHITGROUND;
	}

	if (pThis->m_dwFlags & PARTICLE_ALLOCATED)
	{
		if (pThis->m_CI.pWallCollisionRegion)
		{
			if (!(pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_NOWALLSPAWN))
				CParticle__WallCollision(pThis);

			pThis->m_dwFlags |= PARTICLE_HASHITWALL;
			if (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_BOUNCEONLYONCE)
				pThis->m_CI.WallBehavior = INTERSECT_BEHAVIOR_STICK;
		}

		if (pThis->m_dwFlags & PARTICLE_ALLOCATED)
		{
			if (pThis->m_CI.pInstanceCollision)
				CParticle__InstanceCollision(pThis);

			if (pThis->m_dwFlags & PARTICLE_ALLOCATED)
			{
				if (		(pThis->m_CI.nGroundCollisionType != GROUNDCOLLISION_NONE)
						&& !(pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_NOGRDSPAWN) )
				{
					if (pThis->m_CI.nGroundCollisionType == GROUNDCOLLISION_GROUND)
							CParticle__GroundCollision(pThis);
					else	// (pThis->m_CI.nGroundCollisionType == GROUNDCOLLISION_CEILING)
							CParticle__CeilingCollision(pThis);

					pThis->m_dwFlags |= PARTICLE_HASHITGROUND;
				}
			}
		}
	}
}


// particle wall collision
//
void CParticle__WallCollision(CParticle *pThis)
{
	// declare variables
	int						nWall,
								nParticleType,
								nEventType,
								nSoundType;
	float						EventNumber;
	CROMParticleEffect	*pEffect;

	// don't do anything on second wall hit
	if (!(		(pThis->m_dwFlags & PARTICLE_HASHITWALL)
				&& (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_BOUNCEONLYONCE) ))
	{
		nWall   = CGameRegion__GetWallMaterial(pThis->ah.ih.m_pCurrentRegion);
		pEffect = pThis->m_pEffect;

		nParticleType = pEffect->m_pImpact->m_ImpactParticleType[nWall];
		nEventType    = pEffect->m_pImpact->m_ImpactEventType   [nWall];
		EventNumber   = pEffect->m_pImpact->m_ImpactEventNumber [nWall];
		nSoundType    = pEffect->m_pImpact->m_ImpactSoundType   [nWall];


		if (nParticleType != (WORD) -1)
			CParticle__SpawnWallCollision(pThis, nParticleType);

		if (nEventType != (WORD) -1)
			AI_Event_Dispatcher(&pThis->ah.ih, pThis->m_pSource, nEventType, AI_SPECIES_ALL, pThis->m_CI.vWallCollisionPos, EventNumber);

		if (nSoundType != (WORD) -1)
			CParticle__DoSoundEffect(pThis, nSoundType, FALSE, &pThis->m_CI.vWallCollisionPos);
	}

	// ?
	if (pThis->m_CI.WallBehavior == INTERSECT_BEHAVIOR_STICK)
		CParticle__Delete(pThis);
}


void CParticle__WaterSurfaceCollision(CParticle *pThis)
{
	// declare variables
	int						nParticleType,
								nEventType,
								nSoundType;
	float						EventNumber;
	CROMParticleEffect	*pEffect;


	pEffect = pThis->m_pEffect;

	nParticleType = pEffect->m_pImpact->m_ImpactParticleType[PARTICLE_IMPACTS_WATERSURFACE];
	nEventType    = pEffect->m_pImpact->m_ImpactEventType   [PARTICLE_IMPACTS_WATERSURFACE];
	EventNumber   = pEffect->m_pImpact->m_ImpactEventNumber [PARTICLE_IMPACTS_WATERSURFACE];
	nSoundType    = pEffect->m_pImpact->m_ImpactSoundType   [PARTICLE_IMPACTS_WATERSURFACE];

	if (nParticleType != (WORD) -1)
		CParticle__SpawnWaterSurfaceCollision(pThis, nParticleType);

	if (nEventType != (WORD) -1)
		AI_Event_Dispatcher(&pThis->ah.ih, pThis->m_pSource, nEventType, AI_SPECIES_ALL, pThis->m_CI.vWaterCollisionPos, EventNumber);

	if (nSoundType != (WORD) -1)
		CParticle__DoSoundEffect(pThis, nSoundType, FALSE, &pThis->m_CI.vWaterCollisionPos);

	if (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_DIEONWATERSURFACE)
		CParticle__Delete(pThis);
}

// particle ground collision
//
void CParticle__GroundCollision(CParticle *pThis)
{
	// declare variables
	int						nGrd,
								nParticleType,
								nEventType,
								nSoundType;
	float						EventNumber;
	CROMParticleEffect	*pEffect;

	if (CGameRegion__IsCliff(pThis->ah.ih.m_pCurrentRegion))
		nGrd = CGameRegion__GetWallMaterial(pThis->ah.ih.m_pCurrentRegion);
	else
		nGrd = CGameRegion__GetGroundMaterial(pThis->ah.ih.m_pCurrentRegion);

	pEffect = pThis->m_pEffect;

	nParticleType = pEffect->m_pImpact->m_ImpactParticleType[nGrd];
	nEventType    = pEffect->m_pImpact->m_ImpactEventType   [nGrd];
	EventNumber   = pEffect->m_pImpact->m_ImpactEventNumber [nGrd];
	nSoundType    = pEffect->m_pImpact->m_ImpactSoundType   [nGrd];

	if (nParticleType != (WORD) -1)
		CParticle__SpawnGroundCollision(pThis, nParticleType);

	if (nEventType != (WORD) -1)
		AI_Event_Dispatcher(&pThis->ah.ih, pThis->m_pSource, nEventType, AI_SPECIES_ALL, pThis->m_CI.vGroundCollisionPos, EventNumber);

	if (nSoundType != (WORD) -1)
		CParticle__DoSoundEffect(pThis, nSoundType, FALSE, &pThis->m_CI.vGroundCollisionPos);

	// ?
	if (pThis->m_CI.GroundBehavior == INTERSECT_BEHAVIOR_STICK)
		CParticle__Delete(pThis);
}

// particle ground collision
//
void CParticle__CeilingCollision(CParticle *pThis)
{
	// declare variables
	int						nWall,
								nParticleType,
								nEventType,
								nSoundType;
	float						EventNumber;
	CROMParticleEffect	*pEffect;

	nWall		= CGameRegion__GetWallMaterial(pThis->ah.ih.m_pCurrentRegion);
	pEffect	= pThis->m_pEffect;

	nParticleType = pEffect->m_pImpact->m_ImpactParticleType[nWall];
	nEventType    = pEffect->m_pImpact->m_ImpactEventType   [nWall];
	EventNumber   = pEffect->m_pImpact->m_ImpactEventNumber [nWall];
	nSoundType    = pEffect->m_pImpact->m_ImpactSoundType   [nWall];

	if (nParticleType != (WORD) -1)
		CParticle__SpawnCeilingCollision(pThis, nParticleType);

	if (nEventType != (WORD) -1)
		AI_Event_Dispatcher(&pThis->ah.ih, pThis->m_pSource, nEventType, AI_SPECIES_ALL, pThis->m_CI.vGroundCollisionPos, EventNumber);

	if (nSoundType != (WORD) -1)
		CParticle__DoSoundEffect(pThis, nSoundType, FALSE, &pThis->m_CI.vGroundCollisionPos);

	// ?
	if (pThis->m_CI.GroundBehavior == INTERSECT_BEHAVIOR_STICK)
		CParticle__Delete(pThis);
}

// do end of life particle
//
void CParticle__EndLife(CParticle *pThis)
{
	// declare variables
	int						nParticleType,
								nEventType,
								nSoundType,
								nImpactType;
	float						EventNumber;
	CROMParticleEffect	*pEffect;

	pEffect = pThis->m_pEffect;

	// what is particle in ?
	if (CParticle__IsInWater(pThis))
		nImpactType = PARTICLE_IMPACTS_ENDLIFEWATER;
	else
		nImpactType = PARTICLE_IMPACTS_ENDLIFE;

	nParticleType = pEffect->m_pImpact->m_ImpactParticleType[nImpactType];
	nEventType    = pEffect->m_pImpact->m_ImpactEventType   [nImpactType];
	/* PORT: m_ImpactEventNumber is a FLOAT in the byte-parsed impacts cart buffer; a direct read
	 * emits vldr which FAULTS on ARM11 when the buffer/field is not 4-aligned. Read via integer ldr. */
	EventNumber   = turok_rd_f32(&pEffect->m_pImpact->m_ImpactEventNumber [nImpactType]);
	nSoundType    = pEffect->m_pImpact->m_ImpactSoundType   [nImpactType];

	if (nParticleType != (WORD) -1)
		CParticle__Spawn(pThis, nParticleType, TRUE);

	if (nEventType != (WORD) -1)
		AI_Event_Dispatcher(&pThis->ah.ih, pThis->m_pSource, nEventType, AI_SPECIES_ALL, pThis->ah.ih.m_vPos, EventNumber);

	if (nSoundType != (WORD) -1)
		CParticle__DoSoundEffect(pThis, nSoundType, FALSE, &pThis->ah.ih.m_vPos);
}


// do every frame particle
//
void CParticle__EveryFrame(CParticle *pThis)
{
	// declare variables
	int						nParticleType,
								nEventType,
								nSoundType,
								nImpactType;
	float						EventNumber;
	CROMParticleEffect	*pEffect;

	pEffect = pThis->m_pEffect;

	// what is particle in ?
	if (CParticle__IsInWater(pThis))
		nImpactType = PARTICLE_IMPACTS_EVERYFRAMEWATER;
	else
		nImpactType = PARTICLE_IMPACTS_EVERYFRAME;

	nParticleType = pEffect->m_pImpact->m_ImpactParticleType[nImpactType];
	nEventType    = pEffect->m_pImpact->m_ImpactEventType   [nImpactType];
	/* PORT: float field of the byte-parsed impacts cart buffer -> integer read (ARM11 vldr fault). */
	EventNumber   = turok_rd_f32(&pEffect->m_pImpact->m_ImpactEventNumber [nImpactType]);
	nSoundType    = pEffect->m_pImpact->m_ImpactSoundType   [nImpactType];

	if (nParticleType != (WORD) -1)
#ifdef PLATFORM_PORT
	{	// a shot's smoke belongs to it; what it leaves where it hits does not
		s_shotTrail = (pThis->m_dwFlags & PARTICLE_PLAYERSHOT) != 0;
		CParticle__Spawn(pThis, nParticleType, TRUE);
		s_shotTrail = FALSE;
	}
#else
		CParticle__Spawn(pThis, nParticleType, TRUE);
#endif

	if (nEventType != (WORD) -1)
		AI_Event_Dispatcher(&pThis->ah.ih, pThis->m_pSource, nEventType, AI_SPECIES_ALL, pThis->ah.ih.m_vPos, EventNumber);

	if (nSoundType != (WORD) -1)
		CParticle__DoSoundEffect(pThis, nSoundType, TRUE, &pThis->ah.ih.m_vPos);
}


// particle instance collision
//
void CParticle__InstanceCollision(CParticle *pThis)
{
	// declare variables
	int						nMaterial,
								nParticleType,
								nEventType,
								nSoundType;
	float						EventNumber;
	CROMParticleEffect	*pEffect;
	CInstanceHdr			*pIns;
	BOOL						Blood = TRUE;

	pIns = pThis->m_CI.pInstanceCollision;

	// get type of instance struck
	nMaterial = AI_GetMaterial(pIns);
	pEffect = pThis->m_pEffect;

	if (CParticle__IsInWater(pThis))
	{
		switch(nMaterial)
		{
			case REGMAT_FLESH:
			case REGMAT_ALIENFLESH:
				nMaterial=REGMAT_FLESHWATER;
				break;

			default:;
		}
	}

	nParticleType = pEffect->m_pImpact->m_ImpactParticleType[nMaterial];
	nEventType    = pEffect->m_pImpact->m_ImpactEventType   [nMaterial];
	/* PORT: float field of the byte-parsed impacts cart buffer -> integer read (ARM11 vldr fault). */
	EventNumber   = turok_rd_f32(&pEffect->m_pImpact->m_ImpactEventNumber [nMaterial]);
	nSoundType    = pEffect->m_pImpact->m_ImpactSoundType   [nMaterial];

	if (CInstanceHdr__IsDevice(pIns))
		CInstanceHdr__DeviceParticleCollision(pIns, pThis);

	// get pointer to instance we are hitting (must be animated instance)
	switch (pIns->m_Type)
	{
		case I_ANIMATED:
			// Execute special-case boss hit function?
			if ((((CGameObjectInstance *)pIns)->m_pBoss) &&
				(((CGameObjectInstance *)pIns)->m_pBoss->m_pHitByParticleFunction))
				((CGameObjectInstance *)pIns)->m_pBoss->m_pHitByParticleFunction(pIns,
				((CGameObjectInstance *)pIns)->m_pBoss, pThis) ;

			// if the player
			if (		((CGameObjectInstance *)pIns == CEngineApp__GetPlayer(GetApp()))
					&&	(nParticleType == PARTICLE_TYPE_BLOOD)
					&&	(!(CCamera__InCinemaMode(&GetApp()->m_Camera))) )
			{
				nParticleType = PARTICLE_TYPE_PLAYER_IMPACT_BLOOD;
			}

			// move impact position to that of the instance it hit ?
			if (pEffect->m_dwFlags & PARTICLE_BEHAVIOR_CENTERIMPACTONINSTANCE)
			{
				pThis->ah.ih.m_vPos = ((CGameObjectInstance *)pIns)->ah.ih.m_vPos;
				pThis->ah.ih.m_pCurrentRegion = ((CGameObjectInstance *)pIns)->ah.ih.m_pCurrentRegion;
			}

			// can this ai generate blood ?
			if (AI_GetEA((CGameObjectInstance *)pIns)->m_dwTypeFlags2 & AI_TYPE2_NOBLOOD)
				Blood = FALSE;

			if (AI_GetDyn((CGameObjectInstance *)pIns)->m_Invincible)
				Blood = FALSE;

			break;
	}

	if (nParticleType != (WORD) -1)
		CParticle__Spawn(pThis, nParticleType, Blood);

	if (nEventType != (WORD) -1)
	{
		//AI_Event_Dispatcher(IsSingleEvent(nEventType) ? pIns : &pThis->ah.ih, pThis->m_pSource,
		AI_Event_Dispatcher(IsSingleEvent(nEventType) ? pIns : &pThis->ah.ih, &pThis->ah.ih,
								  nEventType, AI_SPECIES_ALL, pThis->m_CI.vInstanceCollisionPos, EventNumber);
	}

	if (nSoundType != (WORD) -1)
		CParticle__DoSoundEffect(pThis, nSoundType, FALSE, &pThis->m_CI.vInstanceCollisionPos);

	// ?
	if ((pThis->m_CI.InstanceBehavior == INTERSECT_BEHAVIOR_STICK) || IsExplosionEvent(EventNumber))
		CParticle__Delete(pThis);
}


// DON'T DELETE THE PARTICLE IN THIS FUNCTION!
void CParticle__Done(CParticle *pThis)
{
	// generate end life particles
	CParticle__EndLife(pThis);
}

// is this particle in the water ?
BOOL CParticle__IsInWater(CParticle *pThis)
{
	CGameRegion				*pRegion;
	CROMRegionSet			*pRegionSet;


	pRegion = pThis->ah.ih.m_pCurrentRegion;
	if (!pRegion)
		return FALSE;

	if (!(pRegion->m_wFlags & REGFLAG_HASWATER))
		return FALSE;

	pRegionSet = CScene__GetRegionAttributes(&GetApp()->m_Scene, pRegion);
	if (!pRegionSet)
		return FALSE;

	// is this water region actually an anti grav area ?
	if (pRegionSet->m_dwFlags & REGFLAG_ANTIGRAV)
		return FALSE;

	// under water?
	return (pThis->ah.ih.m_vPos.y < pRegionSet->m_WaterElevation);
}

// is this particle in anti-grav ?
BOOL CParticle__IsInAntiGrav(CParticle *pThis)
{
	CGameRegion				*pRegion;
	CROMRegionSet			*pRegionSet;


	pRegion = pThis->ah.ih.m_pCurrentRegion;
	if (!pRegion)
		return FALSE;

	if (!(pRegion->m_wFlags & REGFLAG_HASWATER))
		return FALSE;

	pRegionSet = CScene__GetRegionAttributes(&GetApp()->m_Scene, pRegion);
	if (!pRegionSet)
		return FALSE;

	// is this water region actually an anti grav area ?
	if (!(pRegionSet->m_dwFlags & REGFLAG_ANTIGRAV))
		return FALSE;

	// in anti grav
	return (pThis->ah.ih.m_vPos.y <= pRegionSet->m_WaterElevation);
}

#define PARTICLE_RAISE	(SCALING_FACTOR/3)
void CParticle__CalculateOrientationMatrix(CParticle *pThis,
														 float *pDistanceFromPlayer /*=NULL*/,
														 BOOL *pIntersectWithGround  /*=NULL*/)
{
	CMtxF						mfRotate,
								mfTemp1,
								*pmfAlign;
	CVector3					vPos, vDelta;
	CGameObjectInstance	*pPlayer;
	float						scaler, ground;

	scaler = pThis->m_Size/2;
	vPos = pThis->ah.ih.m_vPos;

	if (		(SF2FLOAT(pThis->m_pEffect->m_RotationPivotX) == 0)
			&&	(SF2FLOAT(pThis->m_pEffect->m_RotationPivotY) == 0) )
	{
		CMtxF__RotateZ(mfRotate, pThis->m_Rotation) ;
	}
	else
	{
		CMtxF__RotateZ(mfRotate, pThis->m_Rotation) ;
		CMtxF__PreMultTranslate(mfRotate, -SF2FLOAT(pThis->m_pEffect->m_RotationPivotX), -SF2FLOAT(pThis->m_pEffect->m_RotationPivotY), 0);
	}

	pmfAlign = CParticle__GetAlignmentRotation(pThis);

	if (pIntersectWithGround)
		*pIntersectWithGround = FALSE;

	switch (pThis->m_Alignment)
	{
		case PARTICLE_UP:
			if (pThis->m_pEffect->m_WallBehavior != INTERSECT_BEHAVIOR_IGNORE)
				vPos.y = max(vPos.y, CGameRegion__GetGroundHeight(pThis->ah.ih.m_pCurrentRegion, vPos.x, vPos.z) + PARTICLE_RAISE);
			break;

		case PARTICLE_GROUND:
			if (pThis->m_pEffect->m_WallBehavior != INTERSECT_BEHAVIOR_IGNORE)
			{
				ground = CGameRegion__GetGroundHeight(pThis->ah.ih.m_pCurrentRegion, vPos.x, vPos.z);
				if (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_INTERSECTION)
				{
					if (vPos.y < (ground + 0.1f*SCALING_FACTOR))
					{
						vPos.y = ground;

						if (pIntersectWithGround)
							*pIntersectWithGround = TRUE;
					}
				}
				else
				{
					vPos.y = max(vPos.y, ground + PARTICLE_RAISE);
				}
			}
			break;

		case PARTICLE_CEILING:
			if (pThis->m_pEffect->m_WallBehavior != INTERSECT_BEHAVIOR_IGNORE)
				vPos.y = min(vPos.y, CGameRegion__GetCeilingHeight(pThis->ah.ih.m_pCurrentRegion, vPos.x, vPos.z) - PARTICLE_RAISE);
			break;

		case PARTICLE_SCREENY:
			if (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_ALIGNONBOTTOM)
				vPos.y += pThis->m_Size/2;
			break;

		case 0:
		case 1:
		case 2:
			break;

		case PARTICLE_SCREEN:
		case PARTICLE_NOEDGE:
		default:
			if (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_ALIGNONBOTTOM)
				vPos.y += pThis->m_Size/2;
			break;
	}

	CVector3__Clamp(&vPos, WORLD_LIMIT);

	CMtxF__PreMultScale(mfRotate, scaler, scaler, scaler);
	CMtxF__PostMult(mfTemp1, mfRotate, *pmfAlign);
	CMtxF__PostMultTranslate(mfTemp1, vPos.x, vPos.y, vPos.z);

	CMtxF__ToMtx(mfTemp1, CParticle__GetOrientationMatrix(pThis));

	if (pDistanceFromPlayer)
	{
		pPlayer = CEngineApp__GetPlayer(GetApp());
		if (pPlayer)
		{
			CVector3__Subtract(&vDelta, &vPos, &pPlayer->ah.ih.m_vPos);
			*pDistanceFromPlayer = CVector3__Magnitude(&vDelta);
		}
		else
		{
			*pDistanceFromPlayer = 0;
		}
	}
}

#ifdef PLATFORM_PORT
/* SIMGATE: a particle drawn with a random bitmap used to draw from the game RNG, so the logic's random
 * stream depended on which particles the view drew (and on render-only frames, on the fps). Use a
 * per-particle, per-frame hash instead: drawing no longer touches the game RNG, and each particle still
 * picks its own bitmap. */
static int CParticle__DrawRandom(CParticle *pThis, int range)
{
	DWORD	h;

	h = ((DWORD) pThis >> 4) ^ (frame_number * 2654435761u);
	h ^= h >> 15;
	h *= 2246822519u;
	h ^= h >> 13;
	return (int) (h % (DWORD) range);
}
#endif

void CParticle__Draw(CParticle *pThis, Gfx **ppDLP, CCartCache *pCache)
{
	CTextureInfo			textureInfo;
	BOOL						intersectWithGround;
	float						farClip, distance, advanceAmount;
	int						cFrame,
								alpha,
								multU, multV;

	BOOL	crossfade;
	float cAnimFrame,
			fraction;
	int	cUseFrame[2], nUseFrames, i;
	int	*pUseFrame ;
	BYTE	alphaValues[2];
	DWORD	dlistRemain;
#ifdef PLATFORM_PORT
	/* GBI-free S8: the quad is a constant 4-vertex fan (particle_vtxs) under a per-particle
	 * orientation matrix, so it rides the S2 marker protocol's DYNAMIC arm exactly like the sky
	 * fan does (see findings/dynamic-staged-draw-transport.md). Every particle is ONE staged draw
	 * replayed at its NOOP marker with the interpreter's live MP = the orientation matrix that the
	 * gSPMatrix below loads. */
	BOOL			particleNative;
	TGfxMaterial	pmat = { 0 };   /* every field semantic; tex1/padding start null, never stack residue */
	TGfxVtxDyn		pv[6];
	uint32_t		pidx;
#endif


	dlistRemain = GLIST_LEN - (((DWORD)*ppDLP) - ((DWORD)CEngineApp__GetFrameData(GetApp())->m_pDisplayList))/sizeof(Gfx);
	if (dlistRemain < DISPLAY_LIST_RESERVE_FRONTEND)
		return;

	if (pThis->m_cFrame < 0)
		return;

#ifdef PLATFORM_PORT
	if (s_partMemo.pCache == pCache && s_partMemo.rp == pThis->m_TextureLoader.m_rpTextureSet
		&& s_partMemo.size == pThis->m_TextureLoader.m_TextureSetSize)
	{
		pThis->m_TextureLoader.m_pceTextureSet = s_partMemo.pce;
		textureInfo = s_partMemo.info;
		CCacheEntry__ResetAge(s_partMemo.pce);      /* the request a hit performs would age the entry: keep that side effect */
		g_partMemoHits++;
	}
	else
	{
		s_partMemo.pCache = NULL;
		g_partMemoMisses++;
		if (!CTextureLoader__RequestTextureSet(&pThis->m_TextureLoader, pCache, "Particle Texture Set"))
			return;
		CTextureLoader__GetTextureInfo(&pThis->m_TextureLoader, &textureInfo);
		s_partMemo.pCache = pCache;
		s_partMemo.rp = pThis->m_TextureLoader.m_rpTextureSet;
		s_partMemo.size = pThis->m_TextureLoader.m_TextureSetSize;
		s_partMemo.pce = pThis->m_TextureLoader.m_pceTextureSet;
		s_partMemo.info = textureInfo;
	}
#else
	if (!CTextureLoader__RequestTextureSet(&pThis->m_TextureLoader, pCache, "Particle Texture Set"))
		return;

	CTextureLoader__GetTextureInfo(&pThis->m_TextureLoader, &textureInfo);
#endif

	if ((pThis->m_dwFlags & PARTICLE_HASHITGROUND) && (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_HOLDANIMONBOUNCE))
	{
		crossfade = FALSE;
		nUseFrames = 0;
		cUseFrame[0] = pThis->m_cAnimFrame;
	}
	else
	{

		cAnimFrame = pThis->m_cFramePos;
		cUseFrame[0] = (int) cAnimFrame;

#ifdef PLATFORM_PORT
		/* #28: crossfade eligibility compares the animation advance with the logic step. frame_increment is 0 on every
		 * render-only present, so `advance + 0.01 < 0` was FALSE there even for an effect that crossfaded on the adjacent
		 * tick: a slow crossfade effect flipped between two layers (tick) and one layer (render-only) every other present.
		 * The step used is the LAST TICK's (g_turok_anim_step, the same value the actor interpolation uses; stored before
		 * actor processing and non-zero from the first tick), so eligibility is a property of the effect, not of which
		 * present of the tick this is. The blend fraction itself still comes from m_cFramePos (unchanged). */
		{ extern float g_turok_anim_step;
		  float step = (frame_increment > 0.0f) ? frame_increment : g_turok_anim_step;
		  advanceAmount = step*pThis->m_FPS*(1.0f/FRAME_FPS)*particle_speed_scaler;
		  crossfade =		((pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_CROSSFADE) || CTurokMovement.SpiritualTime)
						&& ((advanceAmount + 0.01f) < step); }
#else
		advanceAmount = frame_increment*pThis->m_FPS*(1.0f/FRAME_FPS)*particle_speed_scaler;
		crossfade =		((pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_CROSSFADE) || CTurokMovement.SpiritualTime)
						&& ((advanceAmount + 0.01f) < frame_increment);
#endif
		if (crossfade)
		{
			nUseFrames = 2;
			cUseFrame[1] = cUseFrame[0] + 1;
			fraction = cAnimFrame - cUseFrame[0];
		}
		else
	 	{
			nUseFrames = 1;
		}
	}

	cFrame = (int) pThis->m_cFrame;

	for (i=0; i<nUseFrames; i++)
	{
		pUseFrame = &cUseFrame[i] ;

		switch (pThis->m_pEffect->m_Playback)
		{
			case PARTICLE_PLAYBACK_RUNONCE:
				if (*pUseFrame >= (textureInfo.m_nBitmaps - 1))
				{
					*pUseFrame = textureInfo.m_nBitmaps - 1;
					pThis->m_cFrame = cFrame = pThis->m_nFrames;
					crossfade = FALSE;
				}
				break;

			case PARTICLE_PLAYBACK_RUNANDHOLD:
				if (*pUseFrame >= textureInfo.m_nBitmaps)
				{
					*pUseFrame = textureInfo.m_nBitmaps - 1;
					crossfade = FALSE;
				}
				break;

			case PARTICLE_PLAYBACK_LOOP:
				*pUseFrame %= textureInfo.m_nBitmaps;
				break;

			case PARTICLE_PLAYBACK_PINGPONG:
				*pUseFrame %= max(1, (textureInfo.m_nBitmaps*2 - 2));
				if (*pUseFrame >= textureInfo.m_nBitmaps)
					*pUseFrame = (textureInfo.m_nBitmaps*2 - 2) - *pUseFrame;
				break;

			case PARTICLE_PLAYBACK_RANDOM:
#ifdef PLATFORM_PORT
				*pUseFrame = CParticle__DrawRandom(pThis, textureInfo.m_nBitmaps);
#else
				*pUseFrame = RANDOM(textureInfo.m_nBitmaps);
#endif
				crossfade = FALSE;
				break;

			case PARTICLE_PLAYBACK_RANDOMANDHOLD:
				if (pThis->m_nRandomFrame == -1)
#ifdef PLATFORM_PORT
					pThis->m_nRandomFrame = CParticle__DrawRandom(pThis, textureInfo.m_nBitmaps);
#else
					pThis->m_nRandomFrame = RANDOM(textureInfo.m_nBitmaps);
#endif
				*pUseFrame = pThis->m_nRandomFrame;
				crossfade = FALSE;
				break;

			default:
		}
	}
	pThis->m_cAnimFrame = cUseFrame[0];

	if (crossfade)
		if (cUseFrame[0] == cUseFrame[1])
			crossfade = FALSE;

	CParticle__CalculateOrientationMatrix(pThis, &distance, &intersectWithGround);

	multU = (1 << ( ((pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_MIRRORWIDTH)  ? 9 : 8) + textureInfo.m_pFormat->m_WidthShift) );
	multV = (1 << ( ((pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_MIRRORHEIGHT) ? 9 : 8) + textureInfo.m_pFormat->m_HeightShift) );

	CTextureLoader__LoadTexture(&pThis->m_TextureLoader, ppDLP,
										 cUseFrame[0], 0,
										 multU, multV,
										 G_TX_WRAP | G_TX_MIRROR, G_TX_WRAP | G_TX_MIRROR,
										 G_TX_NOLOD);

	if (GetApp()->m_dwCheatFlags & CHEATFLAG_QUACKMODE)
	{
		CGeometry__SetCombineMode(ppDLP, G_CC_ROB_QUACK_PRIM__G_CC_ROB_QUACK_PRIM);
	}
	else
	{
		switch (textureInfo.m_pFormat->m_Format)
		{
			case TEXTURE_FORMAT_CI4_IA:
				CGeometry__SetCombineMode(ppDLP, G_CC_ROB_PSEUDOCOLOR_PRIMALPHA__G_CC_ROB_PSEUDOCOLOR_PRIMALPHA);
				break;

			case TEXTURE_FORMAT_CI4_RGBA:
			case TEXTURE_FORMAT_CI8_RGBA:
				CGeometry__SetCombineMode(ppDLP, G_CC_ROB_DECALRGBA_PRIMALPHA__G_CC_ROB_DECALRGBA_PRIMALPHA);
				break;

			default:
				break;
		}
	}

 	if (intersectWithGround)
	{
		CGeometry__SetRenderMode(ppDLP, G_RM_ZB_XLU_DECAL__G_RM_ZB_XLU_DECAL2);

	}
	else if ((pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_INTERSECTION) && (pThis->m_pEffect->m_Alignment != PARTICLE_ALIGN_AUTO))
	{
		CGeometry__SetRenderMode(ppDLP, G_RM_ZB_XLU_DECAL__G_RM_ZB_XLU_DECAL2);
	}
	else
	{
		if (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_SPARKLE)
		{
			// cloud sparkle
			CGeometry__SetRenderMode(ppDLP, RM_ROB_ZB_PCL_SURF_BLEND1__RM_ROB_ZB_PCL_SURF_BLEND2);
		}
		else
		{
			if (pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_ZBUFFER)
			{

				if (GetApp()->m_dwCheatFlags & CHEATFLAG_PENANDINKMODE)
					CGeometry__SetRenderMode(ppDLP, G_RM_AA_ZB_TEX_EDGE__G_RM_AA_ZB_TEX_EDGE2);

				else
					CGeometry__SetRenderMode(ppDLP, G_RM_ZB_CLD_SURF__G_RM_ZB_CLD_SURF2);
			}
			else
			{

				if (GetApp()->m_dwCheatFlags & CHEATFLAG_PENANDINKMODE)
					CGeometry__SetRenderMode(ppDLP, G_RM_AA_TEX_EDGE__G_RM_AA_TEX_EDGE2);

				else
					CGeometry__SetRenderMode(ppDLP, G_RM_CLD_SURF__G_RM_CLD_SURF2);
			}
		}
	}

	// add distance to alpha value
	if ((pThis->m_pEffect->m_dwFlags & PARTICLE_BEHAVIOR_FADEOUT) && (pThis->m_nFrames > 0))
		alpha = (pThis->m_nFrames - cFrame)*255/pThis->m_nFrames;
	else
		alpha = 255;

	if (cFrame < pThis->m_pEffect->m_nFadeInDelay)
		alpha = (alpha*(cFrame + 1))/(pThis->m_pEffect->m_nFadeInDelay + 1);

	if (max(0, (pThis->m_nFrames - cFrame)) < pThis->m_pEffect->m_nFadeOutDelay)
		alpha = max(0, (alpha*(pThis->m_nFrames - cFrame)))/(pThis->m_pEffect->m_nFadeOutDelay + 1);

#ifdef PLATFORM_PORT
	/* The visibility fade ends at the far plane the player sees. Under the split policy (draw distance above 1x) that
	 * is the VISUAL far clip, which the projection and the fog follow; m_FarClip stays the gameplay clip, and fading
	 * against it gave every particle beyond it alpha 0, so torch flames popped in there, far in front of the fog.
	 * Otherwise the two are equal (CEngineApp__UpdateVisualFarClip). Alpha is drawing only. */
	farClip = GetApp()->m_VisualFarClip;
#else
	farClip = GetApp()->m_FarClip;
#endif

	switch (pThis->m_pEffect->m_Visibility)
	{
		case PARTICLE_VISIBLE_ALWAYS:
			alpha = alpha*min(1, (farClip - distance)*10/farClip);
			break;

		case PARTICLE_VISIBLE_CLOSE:
			alpha = alpha*min(1, (farClip - distance)*5/farClip);
			break;

		case PARTICLE_VISIBLE_FAR:
			alpha = alpha*(farClip/2 - fabs(farClip/2 - distance))/(farClip/2);
			break;
	}

	if (textureInfo.m_pFormat->m_Format == TEXTURE_FORMAT_CI4_IA)
	{
	}

	if (crossfade)
	{

		alphaValues[0] = max(0, min(255, alpha*(1-fraction)));
		alphaValues[1] = max(0, min(255, alpha*fraction));
	}
	else
	{
		alphaValues[0] = max(0, min(255, alpha));
		nUseFrames = 1;
	}

  	/* ★ NOT gated by TUROK_GBI_DL (P5): this is the MVP AUTHORITY for the native draw as well as
	 * the GBI quad. The S2 marker replays with the interpreter's LIVE MP (gfx_pc.cpp G_NOOP
	 * handler), which this LOAD writes, so deleting it would leave every particle at the previous
	 * object's matrix on both arms. The vertex/colour/tile emits around it are the GBI-only half. */
  	TUROK_MATRIX(ppDLP, &CParticle__GetOrientationMatrix(pThis), G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH);

#ifdef PLATFORM_PORT
	{
		/* A native draw must never be staged WITHOUT its texture: TGFX_NULL makes the shader
		 * sample t0 = (1,1,1,1) and a PRIMALPHA combiner collapses to a flat PRIM quad. If the
		 * handle is absent the GBI quad below keeps the particle correct (same rule as S6 sky). */
		extern TGfxTex g_turok_native_tex;
		particleNative = (g_turok_native_tex != TGFX_NULL) ? TRUE : FALSE;
	}
#endif


	for (i=0; i<nUseFrames; i++)
	{
		if (i)
		{
			CTextureLoader__LoadTexture(&pThis->m_TextureLoader, ppDLP,
												 cUseFrame[i], 0,
												 multU, multV,
												 G_TX_WRAP | G_TX_MIRROR, G_TX_WRAP | G_TX_MIRROR,
												 G_TX_NOLOD);

			if (intersectWithGround)
			{
			}
#ifdef PLATFORM_PORT
			{
				/* #28: particleNative was decided from the FIRST bitmap's handle before this loop. A second layer's
				 * load that did not publish a handle would otherwise be staged with the PREVIOUS layer's texture
				 * (pmat.tex = g_turok_native_tex below) instead of falling back to the GBI quad like the first
				 * layer's rule requires. Re-decide per layer, after its own load. */
				extern TGfxTex g_turok_native_tex;
				particleNative = (g_turok_native_tex != TGFX_NULL) ? TRUE : FALSE;
			}
#endif
		}


#ifdef PLATFORM_PORT
		pidx = 0;
		if (particleNative)
		{
			/* The quad: gSP2Triangles(0,1,2,  2,3,0) — 6 verts so the winding and the
			 * triangulation match the GBI emit exactly (a 4-vertex strip would flip the
			 * second triangle's winding). */
			static const int triOrder[6] = { 0, 1, 2, 2, 3, 0 };
			int k;
			extern TGfxTex g_turok_native_tex;
			float texW = (float) (1 << textureInfo.m_pFormat->m_WidthShift);
			float texH = (float) (1 << textureInfo.m_pFormat->m_HeightShift);

			for (k = 0; k < 6; k++)
			{
				Vtx			*vsrc = &particle_vtxs[triOrder[k]];
				TGfxVtxDyn	*pd = &pv[k];

				pd->x = (float) vsrc->v.ob[0];
				pd->y = (float) vsrc->v.ob[1];
				pd->z = (float) vsrc->v.ob[2];
				/* raw 10.5 texcoord; tex_scale carries the RSP multiplier (multU/multV) */
				pd->u = (float) vsrc->v.tc[0];
				pd->v = (float) vsrc->v.tc[1];
				pd->rgba[0] = pd->rgba[1] = pd->rgba[2] = pd->rgba[3] = 255;
			}

			pmat.key.combine = (uint16_t) current_combine_mode;
			pmat.key.render  = (uint16_t) current_render_mode;
			/* CParticleSystem__Draw clears LIGHTING|CULL_BACK|TEXTURE_GEN; the texture is bound
			 * with G_TX_WRAP|G_TX_MIRROR on both axes (multU/multV already fold the mirror). */
			pmat.key.flags   = TGFX_MF_MIRROR_S | TGFX_MF_MIRROR_T;
			if (g_cfg_fx_heat && pThis->m_pEffect)	/* graphics effects: a heat-source particle (turok_fx.h seam 6) */
				pmat.key.flags |= turok_fx_heat_particle((uint32_t) pThis->m_pEffect->m_dwFlags, (int) pThis->m_pEffect->m_nTextureSet,
														 (int) pThis->ah.ih.m_nObjType, &pThis->ah.m_vVelocity.x);
			if (g_cfg_fx_glow && pThis->m_pEffect)	/* graphics effects: blood never glows, known emitters always do (turok_fx.h seam 3) */
				pmat.key.flags |= turok_fx_glow_particle((uint32_t) pThis->m_pEffect->m_dwFlags, (int) pThis->m_pEffect->m_nTextureSet, (int) pThis->ah.ih.m_nObjType);
			if (pThis->m_dwFlags & PARTICLE_PLAYERSHOT)
				pmat.key.flags |= TGFX_MF_SHOT;
			pmat.tex         = g_turok_native_tex;
			pmat.prim[0] = pThis->m_WhiteColor[0];
			pmat.prim[1] = pThis->m_WhiteColor[1];
			pmat.prim[2] = pThis->m_WhiteColor[2];
			pmat.prim[3] = (BYTE) ((alphaValues[i]*pThis->m_AlphaScaler) >> 8);
			if (textureInfo.m_pFormat->m_Format == TEXTURE_FORMAT_CI4_IA)
			{
				pmat.env[0] = pThis->m_BlackColor[0];
				pmat.env[1] = pThis->m_BlackColor[1];
				pmat.env[2] = pThis->m_BlackColor[2];
			}
			else
			{
				pmat.env[0] = pmat.env[1] = pmat.env[2] = 255;
			}
			pmat.env[3]      = 255;
			pmat.prim_lod    = (BYTE) textureInfo.m_pFormat->m_Effect;
			pmat.tex_scale_s = ((float) multU / 65536.0f) / 32.0f / texW;
			pmat.tex_scale_t = ((float) multV / 65536.0f) / 32.0f / texH;
			pmat.tex_q_s     = (float) multU / 65536.0f;
			pmat.tex_q_t     = (float) multV / 65536.0f;

			/* T4: the billboard owns its draw state. The state that reaches this stage is the
			 * prologue in CParticleSystem__Draw (particle.c:1966: the geometry clear; its
			 * cycle-type walk feed was removed in T6 — the REFERENCE op there was G_CYC_1CYCLE,
			 * which cy2 below encodes) plus this particle's own CGeometry__SetRenderMode decision
			 * above; nothing between them feeds render/geometry state (CTextureLoader__LoadTexture
			 * feeds none), so each field is derived from those ops. */
			{
				TGfxDrawState	ds = *tgfx_drawstate_get_frame();

				/* fog rgb + fmul/foff, aspect (ao/asc/arat/afb) and dsp: frame-owned — tengine's
				 * fog block (tengine.c:1521-1527) and its two G_ZS_PRIM feeds are the only
				 * writers of those on the walk side and every one has a frame mirror. */
				/* df/du/dc/zm: INHERITED, decoded from the funnel mirror. The decision above
				 * routes through CGeometry__SetRenderMode (particle.c:2787-2835), which
				 * TRANSLATES the requested pair before emitting, so the request word is not the
				 * walk word; the mirror holds the exact resolved word of the last emit, which is
				 * still this particle's. */
				tgfx_drawstate_apply_rendermode(&ds, tgfx_drawstate_last_rendermode());
				/* gf: INHERITED on purpose — the prologue's geometry clear drops only
				 * LIGHTING|CULL_BACK|TEXTURE_GEN and deliberately leaves G_FOG as the reference
				 * inherited (particle.c:1961-1967), so the funnel mirror IS this site's answer. */
				ds.gf = tgfx_drawstate_last_geomfog();
				/* cy2: the prologue feeds G_CYC_1CYCLE (particle.c:1966) → 1-cycle, cy2 = 0. The
				 * frame base cannot supply it: tengine leaves it at 2CYCLE
				 * (tengine.c:1081/1151), and the sky's own 1CYCLE feed is unmirrored. */
				ds.cy2 = 0;
				/* dt: the walk's depth-test expression at this site's own cycle —
				 * (zbuf || zs_prim) && cycle∈{0,1}; the trailing && 1 IS that cycle guard, true
				 * because the prologue feeds 1CYCLE. G_ZBUFFER is INHERITED (the prologue's
				 * clear does not touch it) so it comes from the geometry funnel mirror; dsp is
				 * the frame mirror's. */
				ds.dt = ((tgfx_drawstate_last_zbuf() || ds.dsp) && 1) ? 1 : 0;

				pidx = tgfx_native_stage_dyn_state(pv, 6, &pmat, TGFX_PRIM_TRIS, &ds);
			}
		}
		if (pidx != 0)
		{
		}
		else
#endif
		{
		}
	}

	// add swoosh edge if a swoosh is active
	if (pThis->m_ActiveSwooshes)
		CFxSystem__CheckForAddingParticleSwooshEdge(&GetApp()->m_FxSystem, pThis, &CParticle__GetOrientationMatrix(pThis)) ;

}


