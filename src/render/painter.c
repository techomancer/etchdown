/*
 * painter.c - see painter.h.
 *
 * Face A can hide face B only if some of A is on the eye's side of B's
 * plane and some of B beyond A's plane.  Which side of each plane a face
 * lies on does not change while the view moves, so it is worked out once
 * per pair (side()).  Pairs whose boxes on the screen overlap and where
 * one can hide the other give "B before A"; a topological sort gives the
 * order.  Where each could hide the other, the part of the screen that
 * both cover tells (over()).
 *
 * Faces that stick through each other have no order (a chimney in a
 * roof, two groups), nor have those that hide each other in a circle:
 * there the one whose middle is nearer comes later, and a part of the
 * picture is wrong.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#include "render/painter.h"
#include "render/glview.h"

#define PLANE_TOL 1e-3          /* mm: this near a plane is on it */
#define NEAR_TOL  1e-6          /* ... relative, for depths */
#define BORDER    1.05          /* pixels: a line this near to an edge may
                                   be on its pixels (both are rounded) */
#define MAXT      64            /* crossings of a line with a face */
#define MAXH      64            /* hidden pieces of a line */

/* side(): where a face's corners lie, from another's plane */
enum { S_FRONT = 1, S_BEHIND = 2, S_KNOWN = 4 };

struct ed_painter {
    ed_camera     cam;
    ed_pface     *d;            /* the faces to paint */
    int           nd, capd;
    int          *ord;          /* their order */
    int          *byx;          /* ... from left to right */
    int          *pos;          /* per polygon its place in it, or -1 */
    int          *in;           /* ... how many must come before */
    int          *aft;          /* ... the first of those after it */
    int          *to, *nxt;     /* ... the lists */
    int           nto, capto;
    double       *q;            /* points on the screen */
    int           nq, capq;
    int          *len, *at;     /* loops: how many points, the first */
    int           nlen, caplen;
    double       *v;            /* per vertex: view x y z, screen x y */
    char         *ok;           /* ... 1: not to be clipped */
    int           capv;
    double       *cl[2];        /* clipping: 3 numbers a point */
    int           capcl;
    const ed_pbatch *pb;
    int          *pk, *po;      /* per polygon: first loop, first index */
    int           cappk;
    unsigned char *rel;         /* S_* of face i from face j's plane */
    int           nrel, caprel;
    unsigned long relkey;
    int          *ehead, *enext;        /* edges by place */
    int           capeh, capen;
};

ed_painter *ed_pt_create(void)
{
    return (ed_painter *)ed_calloc(1, sizeof(ed_painter));
}

void ed_pt_free(ed_painter *p)
{
    if (p == NULL)
        return;
    ed_free(p->d);
    ed_free(p->ord);
    ed_free(p->byx);
    ed_free(p->pos);
    ed_free(p->in);
    ed_free(p->aft);
    ed_free(p->to);
    ed_free(p->nxt);
    ed_free(p->q);
    ed_free(p->len);
    ed_free(p->at);
    ed_free(p->v);
    ed_free(p->ok);
    ed_free(p->cl[0]);
    ed_free(p->cl[1]);
    ed_free(p->pk);
    ed_free(p->po);
    ed_free(p->rel);
    ed_free(p->ehead);
    ed_free(p->enext);
    ed_free(p);
}

static int *igrow(int *a, int n)
{
    return (int *)ed_realloc(a, (size_t)n * sizeof(int));
}

/* ---- the faces on the screen ----------------------------------------- */

static void project(const ed_camera *c, const double *v, double *s)
{
    double k = c->ortho ? c->scale : c->focal / v[2];

    s[0] = c->w * 0.5 + k * v[0];
    s[1] = c->h * 0.5 - k * v[1];
}

static void vertices(ed_painter *p, const ed_v3 *pv, int nv)
{
    const ed_camera *c = &p->cam;
    double *v, xm = c->w + ED_PT_FAR, ym = c->h + ED_PT_FAR;
    int i;

    if (nv > p->capv) {
        p->capv = nv + nv / 2 + 64;
        ed_free(p->v);
        ed_free(p->ok);
        p->v = (double *)ed_malloc((size_t)p->capv * 5 * sizeof(double));
        p->ok = (char *)ed_malloc((size_t)p->capv);
    }
    for (i = 0, v = p->v; i < nv; i++, v += 5) {
        ed_cam_to_view(c, pv[i], v);
        p->ok[i] = 0;
        if (!c->ortho && v[2] < c->near_d)
            continue;
        project(c, v, v + 3);
        p->ok[i] = v[3] > -ED_PT_FAR && v[3] < xm && v[4] > -ED_PT_FAR &&
                   v[4] < ym;
    }
}

