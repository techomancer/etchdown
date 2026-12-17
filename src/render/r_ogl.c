/*
 * r_ogl.c - the model layer drawn by OpenGL (see r_ogl.h).
 *
 * The view: the camera's view and projection (glview.c, ed_gv_split)
 * map the world to clip space, with y turned over so that the first
 * row OpenGL reads back is the top row of the view (not when the
 * frames are shown: g->swap).  Faces
 * are pushed back a little (polygon offset; OpenGL 1.0 has none: the
 * faces get the far part of the depth range) so that their edges show
 * on them.  Faces are culled and colored here (with r_soft.c's colors);
 * OpenGL transforms, clips, fills and tests depth.  Polygons with holes
 * or not convex go through the GLU tessellator.  Built with
 * ED_HAVE_OGL; with ED_HAVE_IGL r_igl.c has these calls (IRIS GL).
 *
 * Display lists: a batch with a key (the model's faces and edges) goes
 * into a list the second frame it comes unchanged, and later frames
 * only call the list.  The list holds each side of a face that may
 * show, turned to that side; OpenGL culls the sides turned away and
 * lights the faces (as r_soft.c lights them: the light moves with the
 * eye), so one list draws every view.  With the eye among the faces
 * the culled sides must show: no list then.
 */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "render/r_ogl.h"

#if !defined(ED_HAVE_OGL) && !defined(ED_HAVE_IGL)

