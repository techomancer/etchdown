/*
 * r_ogl.c - the model layer drawn by OpenGL (see r_ogl.h).
 *
 * The view: one matrix, the camera's projection times its view matrix,
 * maps the world to clip space, with y turned over so that the first
 * row OpenGL reads back is the top row of the view.  Depth grows away
 * from the eye: 2 nz / z in perspective (as r_pex.c), linear in
 * parallel.  Faces are pushed back a little (polygon offset) so that
 * their edges show on them.  Faces are culled and colored here (with
 * r_soft.c's colors); OpenGL transforms, clips, fills and tests depth.
 * Polygons with holes or not convex go through the GLU tessellator.
 */
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "render/r_ogl.h"

#ifndef ED_HAVE_OGL

VisualID ed_og_visual(Display *dpy, int scr)
{
    ED_UNUSED(dpy);
    ED_UNUSED(scr);
    return 0;
}

ed_ogl *ed_og_open(Display *dpy, Window win, Visual *vis, char *why,
                   size_t n)
{
    ED_UNUSED(dpy);
    ED_UNUSED(win);
    ED_UNUSED(vis);
    ed_strlcpy(why, "built without OpenGL", n);
    return NULL;
}

const char *ed_og_name(const ed_ogl *g)
{
    ED_UNUSED(g);
    return "";
}

int ed_og_soft(const ed_ogl *g)
{
    ED_UNUSED(g);
    return 1;
}

void ed_og_begin(ed_ogl *g, const ed_camera *c, int style)
{
    ED_UNUSED(g);
    ED_UNUSED(c);
    ED_UNUSED(style);
}

void ed_og_band(ed_ogl *g, int y0, int y1, unsigned long rgb)
{
    ED_UNUSED(g);
    ED_UNUSED(y0);
    ED_UNUSED(y1);
    ED_UNUSED(rgb);
}

void ed_og_faces(ed_ogl *g, const ed_pbatch *pb)
{
    ED_UNUSED(g);
    ED_UNUSED(pb);
}

void ed_og_polys(ed_ogl *g, const ed_pbatch *pb)
{
    ED_UNUSED(g);
    ED_UNUSED(pb);
}

int ed_og_lines(ed_ogl *g, const ed_lbatch *lb, int (*poll)(void *),
                void *arg)
{
    ED_UNUSED(g);
    ED_UNUSED(lb);
    ED_UNUSED(poll);
    ED_UNUSED(arg);
    return 1;
}

void ed_og_end(ed_ogl *g, XImage *img)
{
    ED_UNUSED(g);
    ED_UNUSED(img);
}

void ed_og_close(ed_ogl *g)
{
    ED_UNUSED(g);
}

#else /* ED_HAVE_OGL */

#include <GL/gl.h>
#include <GL/glu.h>
#include <GL/glx.h>
#include "render/r_soft.h"

/* the type gluTessCallback() takes: Mesa names it, HP's GLU 1.2 says
   GLvoid (*)() */
#ifdef GLAPIENTRYP
#define TESS_FN(f) ((_GLUfuncptr)(f))
#else
#define TESS_FN(f) ((void (*)())(f))
#endif

#define CHUNK  1024             /* edges between polls */
#define EXTRA  64               /* tessellator points made per polygon */

enum { IDLE, BEGUN, DRAWING };

/* a corner for the tessellator */
typedef struct {
    GLdouble p[3];
    GLfloat  c[3];
} tvert;

struct ed_ogl {
    Display         *dpy;
    Window           win;
    GLXContext       ctx;
    GLUtesselator   *tess;
    const ed_camera *cam;
    int              style;
    int              state;
    int              nfaces;    /* faces() calls this frame */
    int              among;     /* the eye is among the faces: no culling */
    int              soft;
    int              smooth;    /* the tessellated polygon has colors */
    tvert           *tv;        /* one polygon's corners */
    int              captv;
    tvert            ex[EXTRA]; /* ... and the points the tessellator adds */
    int              nex;
    unsigned char   *rb;        /* the view read back, RGBA */
    size_t           caprb;
    char             name[96];
};

static int og_err;

static int trap(Display *dpy, XErrorEvent *ev)
{
    ED_UNUSED(dpy);
    ED_UNUSED(ev);
    og_err = 1;
    return 0;
}

