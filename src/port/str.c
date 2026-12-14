/* str.c - string helpers that are missing or unreliable on some targets. */
#include <string.h>
#include <ctype.h>
#include "port/ed_port.h"

char *ed_strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = (char *)ed_malloc(n);

    memcpy(d, s, n);
    return d;
}

int ed_strcasecmp(const char *a, const char *b)
{
    int ca, cb;

    for (;;) {
        ca = tolower((unsigned char)*a);
        cb = tolower((unsigned char)*b);
        if (ca != cb || ca == '\0')
            return ca - cb;
        a++;
        b++;
    }
}

/* Copy with truncation; always NUL-terminates when size > 0.
   Returns strlen(src), so truncation is (result >= size). */
size_t ed_strlcpy(char *dst, const char *src, size_t size)
{
    size_t n = strlen(src);

    if (size > 0) {
        size_t c = n < size - 1 ? n : size - 1;
        memcpy(dst, src, c);
        dst[c] = '\0';
    }
    return n;
}
