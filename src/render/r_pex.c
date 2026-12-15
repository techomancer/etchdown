/*
 * r_pex.c - the model layer drawn by PEX 5.1 (see r_pex.h).
 *
 * The view: PEX's orientation matrix is the camera's view matrix, and
 * its mapping matrix makes the same projection as camera.c, into an NPC
 * box as wide as 1 and as high as h / w.  Depth in NPC grows toward the
 * eye.  View 1 draws the faces; view 2 is the same a little nearer to
 * the eye (BIAS), for lines and hatching, so that a face's own edges
 * show on it.  Faces are culled and colored here (r_soft.c's colors);
 * PEX transforms, clips, fills and tests depth.
 */
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "render/r_pex.h"

#ifndef ED_HAVE_PEX

VisualID ed_px_visual(Display *dpy, int scr, int mindepth)
{
    ED_UNUSED(dpy);
    ED_UNUSED(scr);
    ED_UNUSED(mindepth);
    return 0;
}

ed_pex *ed_px_open(Display *dpy, Window win, Visual *vis, char *why,
                   size_t n)
{
    ED_UNUSED(dpy);
    ED_UNUSED(win);
    ED_UNUSED(vis);
    ed_strlcpy(why, "built without PEX", n);
    return NULL;
}

const char *ed_px_name(const ed_pex *p)
{
    ED_UNUSED(p);
    return "";
}

Drawable ed_px_target(const ed_pex *p)
{
    ED_UNUSED(p);
    return None;
}

void ed_px_begin(ed_pex *p, const ed_camera *c, int style)
{
    ED_UNUSED(p);
    ED_UNUSED(c);
    ED_UNUSED(style);
}

void ed_px_faces(ed_pex *p, const ed_pbatch *pb)
{
    ED_UNUSED(p);
    ED_UNUSED(pb);
}

void ed_px_polys(ed_pex *p, const ed_pbatch *pb)
{
    ED_UNUSED(p);
    ED_UNUSED(pb);
}

int ed_px_lines(ed_pex *p, const ed_lbatch *lb, int (*poll)(void *),
                void *arg)
{
    ED_UNUSED(p);
    ED_UNUSED(lb);
    ED_UNUSED(poll);
    ED_UNUSED(arg);
    return 1;
}

void ed_px_end(ed_pex *p)
{
    ED_UNUSED(p);
}

void ed_px_show(ed_pex *p)
{
    ED_UNUSED(p);
}

void ed_px_close(ed_pex *p)
{
    ED_UNUSED(p);
}

#else /* ED_HAVE_PEX */

#include <X11/Xutil.h>
#include <X11/PEX5/PEXlib.h>
#include <X11/extensions/multibuf.h>
#include "render/r_soft.h"

#define CHUNK 1024              /* edges per PEX request (and poll) */
#define BIAS  0.005             /* lines and hatching: this much nearer */

enum { IDLE, BEGUN, DRAWING };

struct ed_pex {
    Display         *dpy;
    Window           win;
    Multibuffer      mb[2];     /* [back] is hidden: we draw there */
    int              back;
    PEXRenderer      rdr;
    PEXLookupTable   views;
    int              hatch;     /* a hatch style; 0: none */
    int              transp;    /* the server draws see-through faces */
    int              w, h;      /* the renderer's NPC box is for */
    const ed_camera *cam;
    int              style;
    int              state;
    int              nfaces;    /* faces() calls this frame */
    int              among;     /* the eye is among the faces: no culling */
    PEXCoord        *pt;        /* points of one polygon or edge chunk */
    int              cappt;
    PEXVertexRGB    *vc;        /* ... with colors (smooth faces) */
    int              capvc;
    PEXListOfVertex *lv;        /* its loops or edges */
    int              caplv;
    char             name[80];
};

static Display          *init_dpy;
static PEXExtensionInfo *init_info;
static int               px_err;

static int trap(Display *dpy, XErrorEvent *ev)
{
    ED_UNUSED(dpy);
    ED_UNUSED(ev);
    px_err = 1;
    return 0;
}