/* Sutherland-Hodgman, "side * coordinate k >= lim": the new count */
static int clip(const double *in, int n, double *out, int k, double side,
                double lim)
{
    const double *a, *b;
    double da, db, t;
    int i, j, m = 0;

    for (i = 0; i < n; i++) {
        a = in + 3 * i;
        b = in + 3 * ((i + 1) % n);
        da = side * a[k] - lim;
        db = side * b[k] - lim;
        if (da >= 0.0) {
            for (j = 0; j < 3; j++)
                out[3 * m + j] = a[j];
            m++;
        }
        if ((da >= 0.0) != (db >= 0.0)) {
            t = da / (da - db);
            for (j = 0; j < 3; j++)
                out[3 * m + j] = a[j] + t * (b[j] - a[j]);
            m++;
        }
    }
    return m;
}

/* A loop that leaves the view far behind or goes behind the eye: cut,
   into cl[0] as x y and a number not used.  Each cut adds at most one
   point per point. */
static int cut_loop(ed_painter *p, const ed_v3 *pv, const int *idx, int n)
{
    const ed_camera *c = &p->cam;
    double *a, *b;
    int i, m = n, need = 40 * n + 64;

    if (need > p->capcl) {
        p->capcl = need;
        ed_free(p->cl[0]);
        ed_free(p->cl[1]);
        p->cl[0] = (double *)ed_malloc((size_t)need * 3 * sizeof(double));
        p->cl[1] = (double *)ed_malloc((size_t)need * 3 * sizeof(double));
    }
    a = p->cl[0];
    b = p->cl[1];
    for (i = 0; i < n; i++)
        ed_cam_to_view(c, pv[idx[i]], b + 3 * i);
    if (c->ortho)
        memcpy(a, b, (size_t)n * 3 * sizeof(double));
    else
        m = clip(b, n, a, 2, 1.0, c->near_d);
    for (i = 0; i < m; i++)
        project(c, a + 3 * i, a + 3 * i);
    m = clip(a, m, b, 0, 1.0, -ED_PT_FAR);
    m = clip(b, m, a, 0, -1.0, -(c->w + ED_PT_FAR));
    m = clip(a, m, b, 1, 1.0, -ED_PT_FAR);
    return clip(b, m, a, 1, -1.0, -(c->h + ED_PT_FAR));
}

/* Append a loop's points.  v: idx are the vertices() ones. */
static void add_loop(ed_painter *p, ed_pface *d, const ed_v3 *pv,
                     const int *idx, int n, int v)
{
    const double *s;
    double x, y, *q;
    int i, m = n;

    for (i = 0; v && i < n; i++)
        v = p->ok[idx[i]];
    if (!v)
        m = cut_loop(p, pv, idx, n);
    if (m < 3)
        m = 0;
    if (p->nlen >= p->caplen) {
        p->caplen = 2 * p->caplen + 64;
        p->len = igrow(p->len, p->caplen);
        p->at = igrow(p->at, p->caplen);
    }
    if (p->nq + m > p->capq) {
        p->capq = 2 * (p->nq + m) + 256;
        p->q = (double *)ed_realloc(p->q, (size_t)p->capq * 2 *
                                    sizeof(double));
    }
    p->at[p->nlen] = p->nq;
    p->len[p->nlen++] = m;
    d->nl++;
    d->nq += m;
    q = p->q + 2 * p->nq;
    p->nq += m;
    for (i = 0; i < m; i++, q += 2) {
        s = v ? p->v + 5 * idx[i] + 3 : p->cl[0] + 3 * i;
        x = q[0] = s[0];
        y = q[1] = s[1];
        d->box[0] = ED_MIN(d->box[0], x);
        d->box[1] = ED_MIN(d->box[1], y);
        d->box[2] = ED_MAX(d->box[2], x);
        d->box[3] = ED_MAX(d->box[3], y);
    }
}