VisualID ed_og_visual(Display *dpy, int scr, int hard)
{
    ED_UNUSED(dpy);
    ED_UNUSED(scr);
    ED_UNUSED(hard);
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

int ed_og_shows(const ed_ogl *g)
{
    ED_UNUSED(g);
    return 0;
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

#elif defined(ED_HAVE_OGL)

#include <GL/gl.h>
#include <GL/glu.h>
#include <GL/glx.h>
#include "render/r_soft.h"
#include "render/glview.h"

/* OpenGL 1.0 (IBM's on AIX 3) has no polygon offset: the faces get the
   far part of the depth range, the lines and dots the near part, as in
   r_igl.c.  ED_OGL10: that, and GLU 1.1's calls, on newer ones (a
   test). */
#if defined(GL_VERSION_1_1) && !defined(ED_OGL10)
#define HAVE_OFFSET
#endif
#ifdef HAVE_OFFSET
#define FACES_BACK()  glEnable(GL_POLYGON_OFFSET_FILL)
#define FACES_DONE()  glDisable(GL_POLYGON_OFFSET_FILL)
#else
#define ZPART (1.0 / 4096.0)
#define FACES_BACK()  glDepthRange(ZPART, 1.0)
#define FACES_DONE()  glDepthRange(0.0, 1.0 - ZPART)
#endif

/* GLU 1.0 and 1.1 (IBM's on AIX 3) have the older tessellator: no new
   points where edges cross (such a face is not drawn), no normal
   given, odd winding */
#ifndef GLU_TESS_BEGIN
#define OLD_GLU
typedef GLUtriangulatorObj GLUtesselator;
#define GLU_TESS_BEGIN     GLU_BEGIN
#define GLU_TESS_VERTEX    GLU_VERTEX
#define GLU_TESS_END       GLU_END
#define GLU_TESS_ERROR     GLU_ERROR
#define GLU_TESS_EDGE_FLAG GLU_EDGE_FLAG
#elif defined(ED_OGL10)
#define OLD_GLU
#endif

/* the type gluTessCallback() takes: Mesa names it, HP's GLU 1.2 says
   GLvoid (*)() */
#ifdef GLAPIENTRYP
#define TESS_FN(f) ((_GLUfuncptr)(f))
#else
#define TESS_FN(f) ((void (*)())(f))
#endif

#define CHUNK  1024             /* edges between polls */
#define EXTRA  64               /* tessellator points made per polygon */
#define TCHUNK 3000             /* corners in one glBegin() of a list */

#define L_FACES 0               /* the display lists */
#define L_EDGES 1
#define NLIST   2

enum { IDLE, BEGUN, DRAWING };

/* a corner for the tessellator */
typedef struct {
    GLdouble p[3];
    GLfloat  c[3];
    GLfloat  n[3];              /* the normal (lists, smooth faces) */
} tvert;

#define SLOW_READ 60.0          /* ms: reading a frame back this slow, */
#define SLOW_N    2             /* this many times: show frames instead */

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
    int              swap;      /* end() shows the frame: y not turned */
    int              nslow;     /* slow reads back seen */
    char             name[96];
    /* display lists */
    GLuint           lists;     /* NLIST lists, 0: none */
    int              uselist;   /* 0 never, 1 a key seen twice, 2 at once */
    GLUtesselator   *ltess;     /* the tessellator for lists: triangles */
    tvert          **tri;       /* a polygon's triangles, 3 corners each */
    int              ntri, captri;
    unsigned long    fkey;      /* the batch in L_FACES (0: none) ... */
    int              fstyle;    /* ... its style ... */
    unsigned long    fsky;      /* ... and the sky color it fades to */
    unsigned long    fseen;     /* the faces drawn last without a list */
    unsigned long    fbad;      /* faces OpenGL could not keep */
    unsigned long    ekey, eseen, ebad;     /* the same for L_EDGES */
};

/* 1: OpenGL draws in vi with a back buffer and a depth buffer, as RGB
   of mind bits or more (12 to choose: 24-plane SGI boards double-buffer
   4, 4, 4; 8 if asked for: AIX 3's soft OpenGL has 3, 3, 2) */
static int usable(Display *dpy, XVisualInfo *vi, int mind, int *zbits)
{
    int v = 0;

    if (vi->class != TrueColor || vi->depth < mind)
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

static const char *gls(GLenum what)
{
    const char *s = (const char *)glGetString(what);

    return s != NULL ? s : "";
}

/* 1: the renderer r draws on the CPU: Mesa's software ones, IBM's
   Softgraphics ("IBM SoftRaster"), and the Indy's XL8 (NEWPORT: the
   board fills spans, the CPU does the rest, depth too); 2: the XL24
   (NEWPORT 24), the same but with a 12-bit double-buffered RGB visual
   and overlay planes, which r_sgi.c takes on IRIX 6.  Either way no
   faster than r_soft.c when the picture is read back. */
static int soft_renderer(const char *r)
{
    if (strstr(r, "llvmpipe") != NULL || strstr(r, "softpipe") != NULL ||
        strstr(r, "Soft") != NULL || strstr(r, "Mesa X11") != NULL)
        return 1;
    if (strncmp(r, "NEWPORT 24", 10) == 0)
        return 2;
    return strncmp(r, "NEWPORT", 7) == 0;
}

static int og_err;

static int trap(Display *dpy, XErrorEvent *ev)
{
    ED_UNUSED(dpy);
    ED_UNUSED(ev);
    og_err = 1;
    return 0;
}

/* 1: OpenGL in visual vi draws on the board (with hard 2, the spans
   at least: see soft_renderer): asked of a context on a small window
   that is never shown */
static int hard_visual(Display *dpy, int scr, XVisualInfo *vi, int hard)
{
    int (*old)(Display *, XErrorEvent *);
    XSetWindowAttributes wa;
    GLXContext ctx;
    Window w;
    int ok = 0;

    XSync(dpy, False);
    og_err = 0;
    old = XSetErrorHandler(trap);
    wa.colormap = XCreateColormap(dpy, RootWindow(dpy, scr), vi->visual,
                                  AllocNone);
    wa.border_pixel = 0;
    w = XCreateWindow(dpy, RootWindow(dpy, scr), 0, 0, 4, 4, 0,
                      vi->depth, InputOutput, vi->visual,
                      CWColormap | CWBorderPixel, &wa);
    ctx = glXCreateContext(dpy, vi, NULL, True);
    XSync(dpy, False);
    if (!og_err && ctx != NULL && glXMakeCurrent(dpy, w, ctx)) {
        ok = soft_renderer(gls(GL_RENDERER));
        ok = ok == 0 || (ok == 2 && hard == 2);
        glXMakeCurrent(dpy, None, NULL);
    }
    if (ctx != NULL)
        glXDestroyContext(dpy, ctx);
    XDestroyWindow(dpy, w);
    XFreeColormap(dpy, wa.colormap);
    XSync(dpy, False);
    XSetErrorHandler(old);
    return ok;
}

/* how well a visual of depth d fits: 24 bits best (our colors have 8
   a channel: a 30-bit visual gains nothing), then deeper, then less
   deep */
static int fit(int d)
{
    return d == 24 ? 1000 : d > 24 ? 500 - d : d;
}

VisualID ed_og_visual(Display *dpy, int scr, int hard)
{
    XVisualInfo tmpl, *vi;
    VisualID id = 0, def;
    int n = 0, i, eb, ev, z, bd = 0, bz = 0, best = -1;

    if (!glXQueryExtension(dpy, &eb, &ev))
        return 0;
    tmpl.screen = scr;
    vi = XGetVisualInfo(dpy, VisualScreenMask, &tmpl, &n);
    if (vi == NULL)
        return 0;
    /* the default visual if it will do: no colormap of our own */
    def = XVisualIDFromVisual(DefaultVisual(dpy, scr));
    for (i = 0; i < n && best < 0; i++)
        if (vi[i].visualid == def && usable(dpy, &vi[i], 12, &z))
            best = i;
    for (i = 0; i < n && best < 0; i++)
        if (usable(dpy, &vi[i], 12, &z) &&
            (fit(vi[i].depth) > fit(bd) ||
             (vi[i].depth == bd && z > bz))) {
            bd = vi[i].depth;
            bz = z;
            id = vi[i].visualid;
        }
    for (i = 0; i < n && best < 0; i++)
        if (vi[i].visualid == id)
            best = i;
    id = 0;
    if (best >= 0 && (!hard || hard_visual(dpy, scr, &vi[best], hard)))
        id = vi[best].visualid;
    XFree((char *)vi);
    return id;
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

#ifndef OLD_GLU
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
        v->c[k] = v->n[k] = 0.0f;
        for (i = 0; i < 4; i++)
            if (d[i] != NULL) {
                v->c[k] += w[i] * ((tvert *)d[i])->c[k];
                v->n[k] += w[i] * ((tvert *)d[i])->n[k];
            }
    }
    *out = v;
}
#endif

static void t_error(GLenum e)
{
    ED_UNUSED(e);
}

/* the list tessellator's: with an edge flag call it makes only
   separate triangles, whose corners go to tess_og->tri */
static void l_begin(GLenum type)
{
    ED_UNUSED(type);
}

static void l_edge(GLboolean f)
{
    ED_UNUSED(f);
}

static void l_end(void)
{
}

static void l_vertex(void *d)
{
    ed_ogl *g = tess_og;

    if (g->ntri >= g->captri) {
        g->captri = g->captri * 2 + 96;
        g->tri = (tvert **)ed_realloc(g->tri, (size_t)g->captri *
                                              sizeof *g->tri);
    }
    g->tri[g->ntri++] = (tvert *)d;
}

static void free_og(ed_ogl *g)
{
    if (g->tess != NULL)
        gluDeleteTess(g->tess);
    if (g->ltess != NULL)
        gluDeleteTess(g->ltess);
    if (g->ctx != NULL) {
        if (g->lists != 0)
            glDeleteLists(g->lists, NLIST);
        glXMakeCurrent(g->dpy, None, NULL);
        glXDestroyContext(g->dpy, g->ctx);
    }
    ed_free(g->tv);
    ed_free(g->tri);
    ed_free(g->rb);
    ed_free(g);
}

/* OpenGL's light as r_soft.c's, in the eye's space (ed_sw_light: set
   with the model-view matrix at I, it stays there), on the colors
   glColor() gives: the ambient light, ED_SW_AMBIENT of the color, and
   one light, the rest of it */
static void set_light(void)
{
    GLfloat amb[4], dif[4], none[4], pos[4];
    double l[3];
    int i;

    ed_sw_light(l);
    l[2] = -l[2];       /* ed_gv_split()'s eye: z toward the eye */
    for (i = 0; i < 3; i++) {
        amb[i] = (GLfloat)ED_SW_AMBIENT;
        dif[i] = (GLfloat)(1.0 - ED_SW_AMBIENT);
        none[i] = 0.0f;
        pos[i] = (GLfloat)l[i];
    }
    amb[3] = dif[3] = none[3] = 1.0f;
    pos[3] = 0.0f;
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glLightfv(GL_LIGHT0, GL_POSITION, pos);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);
    glLightfv(GL_LIGHT0, GL_AMBIENT, none);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, dif);
    glLightfv(GL_LIGHT0, GL_SPECULAR, none);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, none);
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, none);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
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
    if (vi == NULL || nv < 1 || !usable(dpy, vi, 8, &z)) {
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
    gluTessCallback(g->tess, GLU_TESS_ERROR, TESS_FN(t_error));
#ifndef OLD_GLU
    gluTessCallback(g->tess, GLU_TESS_COMBINE, TESS_FN(t_combine));
    gluTessProperty(g->tess, GLU_TESS_WINDING_RULE, GLU_TESS_WINDING_ODD);
#endif
    g->ltess = gluNewTess();
    if (g->ltess != NULL) {
        gluTessCallback(g->ltess, GLU_TESS_BEGIN, TESS_FN(l_begin));
        gluTessCallback(g->ltess, GLU_TESS_EDGE_FLAG, TESS_FN(l_edge));
        gluTessCallback(g->ltess, GLU_TESS_VERTEX, TESS_FN(l_vertex));
        gluTessCallback(g->ltess, GLU_TESS_END, TESS_FN(l_end));
        gluTessCallback(g->ltess, GLU_TESS_ERROR, TESS_FN(t_error));
#ifndef OLD_GLU
        gluTessCallback(g->ltess, GLU_TESS_COMBINE, TESS_FN(t_combine));
        gluTessProperty(g->ltess, GLU_TESS_WINDING_RULE,
                        GLU_TESS_WINDING_ODD);
#endif
    }

    glDrawBuffer(GL_BACK);
    glReadBuffer(GL_BACK);
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
    glShadeModel(GL_SMOOTH);
    glDepthFunc(GL_LEQUAL);
#ifdef HAVE_OFFSET
    glPolygonOffset(1.0f, 2.0f);
#else
    FACES_DONE();
#endif
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    set_light();
    r = getenv("ETCHDOWN_GLLIST");      /* (a test: 0 never, 1 at once) */
    g->uselist = r == NULL ? 1 : strcmp(r, "0") == 0 ? 0 : 2;
    if (g->ltess != NULL && g->uselist > 0)
        g->lists = glGenLists(NLIST);

    r = gls(GL_RENDERER);
    g->soft = soft_renderer(r);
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

int ed_og_shows(const ed_ogl *g)
{
    return g->swap;
}

void ed_og_show(ed_ogl *g)
{
    g->swap = 1;
    glEnable(GL_DITHER);
}

void ed_og_close(ed_ogl *g)
{
    if (g != NULL)
        free_og(g);
}

/* ---- the view ------------------------------------------------------ */

/* Start the 3D part, with a depth range that fits the first faces (pb,
   or NULL for none). */
static void start(ed_ogl *g, const ed_pbatch *pb)
{
    double nz, fz, p[16], v[16];

    g->among = ed_gv_range(g->cam, pb, &nz, &fz);
    /* the view in the model-view matrix: lighting is done in the eye's
       space (set_light()) */
    ed_gv_split(g->cam, nz, fz, p, v);
    if (g->swap) {
        p[1] = -p[1];           /* y up again: the frame is shown */
        p[5] = -p[5];
        p[9] = -p[9];
        p[13] = -p[13];
    }
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixd(p);
    glMatrixMode(GL_MODELVIEW);
    glLoadMatrixd(v);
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
    if (g->swap)
        glOrtho(0.0, (double)c->w, (double)c->h, 0.0, -1.0, 1.0);
    else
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

static void rgbf(unsigned long rgb, GLfloat *c)
{
    c[0] = (GLfloat)((rgb >> 16) & 0xFF) / 255.0f;
    c[1] = (GLfloat)((rgb >> 8) & 0xFF) / 255.0f;
    c[2] = (GLfloat)(rgb & 0xFF) / 255.0f;
}

/* Polygon p's corners (loops from k0, indices from off0) in g->tv.
   Returns how many. */
static int corners(ed_ogl *g, const ed_pbatch *pb, int p, int k0,
                   int off0)
{
    tvert *t;
    int l, at, nidx = 0;

    for (l = 0; l < pb->nloop[p]; l++)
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
    }
    return nidx;
}

/* Polygon p's nl loops (lengths from pb->llen[k0]; corners g->tv) into
   tessellator t, whose normal is wp */
static void tess_poly(ed_ogl *g, GLUtesselator *t, const ed_pbatch *pb,
                      int k0, int nl, const double *wp)
{
    int l, i, cnt, at;

#ifdef OLD_GLU
    ED_UNUSED(wp);
    gluBeginPolygon(t);
    for (l = 0, at = 0; l < nl; l++) {
        cnt = pb->llen[k0 + l];
        if (l > 0)
            gluNextContour(t, GLU_UNKNOWN);
        for (i = 0; i < cnt; i++, at++)
            gluTessVertex(t, g->tv[at].p, &g->tv[at]);
    }
    gluEndPolygon(t);
#else
    gluTessNormal(t, wp[0], wp[1], wp[2]);
    gluTessBeginPolygon(t, NULL);
    for (l = 0, at = 0; l < nl; l++) {
        cnt = pb->llen[k0 + l];
        gluTessBeginContour(t);
        for (i = 0; i < cnt; i++, at++)
            gluTessVertex(t, g->tv[at].p, &g->tv[at]);
        gluTessEndContour(t);
    }
    gluTessEndPolygon(t);
#endif
}

/* Draw polygon p (loops from k0, indices from off0): in the current
   color, or (smooth) with a color at each corner from the normals vn. */
static void send_poly(ed_ogl *g, const ed_pbatch *pb, int p, int k0,
                      int off0, const double *wp, int smooth,
                      const unsigned long *mr, int back, int cls)
{
    int nl = pb->nloop[p], at, nidx;

    nidx = corners(g, pb, p, k0, off0);
    for (at = 0; smooth && at < nidx; at++)
        rgbf(ed_gv_corner(g->cam, pb->vn + 3 * (off0 + at), back, cls,
                          g->style, mr), g->tv[at].c);
    if (nl == 1 && ed_gv_convex(pb->v, pb->idx + off0, nidx, wp)) {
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
    tess_poly(g, g->tess, pb, k0, nl, wp);
}

/* ---- display lists ------------------------------------------------ */

static void no_errors(void)
{
    int n = 0;

    while (glGetError() != GL_NO_ERROR && ++n < 16)
        ;
}

/* Polygon p's triangles in g->tri, three corners each, counter-
   clockwise about its normal wp; its corners in g->tv, with (smooth)
   the normals vn. */
static void triangles(ed_ogl *g, const ed_pbatch *pb, int p, int k0,
                      int off0, const double *wp, int smooth)
{
    tvert *a, *b, *d;
    double u[3], v[3];
    int nl = pb->nloop[p], nidx, i, k, at;

    nidx = corners(g, pb, p, k0, off0);
    for (at = 0; smooth && at < nidx; at++)
        for (k = 0; k < 3; k++)
            g->tv[at].n[k] = (GLfloat)pb->vn[3 * (off0 + at) + k];
    g->ntri = 0;
    tess_og = g;
    if (nl == 1 && ed_gv_convex(pb->v, pb->idx + off0, nidx, wp)) {
        for (i = 1; i + 1 < nidx; i++) {
            l_vertex(&g->tv[0]);
            l_vertex(&g->tv[i]);
            l_vertex(&g->tv[i + 1]);
        }
    } else {
        g->nex = 0;
        tess_poly(g, g->ltess, pb, k0, nl, wp);
    }
    for (i = 0; i + 3 <= g->ntri; i += 3) {
        a = g->tri[i];
        b = g->tri[i + 1];
        d = g->tri[i + 2];
        for (k = 0; k < 3; k++) {
            u[k] = b->p[k] - a->p[k];
            v[k] = d->p[k] - a->p[k];
        }
        if ((u[1] * v[2] - u[2] * v[1]) * wp[0] +
            (u[2] * v[0] - u[0] * v[2]) * wp[1] +
            (u[0] * v[1] - u[1] * v[0]) * wp[2] < 0.0) {
            g->tri[i + 1] = d;
            g->tri[i + 2] = b;
        }
    }
}

/* Send g->tri's triangles: the front (back 0) as they are, with the
   normal wp or (smooth) the corners'; or the back, the other way
   around, the normals turned.  *n counts the corners in this glBegin(). */
static void emit(ed_ogl *g, int back, int lit, int smooth,
                 const double *wp, int *n)
{
    const tvert *t;
    GLfloat s = back ? -1.0f : 1.0f;
    int i, k;

    if (*n > TCHUNK) {
        glEnd();
        glBegin(GL_TRIANGLES);
        *n = 0;
    }
    if (lit && !smooth)
        glNormal3f(s * (GLfloat)wp[0], s * (GLfloat)wp[1],
                   s * (GLfloat)wp[2]);
    for (i = 0; i + 3 <= g->ntri; i += 3)
        for (k = 0; k < 3; k++) {
            t = g->tri[i + (back && k > 0 ? 3 - k : k)];
            if (lit && smooth)
                glNormal3f(s * t->n[0], s * t->n[1], s * t->n[2]);
            glVertex3dv(t->p);
        }
    *n += g->ntri;
}

/* glMaterial's emission: none, or (faded) the sky's share of a face
   outside the editing context */
static void emission(unsigned long sky, int faded)
{
    GLfloat e[4];
    int i;

    rgbf(sky, e);
    for (i = 0; i < 3; i++)
        e[i] = faded ? e[i] * (GLfloat)ED_SW_FADE / 256.0f : 0.0f;
    e[3] = 1.0f;
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, e);
}

/* Make L_FACES of pb in g->style: each side that may show, with its
   base color (Shaded, Monochrome: OpenGL lights it) or its color
   (Hidden Line).  Returns 0 if OpenGL could not keep it. */
static int build_faces(ed_ogl *g, const ed_pbatch *pb, unsigned long sky)
{
    const unsigned long *mr;
    double wp[4], pl[4];
    GLfloat f[3];
    int p, l, k = 0, off = 0, k0, off0, cls, side, smooth, n = 0;
    int lit = g->style != ED_STYLE_HIDDEN, faded = 0, i;

    no_errors();
    glNewList(g->lists + L_FACES, GL_COMPILE);
    if (lit)
        emission(sky, 0);
    glBegin(GL_TRIANGLES);
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        cls = pb->cls != NULL ? pb->cls[p] : 0;
        if ((cls & (ED_FC_CULLF | ED_FC_CULLB)) ==
            (ED_FC_CULLF | ED_FC_CULLB) ||
            !ed_gv_plane(g->cam, pb, p, k0, off0, wp, pl))
            continue;
        mr = pb->mrgb != NULL ? pb->mrgb + 2 * p : NULL;
        smooth = lit && (cls & ED_FC_SMOOTH) && pb->vn != NULL;
        triangles(g, pb, p, k0, off0, wp, smooth);
        if (lit && ((cls & ED_FC_FADED) != 0) != faded) {
            faded = !faded;
            glEnd();
            emission(sky, faded);
            glBegin(GL_TRIANGLES);
            n = 0;
        }
        for (side = 0; side < 2; side++) {
            if (cls & (side ? ED_FC_CULLB : ED_FC_CULLF))
                continue;
            if (!lit) {
                color(ed_sw_face_rgb(pl, side, cls, g->style, mr));
            } else {
                rgbf(ed_sw_base(side, g->style, mr), f);
                for (i = 0; faded && i < 3; i++)
                    f[i] *= (GLfloat)(256 - ED_SW_FADE) / 256.0f;
                glColor3fv(f);
            }
            emit(g, side, lit, smooth, wp, &n);
        }
    }
    glEnd();
    if (faded)
        emission(sky, 0);
    glEndList();
    return glGetError() == GL_NO_ERROR;
}