/* PEX and MBX on dpy: PEX's description, or NULL */
static PEXExtensionInfo *pex_init(Display *dpy)
{
    PEXExtensionInfo *info = NULL;
    char err[256];
    int op, ev, er;

    if (dpy == init_dpy)
        return init_info;
    if (!XQueryExtension(dpy, "X3D-PEX", &op, &ev, &er) ||
        !XmbufQueryExtension(dpy, &ev, &er))
        return NULL;
    if (PEXInitialize(dpy, &info, (int)sizeof err, err) != 0)
        return NULL;
    init_dpy = dpy;
    init_info = info;
    return info;
}

/* the class and depth of visual id; 0: not on the display */
static int vis_class(Display *dpy, VisualID id, int *depth)
{
    XVisualInfo tmpl, *vi;
    int n = 0, cls;

    tmpl.visualid = id;
    vi = XGetVisualInfo(dpy, VisualIDMask, &tmpl, &n);
    if (vi == NULL || n < 1)
        return 0;
    cls = vi->class;
    *depth = vi->depth;
    XFree((char *)vi);
    return cls;
}

VisualID ed_px_visual(Display *dpy, int scr, int mindepth)
{
    PEXRenderingTarget *t = NULL;
    unsigned long n = 0, i;
    VisualID id = 0, vid;
    int cls, depth, best = mindepth - 1;

    cls = vis_class(dpy, XVisualIDFromVisual(DefaultVisual(dpy, scr)),
                    &depth);
    if (cls == TrueColor || cls == DirectColor || pex_init(dpy) == NULL)
        return 0;
    if (!PEXMatchRenderingTargets(dpy, RootWindow(dpy, scr), 0,
                                  PEXBufferDrawable, NULL, 64, &n, &t))
        return 0;
    for (i = 0; i < n; i++) {
        vid = XVisualIDFromVisual(t[i].visual);
        if (vis_class(dpy, vid, &depth) == TrueColor && depth > best) {
            best = depth;
            id = vid;
        }
    }
    if (t != NULL)
        XFree((char *)t);
    return id;
}

/* 1: PEX draws see-through faces here (HP's: a screen door, as
   r_soft.c's checkerboard) */
static int find_transp(Display *dpy, Drawable d)
{
    unsigned short id = PEXIDTransparencySupported;
    PEXImpDepConstant *v = NULL;
    int t = 0;

    if (!PEXGetImpDepConstants(dpy, d, 1, &id, &v))
        return 0;
    if (v != NULL) {
        t = v[0].integer != 0;
        XFree((char *)v);
    }
    return t;
}

/* the first hatch style PEX has here; 0: none */
static int find_hatch(Display *dpy, Drawable d)
{
    int et = PEXETHatchStyle, h = 0;
    unsigned long *cnt = NULL;
    PEXEnumTypeDesc *info = NULL;

    if (!PEXGetEnumTypeInfo(dpy, d, 1, &et, PEXETIndex, &cnt, &info))
        return 0;
    if (cnt != NULL && cnt[0] > 0 && info != NULL)
        h = info[0].index;
    PEXFreeEnumInfo(1, cnt, info);
    return h;
}

static void free_px(ed_pex *p)
{
    if (p->rdr != 0)
        PEXFreeRenderer(p->dpy, p->rdr);
    if (p->views != 0)
        PEXFreeLookupTable(p->dpy, p->views);
    if (p->mb[0] != 0)
        XmbufDestroyBuffers(p->dpy, p->win);
    ed_free(p->pt);
    ed_free(p->vc);
    ed_free(p->lv);
    ed_free(p);
}

