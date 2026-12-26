// menu.c: what the options screen and its menus share (menu.h).

#include "cppu64.h"
#include "tengine.h"
#include "menu.h"

static int	s_StepLatch = 0;	// LEFT/RIGHT step latch: one step per press. FILE-SCOPE on purpose —
									// NOT a COptions field (growing CEngineApp = stale-build layout corruption).
/* LEFT/RIGHT as one step per press: -1, 0 or +1 (delta = options_delta; it has to re-center before the next step). */
int options_step(float delta)
{
	int step = (delta > 0.5f) ? 1 : (delta < -0.5f) ? -1 : 0 ;
	if (step && s_StepLatch)
		return 0 ;
	s_StepLatch = (step != 0) ;
	return step ;
}

// LEFT/RIGHT on the selected row: the stick (scaled) and the map buttons
float options_delta(void)
{
	float delta = (CTControl__IsAnalogRight(pCTControl) - CTControl__IsAnalogLeft(pCTControl)) /4 ;
	delta -= CTControl__IsMapRight(pCTControl) ;
	delta += CTControl__IsMapLeft(pCTControl) ;
	return delta ;
}