static ed_pface *new_face(ed_painter *p, int f)
{
    ed_pface *d;

    if (p->nd >= p->capd) {
        p->capd = 2 * p->capd + 64;
        p->d = (ed_pface *)ed_realloc(p->d, (size_t)p->capd *
                                      sizeof(ed_pface));
        p->ord = igrow(p->ord, p->capd);
        p->byx = igrow(p->byx, p->capd);
        p->in = igrow(p->in, p->capd);
        p->aft = igrow(p->aft, p->capd);
    }
    d = &p->d[p->nd];
    memset(d, 0, sizeof *d);
    d->f = f;
    d->l0 = p->nlen;
    d->q0 = p->nq;
    d->box[0] = d->box[1] = 1e9;
    d->box[2] = d->box[3] = -1e9;
    return d;
}

/* how near its plane is, from the screen; 0: seen edge on */
static int nearness(const ed_camera *c, ed_pface *d)
{
    const double *n = d->pl;
    double k;

    if (c->ortho) {
        if (fabs(n[2]) < 1e-9)
            return 0;
        k = 1.0 / (n[2] * c->scale);
        d->g[2] = -n[3] / n[2];
    } else {
        if (fabs(n[3]) < 1e-9)
            return 0;
        k = 1.0 / (n[3] * c->focal);
        d->g[2] = n[2] / n[3];
    }
    d->g[0] = n[0] * k;
    d->g[1] = -n[1] * k;
    d->g[2] += n[1] * k * c->h * 0.5 - n[0] * k * c->w * 0.5;
    return 1;
}

static double near_at(const ed_pface *d, double x, double y)
{
    return d->g[0] * x + d->g[1] * y + d->g[2];
}

/* is it in the view at all? */
static int in_view(const ed_camera *c, const ed_pface *d)
{
    return d->nq > 0 && d->box[2] >= 0.0 && d->box[3] >= 0.0 &&
           d->box[0] <= c->w && d->box[1] <= c->h;
}

static void collect(ed_painter *p)
{
    const ed_camera *c = &p->cam;
    const ed_pbatch *pb = p->pb;
    ed_pface *d;
    double z0, z1;
    int f, l, k = 0, off = 0, among, cls;

    p->nd = p->nq = p->nlen = 0;
    vertices(p, pb->v, pb->nv);
    among = ed_gv_range(c, pb, &z0, &z1);
    for (f = 0; f < pb->np; f++) {
        p->pk[f] = k;
        p->po[f] = off;
        d = new_face(p, f);
        cls = pb->cls != NULL ? pb->cls[f] : 0;
        if (ed_gv_plane(c, pb, f, k, off, d->wp, d->pl))
            d->back = ed_gv_back(c, d->pl);
        else
            cls = -1;
        if (cls < 0 || ed_gv_culled(cls, d->back, among) ||
            !nearness(c, d)) {
            for (l = 0; l < pb->nloop[f]; l++, k++)
                off += pb->llen[k];
            continue;
        }
        for (l = 0; l < pb->nloop[f]; l++, k++) {
            add_loop(p, d, pb->v, pb->idx + off, pb->llen[k], 1);
            off += pb->llen[k];
        }
        if (in_view(c, d)) {
            p->nd++;
        } else {                        /* its points again */
            p->nlen = d->l0;
            p->nq = d->q0;
        }
    }
}

/* ---- which comes first ----------------------------------------------- */

/* on which sides of b's plane a's corners are */
static int side(ed_painter *p, const ed_pface *a, const ed_pface *b)
{
    const ed_pbatch *pb = p->pb;
    const ed_v3 *v;
    const double *wp = b->wp;
    const int *idx = pb->idx + p->po[a->f];
    double e;
    unsigned char *r = p->rel + (size_t)a->f * (size_t)pb->np + b->f;
    int s = S_KNOWN, n = 0, l;

    if (*r)
        return *r;
    for (l = 0; l < pb->nloop[a->f]; l++)
        n += pb->llen[p->pk[a->f] + l];
    for (; n > 0 && s != (S_KNOWN | S_FRONT | S_BEHIND); n--) {
        v = &pb->v[*idx++];
        e = wp[0] * v->x + wp[1] * v->y + wp[2] * v->z - wp[3];
        if (e > PLANE_TOL)
            s |= S_FRONT;
        else if (e < -PLANE_TOL)
            s |= S_BEHIND;
    }
    *r = (unsigned char)s;
    return s;
}