ed_pex *ed_px_open(Display *dpy, Window win, Visual *vis, char *why,
                   size_t n)
{
    PEXExtensionInfo *info = pex_init(dpy);
    PEXRenderingTarget *t = NULL;
    PEXRendererAttributes ra;
    unsigned long nt = 0;
    int (*old)(Display *, XErrorEvent *);
    int depth = 0;
    ed_pex *p;

    if (info == NULL) {
        ed_strlcpy(why, "no PEX or no MBX on the display", n);
        return NULL;
    }
    if (vis_class(dpy, XVisualIDFromVisual(vis), &depth) != TrueColor) {
        ed_strlcpy(why, "the viewport is not TrueColor", n);
        return NULL;
    }
    if (!PEXMatchRenderingTargets(dpy, win, depth, PEXBufferDrawable, vis,
                                  1, &nt, &t) || nt < 1) {
        if (t != NULL)
            XFree((char *)t);
        ed_strlcpy(why, "PEX does not draw in this visual", n);
        return NULL;
    }
    XFree((char *)t);

    p = (ed_pex *)ed_calloc(1, sizeof *p);
    p->dpy = dpy;
    p->win = win;
    p->back = 1;
    XSync(dpy, False);
    px_err = 0;
    old = XSetErrorHandler(trap);
    if (XmbufCreateBuffers(dpy, win, 2, MultibufferUpdateActionUndefined,
                           MultibufferUpdateHintFrequent, p->mb) < 2)
        px_err = 1;
    if (!px_err) {
        p->views = PEXCreateLookupTable(dpy, win, PEXLUTView);
        memset(&ra, 0, sizeof ra);
        ra.view_table = p->views;
        ra.hlhsr_mode = PEXHLHSRZBuffer;
        ra.clear_image = False;         /* the sky is drawn first */
        ra.clear_z = True;
        p->rdr = PEXCreateRenderer(dpy, p->mb[1], PEXRAViewTable |
                                   PEXRAHLHSRMode | PEXRAClearImage |
                                   PEXRAClearZ, &ra);
        XSync(dpy, False);
    }
    if (!px_err) {
        p->hatch = find_hatch(dpy, p->mb[1]);
        p->transp = find_transp(dpy, p->mb[1]);
    }
    XSync(dpy, False);
    XSetErrorHandler(old);
    if (px_err) {
        free_px(p);
        ed_strlcpy(why, "PEX could not draw in the viewport", n);
        return NULL;
    }
    ed_snprintf(p->name, sizeof p->name, "PEX %d.%d (%s)",
                (int)info->major_version, (int)info->minor_version,
                info->vendor_name != NULL ? info->vendor_name : "");
    return p;
}

const char *ed_px_name(const ed_pex *p)
{
    return p->name;
}

Drawable ed_px_target(const ed_pex *p)
{
    return p->mb[p->back];
}

void ed_px_close(ed_pex *p)
{
    if (p == NULL)
        return;
    if (p->state == DRAWING)
        PEXEndRendering(p->dpy, p->rdr, False);
    free_px(p);
}

/* ---- the view ------------------------------------------------------ */

static double dot3(const double *a, ed_v3 b)
{
    return a[0] * b.x + a[1] * b.y + a[2] * b.z;
}

static double depth_of(const ed_camera *c, ed_v3 v)
{
    return c->fwd.x * (v.x - c->eye.x) + c->fwd.y * (v.y - c->eye.y) +
           c->fwd.z * (v.z - c->eye.z);
}

/* the depths of the points in front of the eye: 0 if there are none */
static int zrange(const ed_camera *c, const ed_v3 *v, int n, double *z0,
                  double *z1, int have)
{
    double z;
    int i;

    for (i = 0; i < n; i++) {
        z = depth_of(c, v[i]);
        if (!c->ortho && z < c->near_d)
            continue;
        if (!have || z < *z0)
            *z0 = z;
        if (!have || z > *z1)
            *z1 = z;
        have = 1;
    }
    return have;
}

/* the renderer's NPC box: the view's shape */
static void set_size(ed_pex *p, int w, int h)
{
    PEXRendererAttributes ra;

    if (w == p->w && h == p->h)
        return;
    p->w = w;
    p->h = h;
    memset(&ra, 0, sizeof ra);
    ra.npc_subvolume.max.x = 1.0;
    ra.npc_subvolume.max.y = (float)h / (float)w;
    ra.npc_subvolume.max.z = 1.0;
    PEXChangeRenderer(p->dpy, p->rdr, PEXRANPCSubVolume, &ra);
}

/* views 1 (faces) and 2 (lines), for depths nz .. fz (perspective:
   nz .. infinity) */
