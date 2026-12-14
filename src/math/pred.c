/*
 * pred.c - exact orientation predicates (ARCHITECTURE 4.4).
 *
 * A floating-point filter answers almost every call.  Only when the
 * result is inside its rounding-error bound does the exact path run:
 * expansion arithmetic as in J. R. Shewchuk, "Adaptive Precision
 * Floating-Point Arithmetic and Fast Robust Geometric Predicates"
 * (1997).  This is a compact rewrite of his exact algorithms, not his
 * file: growing expansions one term at a time is O(n^2) but simple, and
 * the exact path is rare.
 *
 * Exactness needs every operation rounded to IEEE double: no x87 extended
 * precision and no fused multiply-add.  The volatile stores make each
 * product and sum a rounded double whatever the compiler's contraction
 * default.  (Port wave: on MIPS IV build with -mno-fused-madd.)
 */
#include <math.h>
#include "math/pred.h"

#define EPS      1.1102230246251565e-16     /* 2^-53 */
#define SPLITTER 134217729.0                /* 2^27 + 1 */
#define ERR2     ((3.0 + 16.0 * EPS) * EPS)
#define ERR3     ((7.0 + 56.0 * EPS) * EPS)
#define EMAX     200                        /* longest expansion used */

/* x + y == a + b exactly, x = fl(a + b) */
static void two_sum(double a, double b, double *x, double *y)
{
    volatile double s, bv, av;
    double br, ar;

    s = a + b;
    bv = s - a;
    av = s - bv;
    br = b - bv;
    ar = a - av;
    *x = s;
    *y = ar + br;
}

/* hi + lo == a, each with at most 26 significant bits */
static void split(double a, double *hi, double *lo)
{
    volatile double c, big;

    c = SPLITTER * a;
    big = c - a;
    *hi = c - big;
    *lo = a - *hi;
}

/* x + y == a * b exactly, x = fl(a * b) */
static void two_prod(double a, double b, double *x, double *y)
{
    volatile double p, t, e;
    double ahi, alo, bhi, blo;

    p = a * b;
    split(a, &ahi, &alo);
    split(b, &bhi, &blo);
    t = ahi * bhi;
    e = p - t;
    t = alo * bhi;
    e = e - t;
    t = ahi * blo;
    e = e - t;
    t = alo * blo;
    *x = p;
    *y = t - e;
}

/* h = e + b.  e is nonoverlapping with increasing magnitude, and so is
   h; zero terms are dropped.  h may be e: term k is written only after
   term i >= k was read.  h needs room for elen + 1 terms. */
static int grow(int elen, const double *e, double b, double *h)
{
    double q = b, qn, hh;
    int i, k = 0;

    for (i = 0; i < elen; i++) {
        two_sum(q, e[i], &qn, &hh);
        q = qn;
        if (hh != 0.0)
            h[k++] = hh;
    }
    if (q != 0.0 || k == 0)
        h[k++] = q;
    return k;
}

/* h += sign * a * b */
static int acc(int hlen, double *h, double a, double b, int sign)
{
    double x, y;

    two_prod(a, b, &x, &y);
    if (sign < 0) {
        x = -x;
        y = -y;
    }
    hlen = grow(hlen, h, y, h);
    return grow(hlen, h, x, h);
}

/* h = e * b (h must not be e); room for 2 * elen terms */
static int scale(int elen, const double *e, double b, double *h)
{
    double q, sum, hh, p1, p0;
    volatile double t;
    int i, k = 0;

    two_prod(e[0], b, &q, &hh);
    if (hh != 0.0)
        h[k++] = hh;
    for (i = 1; i < elen; i++) {
        two_prod(e[i], b, &p1, &p0);
        two_sum(q, p0, &sum, &hh);
        if (hh != 0.0)
            h[k++] = hh;
        /* fast two-sum: |p1| >= |sum| (Shewchuk, theorem 19) */
        t = p1 + sum;
        hh = sum - (t - p1);
        q = t;
        if (hh != 0.0)
            h[k++] = hh;
    }
    if (q != 0.0 || k == 0)
        h[k++] = q;
    return k;
}