static int inside(const ed_painter *p, const ed_pface *d, double x, double y)
{
    const double *q, *r;
    int l, i, n, in = 0;

    for (l = d->l0; l < d->l0 + d->nl; l++) {
        n = p->len[l];
        q = p->q + 2 * p->at[l];
        for (i = 0, r = q + 2 * (n - 1); i < n; i++, r = q, q += 2)
            if ((q[1] > y) != (r[1] > y) &&
                x < (r[0] - q[0]) * (y - q[1]) / (r[1] - q[1]) + q[0])
                in = !in;
    }
    return in;
}

/* Which of a and b is nearer at (x, y)?  sum: by how much, added up. */
static void tell(const ed_pface *a, const ed_pface *b, double x, double y,
                 int *seen, double *sum)
{
    double na = near_at(a, x, y), nb = near_at(b, x, y);
    double tol = NEAR_TOL * (fabs(na) + fabs(nb));

    *sum += na - nb;
    if (na - nb > tol)
        *seen |= 1;
    else if (nb - na > tol)
        *seen |= 2;
}

/* Of two faces that overlap on the screen, which is nearer there: 1 a,
   2 b, 0 they don't overlap (or only touch).  Where it is now one, now
   the other, *cross is set, and it is the one that is most of it.  How
   much nearer is linear on the screen, so the corners of the shape both
   cover tell all. */
static int over(const ed_painter *p, const ed_pface *a, const ed_pface *b,
                int *cross)
{
    const double *q, *r, *s, *t;
    double d1, d2, d3, d4, u, sum = 0.0;
    int seen = 0, i, j, k, l, n, m;

    for (i = 0, q = p->q + 2 * a->q0; i < a->nq; i++, q += 2)
        if (q[0] >= b->box[0] && q[0] <= b->box[2] && q[1] >= b->box[1] &&
            q[1] <= b->box[3] && inside(p, b, q[0], q[1]))
            tell(a, b, q[0], q[1], &seen, &sum);
    for (i = 0, q = p->q + 2 * b->q0; i < b->nq; i++, q += 2)
        if (q[0] >= a->box[0] && q[0] <= a->box[2] && q[1] >= a->box[1] &&
            q[1] <= a->box[3] && inside(p, a, q[0], q[1]))
            tell(a, b, q[0], q[1], &seen, &sum);
    for (k = a->l0; k < a->l0 + a->nl; k++) {
        n = p->len[k];
        q = p->q + 2 * p->at[k];
        for (i = 0, r = q + 2 * (n - 1); i < n; i++, r = q, q += 2) {
            if ((q[0] < b->box[0] && r[0] < b->box[0]) ||
                (q[0] > b->box[2] && r[0] > b->box[2]) ||
                (q[1] < b->box[1] && r[1] < b->box[1]) ||
                (q[1] > b->box[3] && r[1] > b->box[3]))
                continue;
            for (l = b->l0; l < b->l0 + b->nl; l++) {
                m = p->len[l];
                s = p->q + 2 * p->at[l];
                for (j = 0, t = s + 2 * (m - 1); j < m;
                     j++, t = s, s += 2) {
                    d1 = (r[0] - q[0]) * (s[1] - q[1]) -
                         (r[1] - q[1]) * (s[0] - q[0]);
                    d2 = (r[0] - q[0]) * (t[1] - q[1]) -
                         (r[1] - q[1]) * (t[0] - q[0]);
                    if ((d1 > 0.0) == (d2 > 0.0))
                        continue;
                    d3 = (t[0] - s[0]) * (q[1] - s[1]) -
                         (t[1] - s[1]) * (q[0] - s[0]);
                    d4 = (t[0] - s[0]) * (r[1] - s[1]) -
                         (t[1] - s[1]) * (r[0] - s[0]);
                    if ((d3 > 0.0) == (d4 > 0.0))
                        continue;
                    u = d1 / (d1 - d2);
                    tell(a, b, s[0] + u * (t[0] - s[0]),
                         s[1] + u * (t[1] - s[1]), &seen, &sum);
                }
            }
        }
    }
    if (seen != 3)
        return seen;
    *cross = 1;
    return sum > 0.0 ? 1 : 2;
}

/* a must be painted before b */
static void before(ed_painter *p, int a, int b)
{
    if (p->nto >= p->capto) {
        p->capto = 2 * p->capto + 256;
        p->to = igrow(p->to, p->capto);
        p->nxt = igrow(p->nxt, p->capto);
    }
    p->to[p->nto] = b;
    p->nxt[p->nto] = p->aft[a];
    p->aft[a] = p->nto++;
    p->in[b]++;
}