static void set_views(ed_pex *p, double nz, double fz)
{
    const ed_camera *c = p->cam;
    PEXViewEntry ve[2];
    double s, k, a = (double)c->h / c->w;
    int i, j, v;

    for (v = 0; v < 2; v++) {
        memset(&ve[v], 0, sizeof ve[v]);
        ve[v].clip_flags = PEXClippingAll;
        ve[v].clip_limits.max.x = 1.0;
        ve[v].clip_limits.max.y = (float)a;
        ve[v].clip_limits.max.z = 1.0;
        for (i = 0; i < 4; i++)
            for (j = 0; j < 4; j++)
                ve[v].orientation[i][j] = (float)c->view.m[i][j];
        if (!c->ortho) {
            /* x, y as camera.c; depth nz / z: 1 at nz, toward 0 far */
            s = c->focal / c->w;
            ve[v].mapping[0][0] = (float)s;
            ve[v].mapping[0][2] = 0.5f;
            ve[v].mapping[1][1] = (float)s;
            ve[v].mapping[1][2] = (float)(0.5 * a);
            ve[v].mapping[2][3] = (float)(nz * (v ? 1.0 + BIAS : 1.0));
            ve[v].mapping[3][2] = 1.0f;
        } else {
            s = c->scale / c->w;
            k = 1.0 / (fz - nz);
            ve[v].mapping[0][0] = (float)s;
            ve[v].mapping[0][3] = 0.5f;
            ve[v].mapping[1][1] = (float)s;
            ve[v].mapping[1][3] = (float)(0.5 * a);
            ve[v].mapping[2][2] = (float)-k;
            ve[v].mapping[2][3] = (float)(fz * k + (v ? BIAS : 0.0));
            ve[v].mapping[3][3] = 1.0f;
        }
    }
    PEXSetTableEntries(p->dpy, p->views, 1, 2, PEXLUTView, (PEXPointer)ve);
}

/* Start drawing, with a depth range that fits the first faces (pb, or
   NULL for none). */
static void start(ed_pex *p, const ed_pbatch *pb)
{
    const ed_camera *c = p->cam;
    double z0 = 0.0, z1 = 0.0, nz, fz, r;
    int have = 0;

    if (pb != NULL) {
        have = zrange(c, pb->v, pb->nv, &z0, &z1, 0);
        have = zrange(c, pb->xv, pb->nxv, &z0, &z1, have);
    }
    p->among = 0;
    if (c->ortho) {
        if (!have) {
            z0 = c->dist * 0.5;
            z1 = c->dist * 1.5;
        }
        /* lines (the axes) may reach far beyond the faces */
        r = z1 - z0 + 1000.0;
        nz = z0 - 10.0 * r;
        fz = z1 + 10.0 * r;
    } else {
        p->among = pb != NULL && pb->np > 0 && have &&
                   z0 < c->near_d * 1.001;
        nz = have ? 0.5 * z0 : c->near_d;
        if (nz < c->near_d)
            nz = c->near_d;
        fz = 0.0;
    }
    set_size(p, c->w, c->h);
    set_views(p, nz, fz);
    PEXBeginRendering(p->dpy, p->mb[p->back], p->rdr);
    PEXSetViewIndex(p->dpy, p->rdr, PEXOCRender, 1);
    PEXSetInteriorStyle(p->dpy, p->rdr, PEXOCRender, PEXInteriorStyleSolid);
    PEXSetReflectionModel(p->dpy, p->rdr, PEXOCRender,
                          PEXReflectionNone);
    PEXSetSurfaceInterpMethod(p->dpy, p->rdr, PEXOCRender,
                              PEXSurfaceInterpColor);
    p->state = DRAWING;
}

void ed_px_begin(ed_pex *p, const ed_camera *c, int style)
{
    if (p->state == DRAWING)
        PEXEndRendering(p->dpy, p->rdr, False);
    p->cam = c;
    p->style = style;
    p->nfaces = 0;
    p->state = BEGUN;
}

void ed_px_end(ed_pex *p)
{
    if (p->state == DRAWING)
        PEXEndRendering(p->dpy, p->rdr, True);
    p->state = IDLE;
}

void ed_px_show(ed_pex *p)
{
    XmbufDisplayBuffers(p->dpy, 1, &p->mb[p->back], 0, 0);
    p->back = 1 - p->back;
}

/* ---- faces --------------------------------------------------------- */

static void rgbf(unsigned long rgb, PEXColorRGB *out)
{
    out->red = (float)((rgb >> 16) & 0xFF) / 255.0f;
    out->green = (float)((rgb >> 8) & 0xFF) / 255.0f;
    out->blue = (float)(rgb & 0xFF) / 255.0f;
}

