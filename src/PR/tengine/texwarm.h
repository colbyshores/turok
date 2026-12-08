// texwarm.h — roadmap M2b level-used texture warm (texwarm.c). Port-only.
#ifndef _INC_TEXWARM
#define _INC_TEXWARM

#ifdef PLATFORM_PORT
struct CScene_t;
void	TexWarm_Step(struct CScene_t *pThis);	/* one time-boxed step per drawn frame (texwarm 1) */
void	TexWarm_LevelReset(void);				/* level change / scene destruct: free + restart */
#endif

#endif // _INC_TEXWARM