/* 1: OpenGL draws in vi with a back buffer and a depth buffer, as RGB */
static int usable(Display *dpy, XVisualInfo *vi, int *zbits)
{
    int v = 0;

    if (vi->class != TrueColor || vi->depth < 15)
        return 0;
    if (glXGetConfig(dpy, vi, GLX_USE_GL, &v) != 0 || !v)
        return 0;
    if (glXGetConfig(dpy, vi, GLX_RGBA, &v) != 0 || !v)
        return 0;
    if (glXGetConfig(dpy, vi, GLX_DOUBLEBUFFER, &v) != 0 || !v)
        return 0;
    if (glXGetConfig(dpy, vi, GLX_LEVEL, &v) != 0 || v != 0)
        return 0;
    if (glXGetConfig(dpy, vi, GLX_DEPTH_SIZE, zbits) != 0 || *zbits < 12)
        return 0;
    return 1;
}

VisualID ed_og_visual(Display *dpy, int scr)
{
    XVisualInfo tmpl, *vi;
    VisualID id = 0, def;
    int n = 0, i, eb, ev, z, bd = 0, bz = 0;

    if (!glXQueryExtension(dpy, &eb, &ev))
        return 0;
    tmpl.screen = scr;
    vi = XGetVisualInfo(dpy, VisualScreenMask, &tmpl, &n);
    if (vi == NULL)
        return 0;
    /* the default visual if it will do: no colormap of our own */
    def = XVisualIDFromVisual(DefaultVisual(dpy, scr));
    for (i = 0; i < n; i++)
        if (vi[i].visualid == def && usable(dpy, &vi[i], &z)) {
            XFree((char *)vi);
            return def;
        }
    for (i = 0; i < n; i++)
        if (usable(dpy, &vi[i], &z) &&
            (vi[i].depth > bd || (vi[i].depth == bd && z > bz))) {
            bd = vi[i].depth;
            bz = z;
            id = vi[i].visualid;
        }
    XFree((char *)vi);
    return id;
}

static const char *gls(GLenum what)
{
    const char *s = (const char *)glGetString(what);

    return s != NULL ? s : "";
}

/* the tessellator's calls */
static ed_ogl *tess_og;         /* the one tessellating */

static void t_vertex(void *d)
{
    tvert *v = (tvert *)d;

    if (tess_og->smooth)
        glColor3fv(v->c);
    glVertex3dv(v->p);
}

static void t_combine(GLdouble p[3], void *d[4], GLfloat w[4], void **out)
{
    ed_ogl *g = tess_og;
    tvert *v;
    int i, k;

    if (g->nex >= EXTRA) {
        *out = d[0];            /* out of room: a near point */
        return;
    }
    v = &g->ex[g->nex++];
    memcpy(v->p, p, sizeof v->p);
    for (k = 0; k < 3; k++) {
        v->c[k] = 0.0f;
        for (i = 0; i < 4; i++)
            if (d[i] != NULL)
                v->c[k] += w[i] * ((tvert *)d[i])->c[k];
    }
    *out = v;
}

static void t_error(GLenum e)
{
    ED_UNUSED(e);
}

static void free_og(ed_ogl *g)
{
    if (g->tess != NULL)
        gluDeleteTess(g->tess);
    if (g->ctx != NULL) {
        glXMakeCurrent(g->dpy, None, NULL);
        glXDestroyContext(g->dpy, g->ctx);
    }
    ed_free(g->tv);
    ed_free(g->rb);
    ed_free(g);
}