static void grow(ed_pex *p, int npt, int nlv, int color)
{
    if (color && npt > p->capvc) {
        p->capvc = npt + npt / 2 + 64;
        ed_free(p->vc);
        p->vc = (PEXVertexRGB *)ed_malloc((size_t)p->capvc *
                                          sizeof *p->vc);
    } else if (!color && npt > p->cappt) {
        p->cappt = npt + npt / 2 + 64;
        ed_free(p->pt);
        p->pt = (PEXCoord *)ed_malloc((size_t)p->cappt * sizeof *p->pt);
    }
    if (nlv > p->caplv) {
        p->caplv = nlv + nlv / 2 + 16;
        ed_free(p->lv);
        p->lv = (PEXListOfVertex *)ed_malloc((size_t)p->caplv *
                                             sizeof *p->lv);
    }
}

static void pexpt(PEXCoord *o, ed_v3 v)
{
    o->x = (float)v.x;
    o->y = (float)v.y;
    o->z = (float)v.z;
}

/* Polygon p (its first loop k0, its first index off0): its plane in the
   world (wp) and in view space (pl, as r_soft.c has it).  0: no area. */
static int plane_of(const ed_camera *c, const ed_pbatch *pb, int p,
                    int k0, int off0, double wp[4], double pl[4])
{
    const int *idx = pb->idx + off0;
    int i, n = pb->llen[k0];
    const ed_v3 *a, *b;
    double len;

    if (pb->pl != NULL) {
        memcpy(wp, pb->pl + 4 * p, 4 * sizeof *wp);
    } else {
        wp[0] = wp[1] = wp[2] = 0.0;
        for (i = 0; i < n; i++) {
            a = &pb->v[idx[i]];
            b = &pb->v[idx[(i + 1) % n]];
            wp[0] += (a->y - b->y) * (a->z + b->z);
            wp[1] += (a->z - b->z) * (a->x + b->x);
            wp[2] += (a->x - b->x) * (a->y + b->y);
        }
        len = sqrt(wp[0] * wp[0] + wp[1] * wp[1] + wp[2] * wp[2]);
        if (len <= 0.0)
            return 0;
        for (i = 0; i < 3; i++)
            wp[i] /= len;
        wp[3] = dot3(wp, pb->v[idx[0]]);
    }
    pl[0] = dot3(wp, c->right);
    pl[1] = dot3(wp, c->up);
    pl[2] = dot3(wp, c->fwd);
    pl[3] = wp[3] - dot3(wp, c->eye);
    return 1;
}

static double comp(const ed_v3 *v, int k)
{
    return k == 0 ? v->x : k == 1 ? v->y : v->z;
}

/* 1: the single loop idx[0..n-1] with normal wp is convex */
static int convex(const ed_pbatch *pb, const int *idx, int n,
                  const double *wp)
{
    const ed_v3 *a, *b, *d;
    double cr;
    int i, u = 0, v = 1, sign = 0;

    if (n <= 3)
        return 1;
    /* in the plane of the two axes the normal is least along */
    if (fabs(wp[0]) >= fabs(wp[1]) && fabs(wp[0]) >= fabs(wp[2])) {
        u = 1;
        v = 2;
    } else if (fabs(wp[1]) >= fabs(wp[2])) {
        u = 2;
        v = 0;
    }
    for (i = 0; i < n; i++) {
        a = &pb->v[idx[i]];
        b = &pb->v[idx[(i + 1) % n]];
        d = &pb->v[idx[(i + 2) % n]];
        cr = (comp(b, u) - comp(a, u)) * (comp(d, v) - comp(b, v)) -
             (comp(b, v) - comp(a, v)) * (comp(d, u) - comp(b, u));
        if (cr > 0.0) {
            if (sign < 0)
                return 0;
            sign = 1;
        } else if (cr < 0.0) {
            if (sign > 0)
                return 0;
            sign = -1;
        }
    }
    return 1;
}

/* Send polygon p (loops from k0, indices from off0): with facet color
   fc, or (fc NULL) a color at each corner from the normals vn, or
   (both NULL) the current surface color. */
