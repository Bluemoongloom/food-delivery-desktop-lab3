#ifndef FUZZ_LOCALTIME_SHIM_H
#define FUZZ_LOCALTIME_SHIM_H

#include <time.h>

#ifndef _WIN32
static int localtime_s(struct tm *local, const time_t *value)
{
    return localtime_r(value, local) == NULL ? -1 : 0;
}
#endif

#endif