ed_ogl *ed_og_open(Display *dpy, Window win, Visual *vis, char *why,
                   size_t n)
{
    XVisualInfo tmpl, *vi;
    int (*old)(Display *, XErrorEvent *);
    int nv = 0, eb, ev, z;
    const char *r;
    ed_ogl *g;

    if (!glXQueryExtension(dpy, &eb, &ev)) {
        ed_strlcpy(why, "no GLX on the display", n);
        return NULL;
    }
    tmpl.visualid = XVisualIDFromVisual(vis);
    vi = XGetVisualInfo(dpy, VisualIDMask, &tmpl, &nv);
    if (vi == NULL || nv < 1 || !usable(dpy, vi, &z)) {
        if (vi != NULL)
            XFree((char *)vi);
        ed_strlcpy(why, "OpenGL does not draw in this visual", n);
        return NULL;
    }
    g = (ed_ogl *)ed_calloc(1, sizeof *g);
    g->dpy = dpy;
    g->win = win;
    XSync(dpy, False);
    og_err = 0;
    old = XSetErrorHandler(trap);
    g->ctx = glXCreateContext(dpy, vi, NULL, True);
    if (g->ctx == NULL || !glXMakeCurrent(dpy, win, g->ctx))
        og_err = 1;
    XSync(dpy, False);
    XSetErrorHandler(old);
    XFree((char *)vi);
    if (og_err) {
        free_og(g);
        ed_strlcpy(why, "OpenGL could not draw in the viewport", n);
        return NULL;
    }
    g->tess = gluNewTess();
    if (g->tess == NULL) {
        free_og(g);
        ed_strlcpy(why, "no GLU tessellator", n);
        return NULL;
    }
    gluTessCallback(g->tess, GLU_TESS_BEGIN, TESS_FN(glBegin));
    gluTessCallback(g->tess, GLU_TESS_VERTEX, TESS_FN(t_vertex));
    gluTessCallback(g->tess, GLU_TESS_END, TESS_FN(glEnd));
    gluTessCallback(g->tess, GLU_TESS_COMBINE, TESS_FN(t_combine));
    gluTessCallback(g->tess, GLU_TESS_ERROR, TESS_FN(t_error));
    gluTessProperty(g->tess, GLU_TESS_WINDING_RULE, GLU_TESS_WINDING_ODD);

    glDrawBuffer(GL_BACK);
    glReadBuffer(GL_BACK);
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
    glShadeModel(GL_SMOOTH);
    glDepthFunc(GL_LEQUAL);
    glPolygonOffset(1.0f, 2.0f);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);

    r = gls(GL_RENDERER);
    g->soft = strstr(r, "llvmpipe") != NULL ||
              strstr(r, "softpipe") != NULL ||
              strstr(r, "Software") != NULL ||
              strstr(r, "Mesa X11") != NULL;
    ed_snprintf(g->name, sizeof g->name, "OpenGL %.12s (%s %s)",
                gls(GL_VERSION), gls(GL_VENDOR), r);
    return g;
}

const char *ed_og_name(const ed_ogl *g)
{
    return g->name;
}

int ed_og_soft(const ed_ogl *g)
{
    return g->soft;
}

void ed_og_close(ed_ogl *g)
{
    if (g != NULL)
        free_og(g);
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

/* the world -> clip matrix for depths nz .. fz (perspective: nz ..
   infinity), as OpenGL loads it (by columns) */
static void set_view(ed_ogl *g, double nz, double fz)
{
    const ed_camera *c = g->cam;
    double p[4][4], m[16];
    int i, j, k;

    memset(p, 0, sizeof p);
    if (!c->ortho) {
        /* x, y as camera.c (y down); depth 1 - 2 nz / z: -1 at nz */
        p[0][0] = 2.0 * c->focal / c->w;
        p[1][1] = -2.0 * c->focal / c->h;
        p[2][2] = 1.0;
        p[2][3] = -2.0 * nz;
        p[3][2] = 1.0;
    } else {
        p[0][0] = 2.0 * c->scale / c->w;
        p[1][1] = -2.0 * c->scale / c->h;
        p[2][2] = 2.0 / (fz - nz);
        p[2][3] = -2.0 * nz / (fz - nz) - 1.0;
        p[3][3] = 1.0;
    }
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            m[4 * j + i] = 0.0;
            for (k = 0; k < 4; k++)
                m[4 * j + i] += p[i][k] * c->view.m[k][j];
        }
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixd(m);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

/* Start the 3D part, with a depth range that fits the first faces (pb,
   or NULL for none). */
static void start(ed_ogl *g, const ed_pbatch *pb)
{
    const ed_camera *c = g->cam;
    double z0 = 0.0, z1 = 0.0, nz, fz, r;
    int have = 0;

    if (pb != NULL) {
        have = zrange(c, pb->v, pb->nv, &z0, &z1, 0);
        have = zrange(c, pb->xv, pb->nxv, &z0, &z1, have);
    }
    g->among = 0;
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
        g->among = pb != NULL && pb->np > 0 && have &&
                   z0 < c->near_d * 1.001;
        nz = have ? 0.5 * z0 : c->near_d;
        if (nz < c->near_d)
            nz = c->near_d;
        fz = 0.0;
    }
    set_view(g, nz, fz);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    g->state = DRAWING;
}

