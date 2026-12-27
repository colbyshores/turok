/* cppu64.h */


#ifdef _LANGUAGE_CPP

#define _LANGUAGE_C
#undef _LANGUAGE_CPP

extern "C"
{
#include <ultra64.h>
}


#else

#include <ultra64.h>

#endif