/* byx: the faces by their left ends (Shell sort) */
static void left_right(ed_painter *p)
{
    int *x = p->byx, i, j, gap, t;

    for (i = 0; i < p->nd; i++)
        x[i] = i;
    for (gap = 1; gap < p->nd / 9; gap = 3 * gap + 1)
        ;
    for (; gap > 0; gap /= 3)
        for (i = gap; i < p->nd; i++) {
            t = x[i];
            for (j = i; j >= gap && p->d[x[j - gap]].box[0] >
                                    p->d[t].box[0]; j -= gap)
                x[j] = x[j - gap];
            x[j] = t;
        }
}

/* faces i and j, which overlap in x: which is first? */
static void pair(ed_painter *p, int i, int j, int sure, int *cross)
{
    const ed_pface *a = p->d + i, *b = p->d + j;
    int k, ab, ba, sa, sb;

    if (a->box[1] >= b->box[3] || b->box[1] >= a->box[3])
        return;
    sa = side(p, a, b);
    sb = side(p, b, a);
    /* can a hide b, and b a? */
    ab = (sa & (b->back ? S_BEHIND : S_FRONT)) &&
         (sb & (a->back ? S_FRONT : S_BEHIND));
    ba = (sb & (a->back ? S_BEHIND : S_FRONT)) &&
         (sa & (b->back ? S_FRONT : S_BEHIND));
    if ((ab && ba) || (sure && (ab || ba))) {
        k = over(p, a, b, cross);
        ab = k == 1;
        ba = k == 2;
    }
    if (ab)
        before(p, j, i);
    else if (ba)
        before(p, i, j);
}

/* the face to paint next when all that are left wait for another: the
   one whose middle is farthest */
static int farthest(const ed_painter *p)
{
    const ed_pface *d;
    double z, least = 0.0;
    int i, best = -1;

    for (i = 0, d = p->d; i < p->nd; i++, d++) {
        if (p->in[i] <= 0)
            continue;
        z = near_at(d, 0.5 * (d->box[0] + d->box[2]),
                    0.5 * (d->box[1] + d->box[3]));
        if (best < 0 || z < least) {
            best = i;
            least = z;
        }
    }
    return best;
}

/* Sort.  sure: look at each pair on the screen, not only at those where
   the planes don't tell: boxes that overlap without the faces doing so
   can close a circle.  Returns 0 if there is one (sure: it is broken,
   and *cross set). */
static int sort(ed_painter *p, int sure, int *cross)
{
    int i, j, k, n, done;
    double x1;

    p->nto = 0;
    for (i = 0; i < p->nd; i++) {
        p->in[i] = 0;
        p->aft[i] = -1;
    }
    for (i = 0; i < p->nd; i++) {
        x1 = p->d[p->byx[i]].box[2];
        for (j = i + 1; j < p->nd && p->d[p->byx[j]].box[0] < x1; j++)
            pair(p, p->byx[i], p->byx[j], sure, cross);
    }
    n = 0;
    for (i = 0; i < p->nd; i++)
        if (p->in[i] == 0)
            p->ord[n++] = i;
    for (done = 0; done < p->nd; done++) {
        if (done == n) {
            if (!sure)
                return 0;
            *cross = 1;
            k = farthest(p);
            p->in[k] = 0;
            p->ord[n++] = k;
        }
        for (k = p->aft[p->ord[done]]; k >= 0; k = p->nxt[k])
            if (--p->in[p->to[k]] == 0)
                p->ord[n++] = p->to[k];
    }
    return 1;
}

