/* time.c - wall-clock timing.  gettimeofday() exists on every target. */
#include <sys/types.h>
#include <sys/time.h>
#include "port/ed_port.h"

#ifdef ED_NEED_DECLS
/* the system headers do not declare it (AIX 3.2: config/aix3.mk) */
extern int gettimeofday(struct timeval *tv, void *tz);
#endif

double ed_time_ms(void)
{
    struct timeval tv;

    gettimeofday(&tv, NULL);
    return (double)tv.tv_sec * 1000.0 + (double)tv.tv_usec / 1000.0;
}