static void send_poly(ed_pex *px, const ed_pbatch *pb, int p, int k0,
                      int off0, const double *wp, PEXFacetData *fc,
                      int smooth, const unsigned long *mr, int back,
                      int cls)
{
    const ed_camera *c = px->cam;
    PEXFacetData none;
    double n[3];
    const double *vn;
    int nl = pb->nloop[p], l, i, cnt, at = 0, nidx = 0, shape;

    for (l = 0; l < nl; l++)
        nidx += pb->llen[k0 + l];
    grow(px, nidx, nl, smooth);
    for (l = 0; l < nl; l++) {
        cnt = pb->llen[k0 + l];
        px->lv[l].count = (unsigned long)cnt;
        if (smooth)
            px->lv[l].vertices.rgb = px->vc + at;
        else
            px->lv[l].vertices.no_data = px->pt + at;
        for (i = 0; i < cnt; i++, at++) {
            if (!smooth) {
                pexpt(&px->pt[at], pb->v[pb->idx[off0 + at]]);
                continue;
            }
            pexpt(&px->vc[at].point, pb->v[pb->idx[off0 + at]]);
            vn = pb->vn + 3 * (off0 + at);
            n[0] = vn[0] * c->right.x + vn[1] * c->right.y +
                   vn[2] * c->right.z;
            n[1] = vn[0] * c->up.x + vn[1] * c->up.y + vn[2] * c->up.z;
            n[2] = vn[0] * c->fwd.x + vn[1] * c->fwd.y + vn[2] * c->fwd.z;
            rgbf(ed_sw_corner_rgb(n, back, cls, px->style, mr),
                 &px->vc[at].rgb);
        }
    }
    shape = nl == 1 && convex(pb, pb->idx + off0, nidx, wp)
            ? PEXShapeConvex : PEXShapeNonConvex;
    memset(&none, 0, sizeof none);
    PEXFillAreaSetWithData(px->dpy, px->rdr, PEXOCRender, shape, True,
                           nl > 1 ? PEXContourNested : PEXContourDisjoint,
                           fc != NULL ? PEXGAColor : PEXGANone,
                           smooth ? PEXGAColor : PEXGANone,
                           PEXColorTypeRGB, (unsigned int)nl,
                           fc != NULL ? fc : &none, px->lv);
}

/* see-through faces from here on: 0.5 of the light passes, or none */
static void see_through(ed_pex *px, double t)
{
    PEXReflectionAttributes ra;

    memset(&ra, 0, sizeof ra);
    ra.ambient = ra.diffuse = 1.0f;
    ra.transmission = (float)t;
    ra.specular_color.type = PEXColorTypeRGB;
    PEXSetReflectionAttributes(px->dpy, px->rdr, PEXOCRender, &ra);
}

/* the scale figure (a later faces() of the frame): see-through, else
   hatched; each polygon in its own color, so the model shows through */
static void more_faces(ed_pex *px, const ed_pbatch *pb)
{
    PEXFacetData fc;
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0;

    if (px->transp) {
        see_through(px, 0.5);
    } else if (px->hatch != 0) {
        PEXSetInteriorStyle(px->dpy, px->rdr, PEXOCRender,
                            PEXInteriorStyleHatch);
        PEXSetInteriorStyleIndex(px->dpy, px->rdr, PEXOCRender,
                                 px->hatch);
    } else {
        return;
    }
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!plane_of(px->cam, pb, p, k0, off0, wp, pl))
            continue;
        rgbf(px->style == ED_STYLE_HIDDEN || pb->rgb == NULL ? 0xFFFFFFUL
                                                             : pb->rgb[p],
             &fc.rgb);
        send_poly(px, pb, p, k0, off0, wp, &fc, 0, NULL, 0, 0);
    }
    if (px->transp)
        see_through(px, 0.0);
    else
        PEXSetInteriorStyle(px->dpy, px->rdr, PEXOCRender,
                            PEXInteriorStyleSolid);
}

