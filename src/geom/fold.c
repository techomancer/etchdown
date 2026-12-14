/*
 * fold.c - auto-fold (UX_SPEC 8, Move): before vertices move, a face
 * that the move would bend gets fold lines, so that every piece stays
 * flat; after the move, fold lines between pieces that are still
 * coplanar go again.  The fold lines cut off triangles at the moved
 * corners (ear clipping, ears at moved vertices first), so the part of
 * the face that does not move stays one face.  A face with holes is not
 * folded: the move is refused.
 */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "geom/gops.h"

#define GV(h) ED_GVP(s, h)

static ed_v3 moved(ed_eset *s, ed_h v, const ed_u8 *mk, const ed_m4 *M)
{
    return mk[v] ? ed_m4_point(M, GV(v)->p) : GV(v)->p;
}

/* would the loop be bent after the move? */
static int bends(ed_eset *s, const ed_h *v, int n, const ed_u8 *mk,
                 const ed_m4 *M)
{
    ed_v3 nrm = ed_v3_make(0, 0, 0), cen = ed_v3_make(0, 0, 0), a, b;
    ed_plane pl;
    int i;

    for (i = 0; i < n; i++) {
        a = moved(s, v[i], mk, M);
        b = moved(s, v[(i + 1) % n], mk, M);
        nrm.x += (a.y - b.y) * (a.z + b.z);
        nrm.y += (a.z - b.z) * (a.x + b.x);
        nrm.z += (a.x - b.x) * (a.y + b.y);
        cen = ed_v3_add(cen, a);
    }
    if (ed_v3_len(nrm) <= 0.0)
        return 1;
    pl = ed_plane_make(ed_v3_scale(cen, 1.0 / n), ed_v3_norm(nrm));
    for (i = 0; i < n; i++)
        if (fabs(ed_plane_dist(&pl, moved(s, v[i], mk, M))) >= 0.5 * s->tol)
            return 1;
    return 0;
}

static double cross2(const double *p, int a, int b, int c)
{
    return (p[2 * b] - p[2 * a]) * (p[2 * c + 1] - p[2 * b + 1]) -
           (p[2 * b + 1] - p[2 * a + 1]) * (p[2 * c] - p[2 * b]);
}

/* strictly inside triangle a b c (turning sg) */
static int inside(const double *p, int a, int b, int c, int q, double sg)
{
    return sg * cross2(p, a, b, q) > 0.0 && sg * cross2(p, b, c, q) > 0.0 &&
           sg * cross2(p, c, a, q) > 0.0;
}

/* Ear clipping on loop v[0..n-1] (2D points p): diagonals into dv as
   vertex pairs, until no moved vertex is left (or a triangle).
   Returns 0 if no ear can be found. */
static int clip(ed_eset *s, const ed_h *v, int n, const double *p,
                const ed_u8 *mk, ed_hvec *dv)
{
    int *r, m = n, i, j, k, a, b, pass, any, ok = 1;
    double area = 0.0, sg;

    for (i = 0; i < n; i++)
        area += cross2(p, 0, i, (i + 1) % n);
    sg = area < 0.0 ? -1.0 : 1.0;
    r = (int *)ed_malloc((size_t)n * sizeof(int));
    for (i = 0; i < n; i++)
        r[i] = i;
    while (m > 3) {
        for (any = 0, i = 0; i < m; i++)
            any |= mk[v[r[i]]];
        if (!any)
            break;              /* what is left does not move: flat */
        k = -1;
        for (pass = 0; pass < 2 && k < 0; pass++)
            for (i = 0; i < m && k < 0; i++) {
                if (pass == 0 && !mk[v[r[i]]])
                    continue;
                a = r[(i + m - 1) % m];
                b = r[(i + 1) % m];
                if (sg * cross2(p, a, r[i], b) <= 1e-12)
                    continue;   /* reflex or flat: not an ear */
                for (j = 0; j < m; j++)
                    if (r[j] != a && r[j] != b && r[j] != r[i] &&
                        inside(p, a, r[i], b, r[j], sg))
                        break;
                if (j == m)
                    k = i;
            }
        if (k < 0) {
            ok = 0;
            break;
        }
        ed_hv_push(dv, v[r[(k + m - 1) % m]]);
        ed_hv_push(dv, v[r[(k + 1) % m]]);
        for (i = k; i < m - 1; i++)
            r[i] = r[i + 1];
        m--;
    }
    ED_UNUSED(s);
    ed_free(r);
    return ok;
}