void ed_og_begin(ed_ogl *g, const ed_camera *c, int style)
{
    g->cam = c;
    g->style = style;
    g->nfaces = 0;
    g->state = BEGUN;
    /* the sky and ground: rows of the view, the top one first */
    glViewport(0, 0, c->w, c->h);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, (double)c->w, 0.0, (double)c->h, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_POLYGON_STIPPLE);
    glDisable(GL_LINE_STIPPLE);
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
}

static void color(unsigned long rgb)
{
    glColor3ub((GLubyte)((rgb >> 16) & 0xFF), (GLubyte)((rgb >> 8) & 0xFF),
               (GLubyte)(rgb & 0xFF));
}

void ed_og_band(ed_ogl *g, int y0, int y1, unsigned long rgb)
{
    if (g->state != BEGUN || y1 <= y0)
        return;
    color(rgb);
    glRecti(0, y0, g->cam->w, y1);
}

/* ---- faces --------------------------------------------------------- */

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

static void rgbf(unsigned long rgb, GLfloat *c)
{
    c[0] = (GLfloat)((rgb >> 16) & 0xFF) / 255.0f;
    c[1] = (GLfloat)((rgb >> 8) & 0xFF) / 255.0f;
    c[2] = (GLfloat)(rgb & 0xFF) / 255.0f;
}

/* Draw polygon p (loops from k0, indices from off0): in the current
   color, or (smooth) with a color at each corner from the normals vn. */
static void send_poly(ed_ogl *g, const ed_pbatch *pb, int p, int k0,
                      int off0, const double *wp, int smooth,
                      const unsigned long *mr, int back, int cls)
{
    const ed_camera *c = g->cam;
    double n[3];
    const double *vn;
    tvert *t;
    int nl = pb->nloop[p], l, i, cnt, at, nidx = 0;

    for (l = 0; l < nl; l++)
        nidx += pb->llen[k0 + l];
    if (nidx > g->captv) {
        g->captv = nidx + nidx / 2 + 64;
        ed_free(g->tv);
        g->tv = (tvert *)ed_malloc((size_t)g->captv * sizeof *g->tv);
    }
    for (at = 0; at < nidx; at++) {
        t = &g->tv[at];
        t->p[0] = pb->v[pb->idx[off0 + at]].x;
        t->p[1] = pb->v[pb->idx[off0 + at]].y;
        t->p[2] = pb->v[pb->idx[off0 + at]].z;
        if (!smooth)
            continue;
        vn = pb->vn + 3 * (off0 + at);
        n[0] = vn[0] * c->right.x + vn[1] * c->right.y + vn[2] * c->right.z;
        n[1] = vn[0] * c->up.x + vn[1] * c->up.y + vn[2] * c->up.z;
        n[2] = vn[0] * c->fwd.x + vn[1] * c->fwd.y + vn[2] * c->fwd.z;
        rgbf(ed_sw_corner_rgb(n, back, cls, g->style, mr), t->c);
    }
    if (nl == 1 && convex(pb, pb->idx + off0, nidx, wp)) {
        glBegin(GL_POLYGON);
        for (at = 0; at < nidx; at++) {
            if (smooth)
                glColor3fv(g->tv[at].c);
            glVertex3dv(g->tv[at].p);
        }
        glEnd();
        return;
    }
    tess_og = g;
    g->smooth = smooth;
    g->nex = 0;
    gluTessNormal(g->tess, wp[0], wp[1], wp[2]);
    gluTessBeginPolygon(g->tess, NULL);
    for (l = 0, at = 0; l < nl; l++) {
        cnt = pb->llen[k0 + l];
        gluTessBeginContour(g->tess);
        for (i = 0; i < cnt; i++, at++)
            gluTessVertex(g->tess, g->tv[at].p, &g->tv[at]);
        gluTessEndContour(g->tess);
    }
    gluTessEndPolygon(g->tess);
}