/* The exact value's sign is the sign of the largest term, which is
   last; a zero expansion is the single term 0. */
static double exact2(const double *a, const double *b, const double *c)
{
    double h[16];
    int n = 0;

    h[0] = 0.0;
    n = acc(n, h, a[0], b[1], 1);
    n = acc(n, h, a[0], c[1], -1);
    n = acc(n, h, b[0], c[1], 1);
    n = acc(n, h, b[0], a[1], -1);
    n = acc(n, h, c[0], a[1], 1);
    n = acc(n, h, c[0], b[1], -1);
    return h[n - 1];
}

double ed_orient2d(const double *a, const double *b, const double *c)
{
    double l = (a[0] - c[0]) * (b[1] - c[1]);
    double r = (a[1] - c[1]) * (b[0] - c[0]);
    double det = l - r, sum;

    if (l > 0.0) {
        if (r <= 0.0)
            return det;
        sum = l + r;
    } else if (l < 0.0) {
        if (r >= 0.0)
            return det;
        sum = -l - r;
    } else {
        return det;
    }
    if (det >= ERR2 * sum || -det >= ERR2 * sum)
        return det;
    return exact2(a, b, c);
}

/* p and q are 3D points; adds sign * (p.x q.y - q.x p.y) to h */
static int mn2(int n, double *h, const double *p, const double *q,
                 int sign)
{
    n = acc(n, h, p[0], q[1], sign);
    return acc(n, h, q[0], p[1], -sign);
}

/* det of the 4x4 matrix with rows (p, 1), expanded along z:
   az*bcd - bz*acd + cz*abd - dz*abc, where xyz is the 3x3 minor of
   rows x, y, z in columns (x, y, 1). */
static double exact3(const double *a, const double *b, const double *c,
                     const double *d)
{
    const double *row[4];
    double m[16], t[40], tot[EMAX];
    int k, n, tn, totn = 0, i;
    /* the three rows of each minor, and its sign in the expansion */
    static const int idx[4][3] = {
        { 1, 2, 3 }, { 0, 2, 3 }, { 0, 1, 3 }, { 0, 1, 2 }
    };

    m[0] = tot[0] = 0.0;
    row[0] = a;
    row[1] = b;
    row[2] = c;
    row[3] = d;
    for (k = 0; k < 4; k++) {
        const double *p = row[idx[k][0]], *q = row[idx[k][1]];
        const double *r = row[idx[k][2]];

        /* pqr = m_pq + m_qr + m_rp */
        n = 0;
        n = mn2(n, m, p, q, 1);
        n = mn2(n, m, q, r, 1);
        n = mn2(n, m, r, p, 1);
        tn = scale(n, m, (k & 1) ? -row[k][2] : row[k][2], t);
        for (i = 0; i < tn; i++)
            totn = grow(totn, tot, t[i], tot);
    }
    return tot[totn - 1];
}

double ed_orient3d(const double *a, const double *b, const double *c,
                   const double *d)
{
    double adx = a[0] - d[0], bdx = b[0] - d[0], cdx = c[0] - d[0];
    double ady = a[1] - d[1], bdy = b[1] - d[1], cdy = c[1] - d[1];
    double adz = a[2] - d[2], bdz = b[2] - d[2], cdz = c[2] - d[2];
    double bc = bdx * cdy, cb = cdx * bdy;
    double ca = cdx * ady, ac = adx * cdy;
    double ab = adx * bdy, ba = bdx * ady;
    double det, perm;

    det = adz * (bc - cb) + bdz * (ca - ac) + cdz * (ab - ba);
    perm = (fabs(bc) + fabs(cb)) * fabs(adz) +
           (fabs(ca) + fabs(ac)) * fabs(bdz) +
           (fabs(ab) + fabs(ba)) * fabs(cdz);
    if (det > ERR3 * perm || -det > ERR3 * perm)
        return det;
    return exact3(a, b, c, d);
}