int ed_g_fold(ed_eset *s, const ed_u8 *mk, const ed_m4 *M, ed_hvec *dv)
{
    ed_hvec faces;
    ed_gloops L;
    ed_h v, e0, e, c0, c, f;
    ed_gopt o;
    ed_gres res;
    double *p;
    int i, k, ax, n = ED_GN(s, ED_GV), nd0 = dv->n, rc = ED_G_OK;
    ed_u8 *fk;

    memset(&faces, 0, sizeof faces);
    memset(&o, 0, sizeof o);
    fk = (ed_u8 *)ed_calloc((size_t)ED_GN(s, ED_GF) + 1, 1);
    for (v = 1; (int)v < n; v++) {
        if (!mk[v] || (e0 = GV(v)->e) == 0)
            continue;
        e = e0;
        do {
            if ((c0 = ED_GEP(s, e)->c) != 0) {
                c = c0;
                do {
                    f = ed_g_cface(s, c);
                    if (!fk[f]) {
                        fk[f] = 1;
                        ed_hv_push(&faces, f);
                    }
                    c = ED_GCP(s, c)->rn;
                } while (c != c0);
            }
            e = ed_g_dnext(s, e, v);
        } while (e != e0);
    }
    for (i = 0; i < faces.n && rc == ED_G_OK; i++) {
        f = faces.a[i];
        if (ed_g_floops(s, f, &L) < 1)
            continue;
        if (L.len[0] > 3 && bends(s, L.v, L.len[0], mk, M)) {
            if (L.nl > 1) {
                ed_g_why = "a face with holes would bend: move it "
                           "differently";
                rc = ED_G_FAIL;
            } else {
                ax = ed_g_dom(ED_GFP(s, f)->pl.n);
                p = (double *)ed_malloc((size_t)L.len[0] * 2 *
                                        sizeof(double));
                for (k = 0; k < L.len[0]; k++) {
                    p[2 * k] = ax == 0 ? L.p[k].y : L.p[k].x;
                    p[2 * k + 1] = ax == 2 ? L.p[k].y : L.p[k].z;
                }
                if (!clip(s, L.v, L.len[0], p, mk, dv)) {
                    ed_g_why = "a face would bend: move it differently";
                    rc = ED_G_FAIL;
                }
                ed_free(p);
            }
        }
        ed_g_lfree(&L);
    }
    /* the fold lines, while the faces are still flat */
    for (i = nd0; i + 1 < dv->n && rc == ED_G_OK; i += 2)
        if (ed_g_line(s, GV(dv->a[i])->p, GV(dv->a[i + 1])->p, &o, &res) ==
            ED_G_FAIL)
            rc = ED_G_FAIL;
    ed_free(fk);
    ed_hv_free(&faces);
    return rc;
}

int ed_g_unfold(ed_eset *s, const ed_hvec *dv)
{
    ed_h e, f1, f2, c;
    int i;

    for (i = 0; i + 1 < dv->n; i += 2) {
        if (!ed_g_alive(s, ED_GV, dv->a[i]) ||
            !ed_g_alive(s, ED_GV, dv->a[i + 1]) ||
            (e = ed_g_edge_of(s, dv->a[i], dv->a[i + 1])) == 0 ||
            ed_g_nfaces(s, e) != 2)
            continue;
        c = ED_GEP(s, e)->c;
        f1 = ed_g_cface(s, c);
        f2 = ed_g_cface(s, ED_GCP(s, c)->rn);
        if (f1 == f2 ||
            1.0 - fabs(ed_v3_dot(ED_GFP(s, f1)->pl.n,
                                 ED_GFP(s, f2)->pl.n)) > 1e-9)
            continue;
        if (ed_g_erase(s, &e, 1, NULL) == ED_G_FAIL)
            return ED_G_FAIL;
    }
    return ED_G_OK;
}
