// dlists.c

#include "cppu64.h"
#include "tengine.h"
#include "dlists.h"

// the light of the actors; scene.c gives it the colours and direction of the level
Lights1 thelight = gdSPDefLights1(0x38,0x38,0x38,	// Ambient
				  							 0xff, 0xff, 0xff, 	// Color
				  							 -42, 30, -36);   	// Normal