int ed_pt_order(ed_painter *p, const ed_camera *c, const ed_pbatch *pb)
{
    int i, n, cross = 0;

    if (pb == NULL || pb->pl == NULL || pb->np > ED_PT_MAXF)
        return 0;
    p->cam = *c;
    p->pb = pb;
    if (pb->np > p->cappk || p->pk == NULL) {
        p->cappk = pb->np + 64;
        p->pk = igrow(p->pk, p->cappk);
        p->po = igrow(p->po, p->cappk);
        p->pos = igrow(p->pos, p->cappk);
    }
    n = pb->np * pb->np;
    if (pb->key == 0 || pb->key != p->relkey || pb->np != p->nrel) {
        if (n > p->caprel || p->rel == NULL) {
            p->caprel = n + n / 2 + 64;
            ed_free(p->rel);
            p->rel = (unsigned char *)ed_malloc((size_t)p->caprel);
        }
        memset(p->rel, 0, (size_t)n);
        p->relkey = pb->key;
        p->nrel = pb->np;
    }
    collect(p);
    left_right(p);
    if (!sort(p, 0, &cross)) {
        cross = 0;
        sort(p, 1, &cross);
    }
    for (i = 0; i < pb->np; i++)
        p->pos[i] = -1;
    for (i = 0; i < p->nd; i++)
        p->pos[p->d[p->ord[i]].f] = i;
    return cross ? 2 : 1;
}

int ed_pt_count(const ed_painter *p)
{
    return p->nd;
}

const ed_pface *ed_pt_face(const ed_painter *p, int k)
{
    return &p->d[p->ord[k]];
}

const double *ed_pt_loop(const ed_painter *p, int l, int *n)
{
    *n = p->len[l];
    return p->q + 2 * p->at[l];
}

const int *ed_pt_corners(const ed_painter *p, int f, int *n)
{
    *n = p->pb->llen[p->pk[f]];
    return p->pb->idx + p->po[f];
}

/* ---- lines ------------------------------------------------------------ */

int ed_pt_seg(const ed_painter *p, int a, int b, double *o)
{
    const double *u = p->v + 5 * a, *v = p->v + 5 * b;

    if (!p->ok[a] || !p->ok[b])
        return ed_cam_seg_view(&p->cam, u, v, o);
    o[0] = u[3];
    o[1] = u[4];
    o[2] = v[3];
    o[3] = v[4];
    return 1;
}

void ed_pt_edges(ed_painter *p, const ed_lbatch *lb)
{
    int i, a, b;

    if (p->nd + 1 > p->capeh) {
        p->capeh = 2 * p->nd + 64;
        p->ehead = igrow(p->ehead, p->capeh);
    }
    if (lb->ne > p->capen) {
        p->capen = lb->ne + lb->ne / 2 + 64;
        p->enext = igrow(p->enext, p->capen);
    }
    for (i = 0; i <= p->nd; i++)
        p->ehead[i] = -1;
    for (i = 0; i < lb->ne; i++) {
        a = b = -1;
        if (lb->ef != NULL) {
            a = lb->ef[2 * i];
            b = lb->ef[2 * i + 1];
        }
        if (a < 0 || b < 0 || a >= p->pb->np || b >= p->pb->np) {
            a = p->nd;
        } else {
            a = ED_MAX(p->pos[a], p->pos[b]);
            if (a < 0)
                continue;               /* neither shows */
        }
        p->enext[i] = p->ehead[a];
        p->ehead[a] = i;
    }
}

int ed_pt_edge1(const ed_painter *p, int k)
{
    return p->ehead[k];
}

int ed_pt_next(const ed_painter *p, int e)
{
    return p->enext[e];
}

/* the line being cut: x y and nearness at its ends, and the pieces
   (from 0 to 1 along it) that do not show, in order and apart */
typedef struct {
    double a[3], d[3];
    double h[MAXH][2];
    int    nh;
} cutline;

static void hide(cutline *c, double t0, double t1)
{
    int i, j;

    if (t1 <= t0)
        return;
    /* the pieces i .. j - 1 that it meets become one */
    for (i = 0; i < c->nh && c->h[i][1] < t0; i++)
        ;
    for (j = i; j < c->nh && c->h[j][0] <= t1; j++) {
        t0 = ED_MIN(t0, c->h[j][0]);
        t1 = ED_MAX(t1, c->h[j][1]);
    }
    if (i == j && c->nh >= MAXH)
        return;
    memmove(c->h + i + 1, c->h + j, (size_t)(c->nh - j) * sizeof c->h[0]);
    c->nh += 1 - (j - i);
    c->h[i][0] = t0;
    c->h[i][1] = t1;
}

/* how much nearer than d the line is at t; *tol: what is as good as 0 */
static double before_d(const ed_pface *d, const cutline *c, double t,
                       double *tol)
{
    double e = c->a[2] + t * c->d[2];

    *tol = NEAR_TOL * 10.0 * fabs(e);
    return e - near_at(d, c->a[0] + t * c->d[0], c->a[1] + t * c->d[1]);
}