/* polygon stipples, as r_soft.c's: dots at (0,0) and (2,2) of each
   4 x 4 cell (selected faces), and a checkerboard (see-through) */
static void stipple(int checker)
{
    GLubyte m[128];
    int r;

    for (r = 0; r < 32; r++)
        memset(m + 4 * r, checker ? ((r & 1) ? 0x55 : 0xAA)
                                  : (r & 3) == 0 ? 0x88
                                  : (r & 3) == 2 ? 0x22 : 0x00, 4);
    glPolygonStipple(m);
    glEnable(GL_POLYGON_STIPPLE);
}

/* the scale figure (a later faces() of the frame): see-through, every
   other pixel, in the first batch's depth range, no depth written */
static void more_faces(ed_ogl *g, const ed_pbatch *pb)
{
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0;

    stipple(1);
    glDepthMask(GL_FALSE);
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!plane_of(g->cam, pb, p, k0, off0, wp, pl))
            continue;
        color(g->style == ED_STYLE_HIDDEN || pb->rgb == NULL ? 0xFFFFFFUL
                                                             : pb->rgb[p]);
        send_poly(g, pb, p, k0, off0, wp, 0, NULL, 0, 0);
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_POLYGON_STIPPLE);
}

void ed_og_faces(ed_ogl *g, const ed_pbatch *pb)
{
    const ed_camera *c;
    const unsigned long *mr;
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0, back, cls, smooth;

    if (pb == NULL)
        return;
    if (g->state == BEGUN)
        start(g, pb);
    if (g->state != DRAWING)
        return;
    glEnable(GL_POLYGON_OFFSET_FILL);
    if (g->nfaces++ > 0) {
        more_faces(g, pb);
        glDisable(GL_POLYGON_OFFSET_FILL);
        return;
    }
    c = g->cam;
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!plane_of(c, pb, p, k0, off0, wp, pl))
            continue;
        back = c->ortho ? pl[2] > 0.0 : pl[3] > 0.0;
        cls = pb->cls != NULL ? pb->cls[p] : 0;
        if (!g->among && (cls & (back ? ED_FC_CULLB : ED_FC_CULLF)))
            continue;       /* the far side of a solid */
        mr = pb->mrgb != NULL ? pb->mrgb + 2 * p : NULL;
        smooth = (cls & ED_FC_SMOOTH) && pb->vn != NULL &&
                 (g->style == ED_STYLE_SHADED ||
                  g->style == ED_STYLE_MONO);
        if (!smooth)
            color(ed_sw_face_rgb(pl, back, cls, g->style, mr));
        send_poly(g, pb, p, k0, off0, wp, smooth, mr, back, cls);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
}

/* Selected faces: dots in their color, on the faces. */
void ed_og_polys(ed_ogl *g, const ed_pbatch *pb)
{
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0;

    if (pb == NULL || pb->np <= 0)
        return;
    if (g->state == BEGUN)
        start(g, NULL);
    if (g->state != DRAWING)
        return;
    stipple(0);
    color(ed_sw_rgb(pb->color));
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (plane_of(g->cam, pb, p, k0, off0, wp, pl))
            send_poly(g, pb, p, k0, off0, wp, 0, NULL, 0, 0);
    }
    glDisable(GL_POLYGON_STIPPLE);
}

/* ---- lines --------------------------------------------------------- */

int ed_og_lines(ed_ogl *g, const ed_lbatch *lb, int (*poll)(void *),
                void *arg)
{
    const ed_v3 *a, *b;
    int i, n, at;

    if (lb->ne <= 0)
        return 1;
    if (g->state == BEGUN)
        start(g, NULL);
    if (g->state != DRAWING)
        return 1;
    color(ed_sw_rgb(lb->color));
    if (lb->dash == ED_DASH_SOLID) {
        glDisable(GL_LINE_STIPPLE);
    } else {
        glLineStipple(1, (GLushort)(lb->dash == ED_DASH_DOT ? 0xAAAA
                                                            : 0xF0F0));
        glEnable(GL_LINE_STIPPLE);
    }
    glLineWidth(lb->width > 1 ? (GLfloat)lb->width : 1.0f);
    for (at = 0; at < lb->ne; at += n) {
        n = lb->ne - at < CHUNK ? lb->ne - at : CHUNK;
        glBegin(GL_LINES);
        for (i = 0; i < n; i++) {
            a = &lb->v[lb->e[2 * (at + i)]];
            b = &lb->v[lb->e[2 * (at + i) + 1]];
            glVertex3d(a->x, a->y, a->z);
            glVertex3d(b->x, b->y, b->z);
        }
        glEnd();
        if (poll != NULL && poll(arg)) {
            glDisable(GL_LINE_STIPPLE);
            return 0;
        }
    }
    glDisable(GL_LINE_STIPPLE);
    return 1;
}

