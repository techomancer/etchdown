/* printer.c - printer profiles (see printer.h). */
#include <stdio.h>
#include <string.h>
#include "port/ed_port.h"
#include "doc/printer.h"

#define MAXMM 10000.0

/* s[0..n) without the spaces at both ends, into d */
static void trim(char *d, size_t dsz, const char *s, size_t n)
{
    while (n > 0 && (*s == ' ' || *s == '\t' || *s == '\n')) {
        s++;
        n--;
    }
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' ||
                     s[n - 1] == '\n'))
        n--;
    if (n >= dsz)
        n = dsz - 1;
    memcpy(d, s, n);
    d[n] = '\0';
}

static int one(const char *s, size_t n, ed_printer *p)
{
    char buf[200], *colon, tail;
    double x, y, z;

    trim(buf, sizeof buf, s, n);
    colon = strrchr(buf, ':');
    if (colon == NULL)
        return 0;
    *colon = '\0';
    trim(p->name, sizeof p->name, buf, strlen(buf));
    if (p->name[0] == '\0' ||
        sscanf(colon + 1, " %lf x %lf x %lf %c", &x, &y, &z, &tail) != 3 ||
        !(x > 0.0 && y > 0.0 && z > 0.0 && x <= MAXMM && y <= MAXMM &&
          z <= MAXMM))
        return 0;
    p->bed = ed_v3_make(x, y, z);
    return 1;
}

int ed_pr_parse(const char *list, ed_printer *out, int max, int *bad)
{
    const char *s = list, *e;
    int n = 0, nb = 0;
    size_t len;

    if (list == NULL)
        s = "";
    while (*s != '\0') {
        e = strchr(s, ';');
        len = e != NULL ? (size_t)(e - s) : strlen(s);
        if (strspn(s, " \t\n") < len) {
            if (n < max && one(s, len, &out[n]))
                n++;
            else
                nb++;
        }
        s += len;
        if (*s == ';')
            s++;
    }
    if (bad != NULL)
        *bad = nb;
    return n;
}

int ed_pr_find(const ed_printer *p, int n, const char *name, ed_v3 bed)
{
    int i;

    for (i = 0; i < n; i++)
        if (strcmp(p[i].name, name) == 0 && p[i].bed.x == bed.x &&
            p[i].bed.y == bed.y && p[i].bed.z == bed.z)
            return i;
    return -1;
}