void ed_px_faces(ed_pex *px, const ed_pbatch *pb)
{
    const ed_camera *c;
    const unsigned long *mr;
    PEXFacetData fc;
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0, back, cls, smooth;

    if (pb == NULL)
        return;
    if (px->state == BEGUN)
        start(px, pb);
    if (px->state != DRAWING)
        return;
    if (px->nfaces++ > 0) {
        more_faces(px, pb);
        return;
    }
    c = px->cam;
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!plane_of(c, pb, p, k0, off0, wp, pl))
            continue;
        back = c->ortho ? pl[2] > 0.0 : pl[3] > 0.0;
        cls = pb->cls != NULL ? pb->cls[p] : 0;
        if (!px->among && (cls & (back ? ED_FC_CULLB : ED_FC_CULLF)))
            continue;       /* the far side of a solid */
        mr = pb->mrgb != NULL ? pb->mrgb + 2 * p : NULL;
        smooth = (cls & ED_FC_SMOOTH) && pb->vn != NULL &&
                 (px->style == ED_STYLE_SHADED ||
                  px->style == ED_STYLE_MONO);
        if (!smooth)
            rgbf(ed_sw_face_rgb(pl, back, cls, px->style, mr), &fc.rgb);
        send_poly(px, pb, p, k0, off0, wp, smooth ? NULL : &fc, smooth,
                  mr, back, cls);
    }
}

/* Selected faces: hatched in their color, on the faces. */
void ed_px_polys(ed_pex *px, const ed_pbatch *pb)
{
    PEXColor col;
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0;

    if (pb == NULL || pb->np <= 0 || px->hatch == 0)
        return;
    if (px->state == BEGUN)
        start(px, NULL);
    if (px->state != DRAWING)
        return;
    PEXSetViewIndex(px->dpy, px->rdr, PEXOCRender, 2);
    PEXSetInteriorStyle(px->dpy, px->rdr, PEXOCRender,
                        PEXInteriorStyleHatch);
    PEXSetInteriorStyleIndex(px->dpy, px->rdr, PEXOCRender, px->hatch);
    rgbf(ed_sw_rgb(pb->color), &col.rgb);
    PEXSetSurfaceColor(px->dpy, px->rdr, PEXOCRender, PEXColorTypeRGB,
                       &col);
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (plane_of(px->cam, pb, p, k0, off0, wp, pl))
            send_poly(px, pb, p, k0, off0, wp, NULL, 0, NULL, 0, 0);
    }
    PEXSetInteriorStyle(px->dpy, px->rdr, PEXOCRender,
                        PEXInteriorStyleSolid);
    PEXSetViewIndex(px->dpy, px->rdr, PEXOCRender, 1);
}

/* ---- lines --------------------------------------------------------- */

int ed_px_lines(ed_pex *px, const ed_lbatch *lb, int (*poll)(void *),
                void *arg)
{
    PEXColor col;
    int i, n, at, type;

    if (lb->ne <= 0)
        return 1;
    if (px->state == BEGUN)
        start(px, NULL);
    if (px->state != DRAWING)
        return 1;
    PEXSetViewIndex(px->dpy, px->rdr, PEXOCRender, 2);
    rgbf(ed_sw_rgb(lb->color), &col.rgb);
    PEXSetLineColor(px->dpy, px->rdr, PEXOCRender, PEXColorTypeRGB, &col);
    type = lb->dash == ED_DASH_DOT ? PEXLineTypeDotted
           : lb->dash == ED_DASH_SOLID ? PEXLineTypeSolid
           : PEXLineTypeDashed;
    PEXSetLineType(px->dpy, px->rdr, PEXOCRender, type);
    PEXSetLineWidth(px->dpy, px->rdr, PEXOCRender,
                    lb->width > 1 ? (double)lb->width : 1.0);
    for (at = 0; at < lb->ne; at += n) {
        n = lb->ne - at < CHUNK ? lb->ne - at : CHUNK;
        grow(px, 2 * n, n, 0);
        for (i = 0; i < n; i++) {
            pexpt(&px->pt[2 * i], lb->v[lb->e[2 * (at + i)]]);
            pexpt(&px->pt[2 * i + 1], lb->v[lb->e[2 * (at + i) + 1]]);
            px->lv[i].count = 2;
            px->lv[i].vertices.no_data = px->pt + 2 * i;
        }
        PEXPolylineSetWithData(px->dpy, px->rdr, PEXOCRender, PEXGANone,
                               PEXColorTypeRGB, (unsigned int)n, px->lv);
        if (poll != NULL && poll(arg))
            return 0;
    }
    PEXSetViewIndex(px->dpy, px->rdr, PEXOCRender, 1);
    return 1;
}

#endif /* ED_HAVE_PEX */
