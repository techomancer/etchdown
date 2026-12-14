/*
 * follow.c - Follow Me (UX_SPEC 9.5): face f swept along a path.  The
 * face's loops go from station to station: each point moves along the
 * path's segment to the next corner's miter plane (halfway between the
 * two segments), so every side is a flat quad.  An open path ends on
 * the face's own plane carried round the corners (a face square to the
 * path ends square to it), and the face is the start cap, turned to
 * look back.  A closed path ends where it began: the face goes and its
 * loops are the seam.
 */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "geom/gops.h"

#define GE(h) ED_GEP(s, h)
#define GU(h) ED_GUP(s, h)

/* the shortest rotation taking unit a to unit b, applied to v */
static ed_v3 turn(ed_v3 a, ed_v3 b, ed_v3 v)
{
    ed_v3 k = ed_v3_cross(a, b);
    double sn = ed_v3_len(k), cs = ed_v3_dot(a, b);

    if (sn < 1e-12)
        return v;
    k = ed_v3_scale(k, 1.0 / sn);
    return ed_v3_add(ed_v3_add(ed_v3_scale(v, cs),
                               ed_v3_scale(ed_v3_cross(k, v), sn)),
                     ed_v3_scale(k, ed_v3_dot(k, v) * (1.0 - cs)));
}

/* q moved along d to the plane through p with normal n; 0 if it can't
   go forward (back: any way) */
static int to_plane(ed_v3 q, ed_v3 d, ed_v3 p, ed_v3 n, double tol,
                    int back, ed_v3 *out)
{
    double dn = ed_v3_dot(d, n), t;

    if (fabs(dn) < 1e-12)
        return 0;
    t = ed_v3_dot(ed_v3_sub(p, q), n) / dn;
    *out = ed_v3_add(q, ed_v3_scale(d, t));
    return back || t > -tol;
}

/* a face from nl loops (outer first, the outer counterclockwise about
   normal); the points weld to vertices, edges are reused */
static ed_h add_loops(ed_eset *s, const ed_v3 *pts, const int *len, int nl,
                      ed_v3 normal)
{
    ed_h *v, *ce, f = 0;
    ed_u8 *rev;
    ed_v3 nn = ed_v3_make(0.0, 0.0, 0.0);
    ed_plane pl;
    int i, j, l, first, np = 0;

    for (l = 0; l < nl; l++)
        np += len[l];
    v = (ed_h *)ed_malloc((size_t)np * sizeof(ed_h));
    ce = (ed_h *)ed_malloc((size_t)np * sizeof(ed_h));
    rev = (ed_u8 *)ed_malloc((size_t)np);
    for (i = 0; i < np; i++) {
        v[i] = ed_g_near_vert(s, pts[i], s->tol);
        if (v[i] == 0)
            v[i] = ed_g_mkvert(s, pts[i]);
    }
    for (i = 0; i < len[0]; i++)
        nn = ed_v3_add(nn, ed_v3_cross(pts[i], pts[(i + 1) % len[0]]));
    if (ed_v3_len(nn) <= 0.0 || ed_v3_dot(nn, normal) <= 0.0)
        goto out;
    for (first = 0, l = 0; l < nl; first += len[l++])
        for (i = 0; i < len[l]; i++) {
            j = first + (i + 1) % len[l];
            if (v[first + i] == v[j])
                goto out;
            ce[first + i] = ed_g_edge_of(s, v[first + i], v[j]);
            if (ce[first + i] == 0)
                ce[first + i] = ed_g_mkedge(s, v[first + i], v[j]);
            rev[first + i] = (ed_u8)(GE(ce[first + i])->v[0] !=
                                     v[first + i]);
        }
    pl = ed_plane_make(pts[0], ed_v3_norm(nn));
    f = ed_g_mkface(s, &pl, nl, len, ce, rev);
out:
    ed_free(v);
    ed_free(ce);
    ed_free(rev);
    return f;
}

/* the path without repeated points and straight-through corners */
static int clean_path(const ed_v3 *in, int n, int closed, double tol,
                      ed_v3 *out)
{
    int i, m = 0, again = 1;
    ed_v3 a, b;

    for (i = 0; i < n; i++)
        if (m == 0 || ed_v3_dist(in[i], out[m - 1]) > tol)
            out[m++] = in[i];
    if (closed && m > 1 && ed_v3_dist(out[0], out[m - 1]) <= tol)
        m--;
    while (again && m > 2) {
        again = 0;
        for (i = closed ? 0 : 1; i < (closed ? m : m - 1); i++) {
            a = ed_v3_norm(ed_v3_sub(out[i], out[(i + m - 1) % m]));
            b = ed_v3_norm(ed_v3_sub(out[(i + 1) % m], out[i]));
            if (ed_v3_len(ed_v3_cross(a, b)) < 1e-9 &&
                ed_v3_dot(a, b) > 0.0) {
                for (; i + 1 < m; i++)
                    out[i] = out[i + 1];
                m--;
                again = 1;
                break;
            }
        }
    }
    return m;
}