/* ---- the picture --------------------------------------------------- */

static int low_bit(unsigned long m, int *bits)
{
    int s = 0;

    *bits = 0;
    if (m == 0)
        return 0;
    while (!(m & 1UL)) {
        m >>= 1;
        s++;
    }
    while (m & 1UL) {
        m >>= 1;
        (*bits)++;
    }
    return s;
}

/* 1: img's pixels are 0 R G B in memory (32 bits, 8 a color, the high
   byte first): OpenGL's R G B A bytes, one byte on, are its pixels */
static int rgb_order(const XImage *img)
{
    return img->bits_per_pixel == 32 && img->byte_order == MSBFirst &&
           img->red_mask == 0xFF0000UL && img->green_mask == 0xFF00UL &&
           img->blue_mask == 0xFFUL && img->bytes_per_line % 4 == 0;
}

/* Read w x h straight into img (rgb_order).  Each pixel's alpha lands
   in the unused high byte of the next one, which X ignores.  The last
   pixel goes apart, so that its alpha does not go past the image.
   (Asking for alpha 0 with glPixelTransfer costs 7 times the time on
   HP's.) */
static void read_direct(XImage *img, int w, int h)
{
    char *last = img->data + (long)(h - 1) * img->bytes_per_line;
    unsigned char px[4];

    glPixelStorei(GL_PACK_ROW_LENGTH, img->bytes_per_line / 4);
    if (h > 1)
        glReadPixels(0, 0, w, h - 1, GL_RGBA, GL_UNSIGNED_BYTE,
                     img->data + 1);
    if (w > 1)
        glReadPixels(0, h - 1, w - 1, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                     last + 1);
    glReadPixels(w - 1, h - 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    memcpy(last + 4 * (w - 1) + 1, px, 3);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    img->data[0] = 0;
}

void ed_og_end(ed_ogl *g, XImage *img)
{
    const unsigned char *s;
    unsigned long pix;
    size_t need;
    int w, h, x, y, rs, gs, bs, rn, gn, bn, bpp;
    char *row;

    if (g->state == IDLE)
        return;
    g->state = IDLE;
    w = g->cam->w < img->width ? g->cam->w : img->width;
    h = g->cam->h < img->height ? g->cam->h : img->height;
    if (w <= 0 || h <= 0)
        return;
    if (rgb_order(img)) {
        read_direct(img, w, h);
        return;
    }
    need = (size_t)w * (size_t)h * 4;
    if (need > g->caprb) {
        ed_free(g->rb);
        g->rb = (unsigned char *)ed_malloc(need);
        g->caprb = need;
    }
    glFinish();
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, g->rb);
    rs = low_bit(img->red_mask, &rn);
    gs = low_bit(img->green_mask, &gn);
    bs = low_bit(img->blue_mask, &bn);
    bpp = img->bits_per_pixel;
    /* row 0 read back is the top row: set_view() turned y over */
    for (y = 0; y < h; y++) {
        s = g->rb + (size_t)y * (size_t)w * 4;
        row = img->data + (long)y * img->bytes_per_line;
        for (x = 0; x < w; x++, s += 4) {
            pix = ((unsigned long)(s[0] >> (8 - rn)) << rs) |
                  ((unsigned long)(s[1] >> (8 - gn)) << gs) |
                  ((unsigned long)(s[2] >> (8 - bn)) << bs);
            /* r_xwire.c keeps the image in the host's byte order */
            if (bpp == 32)
                ((ed_u32 *)row)[x] = (ed_u32)pix;
            else if (bpp == 16)
                ((ed_u16 *)row)[x] = (ed_u16)pix;
            else
                XPutPixel(img, x, y, pix);
        }
    }
}

#endif /* ED_HAVE_OGL */
