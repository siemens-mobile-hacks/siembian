/* Prefix header for the 2010 Symbian host tools built with a modern host g++. */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <ctime>

/* boost 1.39 (imglib/boostlibrary) declares its own TIME_UTC, which C11 <time.h> made a macro. */
#undef TIME_UTC

#include <gcc_mingw_3_4_2.h>

/* The global operators new and delete come from libstdc++ (e32cmn.h guards). */
#define __OPERATOR_NEW_DECLARED__
#define __PLACEMENT_NEW_INLINE
#define __PLACEMENT_VEC_NEW_INLINE
#undef __NO_THROW
#define __NO_THROW throw()