/* Take away what would lie on the pixels of d's border from q to r: the
   edge is drawn already.  Not where the line passes in front, by more
   than d's depth changes in a pixel (the slack r_soft.c gives an edge).
   s, w: how far q and r are from the line, times its length. */
static void off_border(const ed_pface *d, cutline *c, const double *q,
                       const double *r, double s, double w)
{
    const double *a = c->a, *u = c->d;
    double uu = u[0] * u[0] + u[1] * u[1], len = sqrt(uu), b = BORDER * len;
    double v0 = 0.0, v1 = 1.0, t0, t1, lo, hi, tol, e;
    double slack = fabs(d->g[0]) + fabs(d->g[1]);
    int i;

    if ((s > b && w > b) || (s < -b && w < -b))
        return;
    /* the part of it that is near: v from r to q, t along the line */
    if (s != w) {
        lo = (-b - w) / (s - w);
        hi = (b - w) / (s - w);
        v0 = ED_MAX(v0, ED_MIN(lo, hi));
        v1 = ED_MIN(v1, ED_MAX(lo, hi));
    }
    t0 = ((r[0] + v0 * (q[0] - r[0]) - a[0]) * u[0] +
          (r[1] + v0 * (q[1] - r[1]) - a[1]) * u[1]) / uu;
    t1 = ((r[0] + v1 * (q[0] - r[0]) - a[0]) * u[0] +
          (r[1] + v1 * (q[1] - r[1]) - a[1]) * u[1]) / uu;
    lo = ED_MIN(t0, t1);
    hi = ED_MAX(t0, t1);
    if (hi < 0.0 || lo > 1.0)
        return;
    /* (each call sets tol: not in one expression with its use) */
    for (i = 0; i < 3; i++) {
        e = before_d(d, c, i == 0 ? lo : i == 1 ? hi : 0.5 * (lo + hi),
                     &tol);
        if (e <= slack + tol)
            break;
    }
    if (i == 3)
        return;
    hide(c, ED_MAX(lo - BORDER / len, 0.0), ED_MIN(hi + BORDER / len, 1.0));
}

/* Take away what d hides of the line; under: and off_border(). */
static void cut_by(const ed_painter *p, const ed_pface *d, cutline *c,
                   int under)
{
    const double *q, *r, *a = c->a, *u = c->d;
    double t[MAXT], s, w, e0, e1, tol, x, y, lo, hi, b;
    int l, i, j, m, n = 0;

    /* all of its box on one side of the line? */
    s = u[0] * (d->box[1] - a[1]) - u[1] * (d->box[0] - a[0]);
    x = -u[1] * (d->box[2] - d->box[0]);
    y = u[0] * (d->box[3] - d->box[1]);
    lo = s + ED_MIN(x, 0.0) + ED_MIN(y, 0.0);
    hi = s + ED_MAX(x, 0.0) + ED_MAX(y, 0.0);
    b = under ? BORDER * (fabs(u[0]) + fabs(u[1])) : 0.0;
    if (lo > b || hi < -b)
        return;
    for (l = d->l0; l < d->l0 + d->nl; l++) {
        m = p->len[l];
        if (m == 0)
            continue;
        q = p->q + 2 * p->at[l];
        r = q + 2 * (m - 1);
        w = u[0] * (r[1] - a[1]) - u[1] * (r[0] - a[0]);
        for (i = 0; i < m; i++, r = q, q += 2, w = s) {
            s = u[0] * (q[1] - a[1]) - u[1] * (q[0] - a[0]);
            if (under)
                off_border(d, c, q, r, s, w);
            if ((s > 0.0) == (w > 0.0) || n >= MAXT)
                continue;
            x = q[0] + s / (s - w) * (r[0] - q[0]);
            y = q[1] + s / (s - w) * (r[1] - q[1]);
            e0 = fabs(u[0]) > fabs(u[1]) ? (x - a[0]) / u[0]
                                         : (y - a[1]) / u[1];
            for (j = n++; j > 0 && t[j - 1] > e0; j--)
                t[j] = t[j - 1];
            t[j] = e0;
        }
    }
    for (i = 0; i + 1 < n; i += 2) {
        lo = ED_MAX(t[i], 0.0);
        hi = ED_MIN(t[i + 1], 1.0);
        if (hi <= lo)
            continue;
        e0 = before_d(d, c, lo, &tol);
        e0 += tol;
        e1 = before_d(d, c, hi, &tol);
        e1 += tol;
        if (e0 < 0.0 && e1 < 0.0)
            hide(c, lo, hi);
        else if (e0 < 0.0)
            hide(c, lo, lo + (hi - lo) * e0 / (e0 - e1));
        else if (e1 < 0.0)
            hide(c, lo + (hi - lo) * e0 / (e0 - e1), hi);
    }
}