/* the light (set_light()), from the eye's upper left */
static void light(void)
{
    glEnable(GL_LIGHT0);
    glEnable(GL_COLOR_MATERIAL);
    glEnable(GL_LIGHTING);
}

/* Draw the model's faces pb from L_FACES, made the second frame they
   come (not while a tool changes them at each frame) and kept while
   they and the style stay.  Returns 0 if not drawn. */
static int list_faces(ed_ogl *g, const ed_pbatch *pb)
{
    unsigned long sky = ed_sw_rgb(ED_COL_SKY);
    int lit = g->style != ED_STYLE_HIDDEN;

    if (g->lists == 0 || pb->key == 0 || pb->key == g->fbad || g->among)
        return 0;
    if (pb->key != g->fkey || g->style != g->fstyle || sky != g->fsky) {
        g->fkey = 0;
        if (pb->key != g->fseen && g->uselist < 2) {
            g->fseen = pb->key;
            return 0;
        }
        if (!build_faces(g, pb, sky)) {
            g->fbad = pb->key;
            return 0;
        }
        g->fkey = pb->key;
        g->fstyle = g->style;
        g->fsky = sky;
    }
    glFrontFace(ed_gv_ccw(g->cam) != g->swap ? GL_CCW : GL_CW);
    glCullFace(GL_BACK);
    glEnable(GL_CULL_FACE);
    if (lit)
        light();
    glCallList(g->lists + L_FACES);
    glDisable(GL_CULL_FACE);
    if (lit) {
        glDisable(GL_LIGHTING);
        glDisable(GL_COLOR_MATERIAL);
    }
    return 1;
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
        if (!ed_gv_plane(g->cam, pb, p, k0, off0, wp, pl))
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
    FACES_BACK();
    if (g->nfaces++ > 0) {
        more_faces(g, pb);
        FACES_DONE();
        return;
    }
    if (list_faces(g, pb)) {
        FACES_DONE();
        return;
    }
    c = g->cam;
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!ed_gv_plane(c, pb, p, k0, off0, wp, pl))
            continue;
        back = ed_gv_back(c, pl);
        cls = pb->cls != NULL ? pb->cls[p] : 0;
        if (ed_gv_culled(cls, back, g->among))
            continue;       /* the far side of a solid */
        mr = pb->mrgb != NULL ? pb->mrgb + 2 * p : NULL;
        smooth = (cls & ED_FC_SMOOTH) && pb->vn != NULL &&
                 (g->style == ED_STYLE_SHADED ||
                  g->style == ED_STYLE_MONO);
        if (!smooth)
            color(ed_sw_face_rgb(pl, back, cls, g->style, mr));
        send_poly(g, pb, p, k0, off0, wp, smooth, mr, back, cls);
    }
    FACES_DONE();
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
        if (ed_gv_plane(g->cam, pb, p, k0, off0, wp, pl))
            send_poly(g, pb, p, k0, off0, wp, 0, NULL, 0, 0);
    }
    glDisable(GL_POLYGON_STIPPLE);
}

