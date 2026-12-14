/* shape.c - polylines drawn as one stroke: Rectangle, Circle, Arc. */
#include "port/ed_port.h"
#include "geom/gops.h"

int ed_g_poly(ed_eset *s, const ed_v3 *pts, int n, int closed,
              const ed_gcurve *cu, const ed_gopt *o, int *faces)
{
    ed_hvec ev;
    ed_gres r;
    ed_h u = 0;
    int i, rc = ED_G_OK, made = 0, segs = closed ? n : n - 1;

    ev.a = NULL;
    ev.n = ev.cap = 0;
    for (i = 0; i < segs; i++) {
        rc = ed_g_line2(s, pts[i], pts[(i + 1) % n], o, &r, &ev);
        if (rc == ED_G_FAIL)
            break;
        rc = ED_G_OK;
        made += r.faces;
    }
    if (rc == ED_G_OK && cu != NULL && ev.n > 0) {
        u = ed_g_mkcurve(s, cu);
        for (i = 0; i < ev.n; i++)
            if (ed_g_alive(s, ED_GE, ev.a[i]))
                ed_g_ecurve(s, ev.a[i], u);
    }
    ed_hv_free(&ev);
    if (faces != NULL)
        *faces = made;
    return rc;
}