int ed_g_follow(ed_eset *s, ed_h f, const ed_v3 *path_in, int np_in,
                int closed, const ed_u8 *smooth_in)
{
    ed_gloops L;
    ed_v3 *P, *d, *Q = NULL, *cap = NULL, n0, nE, X, m;
    ed_u8 *sm = NULL;
    ed_hvec stray;
    ed_h h, e, c;
    double tol = s->tol, a, sgn, t0;
    int n, nseg, nst, npt, i, j, k, l, first, at, b, rc = ED_G_OK, *rlen;

    ed_g_why = "the path is too short";
    if (!ed_g_alive(s, ED_GF, f) || np_in < 2)
        return ED_G_FAIL;
    ed_g_why = NULL;
    P = (ed_v3 *)ed_malloc((size_t)np_in * sizeof(ed_v3));
    n = clean_path(path_in, np_in, closed, tol, P);
    if (n < (closed ? 3 : 2)) {
        ed_free(P);
        ed_g_why = "the path is too short";
        return ED_G_FAIL;
    }
    /* smooth: per kept point, from the nearest given point */
    sm = (ed_u8 *)ed_calloc((size_t)n, 1);
    for (i = 0; smooth_in != NULL && i < n; i++)
        for (j = 0; j < np_in; j++)
            if (ed_v3_dist(P[i], path_in[j]) <= tol && smooth_in[j])
                sm[i] = 1;
    nseg = closed ? n : n - 1;
    d = (ed_v3 *)ed_malloc((size_t)nseg * sizeof(ed_v3));
    for (i = 0; i < nseg; i++)
        d[i] = ed_v3_norm(ed_v3_sub(P[(i + 1) % n], P[i]));
    for (i = closed ? 0 : 1; i < nseg; i++)
        if (ed_v3_dot(d[(i + nseg - 1) % nseg], d[i]) < -1.0 + 1e-9) {
            ed_g_why = "the path turns back on itself";
            rc = ED_G_FAIL;
            goto done;
        }
    ed_g_floops(s, f, &L);
    n0 = ED_GFP(s, f)->pl.n;
    a = ed_v3_dot(n0, d[0]);
    if (fabs(a) < 1e-6) {
        ed_g_lfree(&L);
        ed_g_why = "the path runs along the face";
        rc = ED_G_FAIL;
        goto done;
    }
    sgn = a > 0.0 ? 1.0 : -1.0;
    npt = L.np;
    nst = closed ? n + 1 : n;
    Q = (ed_v3 *)ed_malloc((size_t)nst * (size_t)npt * sizeof(ed_v3));
    /* station 0: the face (closed: on the first corner's miter) */
    for (k = 0; k < npt; k++)
        Q[k] = L.p[k];
    if (closed) {
        m = ed_v3_norm(ed_v3_add(d[n - 1], d[0]));
        for (k = 0; k < npt; k++)
            if (!to_plane(L.p[k], d[0], P[0], m, tol, 1, &Q[k]))
                rc = ED_G_FAIL;
    }
    /* the corners */
    for (i = 1; rc == ED_G_OK && i < (closed ? n : n - 1); i++) {
        m = ed_v3_norm(ed_v3_add(d[i - 1], d[i]));
        for (k = 0; k < npt; k++)
            if (!to_plane(Q[(i - 1) * npt + k], d[i - 1], P[i], m, tol, 0,
                          &Q[i * npt + k]) ||
                ed_v3_dist(Q[(i - 1) * npt + k], Q[i * npt + k]) <= tol)
                rc = ED_G_FAIL;
    }
    /* the end */
    if (rc == ED_G_OK && closed) {
        m = ed_v3_norm(ed_v3_add(d[n - 1], d[0]));
        for (k = 0; k < npt; k++) {
            if (!to_plane(Q[(n - 1) * npt + k], d[n - 1], P[0], m, tol, 0,
                          &Q[n * npt + k]))
                rc = ED_G_FAIL;
            else if (ed_v3_dist(Q[n * npt + k], Q[k]) > 10.0 * tol) {
                ed_g_why = "the path twists: the ends don't meet";
                rc = ED_G_FAIL;
            }
            Q[n * npt + k] = Q[k];
        }
    } else if (rc == ED_G_OK) {
        nE = n0;
        for (i = 1; i < nseg; i++)
            nE = turn(d[i - 1], d[i], nE);
        t0 = ed_v3_dot(ed_v3_sub(L.p[0], P[0]), n0) / a;
        X = ed_v3_add(P[n - 1], ed_v3_scale(d[nseg - 1], t0));
        for (k = 0; k < npt; k++)
            if (!to_plane(Q[(n - 2) * npt + k], d[nseg - 1], X, nE, tol, 0,
                          &Q[(n - 1) * npt + k]) ||
                ed_v3_dist(Q[(n - 2) * npt + k],
                           Q[(n - 1) * npt + k]) <= tol)
                rc = ED_G_FAIL;
    }
    if (rc == ED_G_FAIL) {
        if (ed_g_why == NULL)
            ed_g_why = "the face is too big for a corner of the path";
        ed_g_lfree(&L);
        goto done;
    }

    /* the face: the start cap, looking back; closed: it goes */
    memset(&stray, 0, sizeof stray);
    if (closed) {
        for (k = 0; k < npt; k++)
            ed_hv_push(&stray, L.e[k]);
        ed_g_kface(s, f);
    } else if (sgn > 0.0) {
        ed_g_flip(s, f);                /* the plane too */
    }
    /* the sides */
    for (i = 0; rc == ED_G_OK && i < nseg; i++)
        for (first = 0, l = 0; rc == ED_G_OK && l < L.nl;
             first += L.len[l++])
            for (k = 0; k < L.len[l]; k++) {
                ed_v3 q[4];

                at = first + k;
                b = first + (k + 1) % L.len[l];
                q[0] = Q[i * npt + at];
                q[1] = Q[i * npt + b];
                q[2] = Q[(i + 1) * npt + b];
                q[3] = Q[(i + 1) * npt + at];
                h = ed_g_addface(s, q, 4, ed_v3_scale(ed_v3_cross(
                        ed_v3_sub(q[1], q[0]), d[i]), sgn));
                if (h == 0) {
                    ed_g_why = "a side would be flat";
                    rc = ED_G_FAIL;
                    break;
                }
                /* soft where the face's outline is a curve */
                e = ed_g_edge_of(s, ed_g_near_vert(s, q[1], tol),
                                 ed_g_near_vert(s, q[2], tol));
                c = GE(L.e[at])->cu;
                if (e != 0 && c != 0 && c == GE(L.e[b])->cu &&
                    GU(c)->kind != ED_CU_POLYGON)
                    ed_g_eflags(s, e, ED_E_SOFT | ED_E_SMOOTH, 0);
                /* and where the path is */
                j = (i + 1) % n;
                if (sm[j] && (closed || j < n - 1)) {
                    e = ed_g_edge_of(s, ed_g_near_vert(s, q[2], tol),
                                     ed_g_near_vert(s, q[3], tol));
                    if (e != 0)
                        ed_g_eflags(s, e, ED_E_SOFT | ED_E_SMOOTH, 0);
                }
            }
    /* the end cap */
    if (rc == ED_G_OK && !closed) {
        cap = (ed_v3 *)ed_malloc((size_t)npt * sizeof(ed_v3));
        rlen = L.len;
        for (first = 0, l = 0; l < L.nl; first += L.len[l++])
            for (k = 0; k < L.len[l]; k++)
                cap[first + k] = Q[(n - 1) * npt + first +
                                   (sgn > 0.0 ? k : (L.len[l] - k) %
                                    L.len[l])];
        if (add_loops(s, cap, rlen, L.nl, d[nseg - 1]) == 0) {
            ed_g_why = "the end would be flat";
            rc = ED_G_FAIL;
        }
    }
    /* closed: the face's edges no face uses */
    for (k = 0; k < stray.n; k++)
        if (ed_g_alive(s, ED_GE, stray.a[k]) && GE(stray.a[k])->c == 0)
            ed_g_erase(s, &stray.a[k], 1, NULL);
    ed_hv_free(&stray);
    ed_g_lfree(&L);
done:
    ed_free(cap);
    ed_free(Q);
    ed_free(d);
    ed_free(sm);
    ed_free(P);
    return rc;
}