/* ---- lines --------------------------------------------------------- */

/* the edges at .. at + n - 1 of lb */
static void send_edges(const ed_lbatch *lb, int at, int n)
{
    const ed_v3 *a, *b;
    int i;

    glBegin(GL_LINES);
    for (i = 0; i < n; i++) {
        a = &lb->v[lb->e[2 * (at + i)]];
        b = &lb->v[lb->e[2 * (at + i) + 1]];
        glVertex3d(a->x, a->y, a->z);
        glVertex3d(b->x, b->y, b->z);
    }
    glEnd();
}

/* Draw lb from L_EDGES, as list_faces().  Returns 0 if not drawn. */
static int list_edges(ed_ogl *g, const ed_lbatch *lb)
{
    int at, n;

    if (g->lists == 0 || lb->key == 0 || lb->key == g->ebad)
        return 0;
    if (lb->key != g->ekey) {
        g->ekey = 0;
        if (lb->key != g->eseen && g->uselist < 2) {
            g->eseen = lb->key;
            return 0;
        }
        no_errors();
        glNewList(g->lists + L_EDGES, GL_COMPILE);
        for (at = 0; at < lb->ne; at += n) {
            n = lb->ne - at < CHUNK ? lb->ne - at : CHUNK;
            send_edges(lb, at, n);
        }
        glEndList();
        if (glGetError() != GL_NO_ERROR) {
            g->ebad = lb->key;
            return 0;
        }
        g->ekey = lb->key;
    }
    glCallList(g->lists + L_EDGES);
    return 1;
}

