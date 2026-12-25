/*
HOST_GL_CLOCK_ONN_GOOGLETV.C

OpenCE Onn GoogleTV: the monotonic clock in nanoseconds, for the guest's
debug.gl_profile (guest/runtime/guest_gl_profile.c).
*/

#include "host.h"

#include <time.h>

long long host_gl_clock(void)
{
	struct timespec now;

	clock_gettime(CLOCK_MONOTONIC, &now);
	return (long long)now.tv_sec * 1000000000LL + now.tv_nsec;
}