int ed_pt_line(const ed_painter *p, ed_v3 a, ed_v3 b, int under,
               double *out, int max)
{
    const ed_camera *c = &p->cam;
    const ed_pface *d;
    cutline l;
    double va[3], vb[3], s[4], q[4], r[4], t, t0 = 0.0, t1 = 1.0;
    double x0, y0, x1, y1;
    int i, n = 0;

    ed_cam_to_view(c, a, va);
    ed_cam_to_view(c, b, vb);
    if (!c->ortho) {
        if (va[2] < c->near_d && vb[2] < c->near_d)
            return 0;
        t = (c->near_d - va[2]) / (vb[2] - va[2] != 0.0 ? vb[2] - va[2]
                                                        : 1.0);
        if (va[2] < c->near_d)
            for (i = 0; i < 3; i++)
                va[i] += t * (vb[i] - va[i]);
        else if (vb[2] < c->near_d)
            for (i = 0; i < 3; i++)
                vb[i] = va[i] + t * (vb[i] - va[i]);
    }
    project(c, va, s);
    project(c, vb, s + 2);
    l.a[0] = s[0];
    l.a[1] = s[1];
    l.a[2] = c->ortho ? -va[2] : 1.0 / va[2];
    l.d[0] = s[2] - s[0];
    l.d[1] = s[3] - s[1];
    l.d[2] = (c->ortho ? -vb[2] : 1.0 / vb[2]) - l.a[2];
    l.nh = 0;
    if (fabs(l.d[0]) + fabs(l.d[1]) < 0.01)
        return 0;
    /* the piece in the view (Liang-Barsky) */
    q[0] = -l.d[0];
    r[0] = l.a[0] + ED_CAM_GUARD;
    q[1] = l.d[0];
    r[1] = c->w + ED_CAM_GUARD - l.a[0];
    q[2] = -l.d[1];
    r[2] = l.a[1] + ED_CAM_GUARD;
    q[3] = l.d[1];
    r[3] = c->h + ED_CAM_GUARD - l.a[1];
    for (i = 0; i < 4; i++) {
        if (q[i] == 0.0) {
            if (r[i] < 0.0)
                return 0;
        } else if (q[i] < 0.0) {
            t0 = ED_MAX(t0, r[i] / q[i]);
        } else {
            t1 = ED_MIN(t1, r[i] / q[i]);
        }
    }
    if (t0 >= t1)
        return 0;
    for (i = 0; i < 3; i++) {
        l.a[i] += t0 * l.d[i];
        l.d[i] *= t1 - t0;
    }
    t = under ? BORDER : 0.0;
    x0 = ED_MIN(l.a[0], l.a[0] + l.d[0]) - t;
    x1 = ED_MAX(l.a[0], l.a[0] + l.d[0]) + t;
    y0 = ED_MIN(l.a[1], l.a[1] + l.d[1]) - t;
    y1 = ED_MAX(l.a[1], l.a[1] + l.d[1]) + t;
    for (i = 0, d = p->d; i < p->nd; i++, d++)
        if (d->box[0] <= x1 && d->box[2] >= x0 && d->box[1] <= y1 &&
            d->box[3] >= y0)
            cut_by(p, d, &l, under);
    /* what is left between the hidden pieces, but for specks */
    t0 = 0.05 / (fabs(l.d[0]) + fabs(l.d[1]));
    for (i = 0, t = 0.0; i <= l.nh && n < max; i++) {
        t1 = i < l.nh ? l.h[i][0] : 1.0;
        if (t1 - t > t0) {
            out[4 * n] = l.a[0] + t * l.d[0];
            out[4 * n + 1] = l.a[1] + t * l.d[1];
            out[4 * n + 2] = l.a[0] + t1 * l.d[0];
            out[4 * n + 3] = l.a[1] + t1 * l.d[1];
            n++;
        }
        if (i < l.nh)
            t = ED_MAX(t, l.h[i][1]);
    }
    return n;
}