int ed_og_lines(ed_ogl *g, const ed_lbatch *lb, int (*poll)(void *),
                void *arg)
{
    int n, at, stop = 0;

    if (lb->ne <= 0)
        return 1;
    if (g->state == BEGUN)
        start(g, NULL);
    if (g->state != DRAWING)
        return 1;
    /* no depth written: of lines in one place (an edge on a line of the
       grid) the last one wins */
    glDepthMask(GL_FALSE);
    color(ed_sw_rgb(lb->color));
    if (lb->dash == ED_DASH_SOLID) {
        glDisable(GL_LINE_STIPPLE);
    } else {
        glLineStipple(1, (GLushort)(lb->dash == ED_DASH_DOT ? 0xAAAA
                                                            : 0xF0F0));
        glEnable(GL_LINE_STIPPLE);
    }
    glLineWidth(lb->width > 1 ? (GLfloat)lb->width : 1.0f);
    at = list_edges(g, lb) ? lb->ne : 0;
    for (; at < lb->ne && !stop; at += n) {
        n = lb->ne - at < CHUNK ? lb->ne - at : CHUNK;
        send_edges(lb, at, n);
        stop = poll != NULL && poll(arg);
    }
    glDisable(GL_LINE_STIPPLE);
    glDepthMask(GL_TRUE);
    return !stop;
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

/* the 8-bit color value v in n bits: n < 8 drops low bits, n > 8 (a
   30-bit visual has 10) copies the high ones down, so 255 is all ones */
static unsigned long widen(unsigned v, int n)
{
    if (n <= 8)
        return v >> (8 - n);
    if (n >= 16)
        return (unsigned long)v << (n - 8);
    return (unsigned long)v << (n - 8) | v >> (16 - n);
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

/* Read w x h into img, a byte at a time to its bits */
static void read_convert(ed_ogl *g, XImage *img, int w, int h)
{
    const unsigned char *s;
    unsigned long pix, lut[3][256];
    size_t need;
    int x, y, i, v, sh, n, bpp;
    char *row;

    need = (size_t)w * (size_t)h * 4;
    if (need > g->caprb) {
        ed_free(g->rb);
        g->rb = (unsigned char *)ed_malloc(need);
        g->caprb = need;
    }
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, g->rb);
    /* each byte read back to its bits of the image's pixel */
    for (i = 0; i < 3; i++) {
        sh = low_bit(i == 0 ? img->red_mask : i == 1 ? img->green_mask
                                                  : img->blue_mask, &n);
        for (v = 0; v < 256; v++)
            lut[i][v] = widen((unsigned)v, n) << sh;
    }
    bpp = img->bits_per_pixel;
    /* row 0 read back is the top row: ed_gv_matrix() turned y over */
    for (y = 0; y < h; y++) {
        s = g->rb + (size_t)y * (size_t)w * 4;
        row = img->data + (long)y * img->bytes_per_line;
        for (x = 0; x < w; x++, s += 4) {
            pix = lut[0][s[0]] | lut[1][s[1]] | lut[2][s[2]];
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

void ed_og_end(ed_ogl *g, XImage *img)
{
    double t;
    int w, h;

    if (g->state == IDLE)
        return;
    g->state = IDLE;
    if (g->swap) {
        glXSwapBuffers(g->dpy, g->win);
        return;
    }
    w = g->cam->w < img->width ? g->cam->w : img->width;
    h = g->cam->h < img->height ? g->cam->h : img->height;
    if (w <= 0 || h <= 0)
        return;
    glFinish();
    t = ed_time_ms();
    if (rgb_order(img))
        read_direct(img, w, h);
    else
        read_convert(g, img, w, h);
    if (ed_time_ms() - t > SLOW_READ && ++g->nslow >= SLOW_N)
        g->swap = 1;            /* from the next frame on */
}

#else /* ED_HAVE_IGL: r_igl.c */

extern int ed_og_none;

#endif
