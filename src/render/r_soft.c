/*
 * r_soft.c - the software rasterizer (see r_soft.h).  "mod" is the model
 * layer, "out" the composed image.  Same geometry as r_xwire.c:
 * near-plane clipping, a guard band, even-odd polygon fill, the 4 x 4
 * dot stipple, dash patterns.
 *
 * Hidden Line and Shaded (PLAN Phase 5) are made to be fast on machines
 * with no 3D hardware and a slow floating point unit:
 *
 * - A depth buffer of 32-bit integers.  A face is filled scanline by
 *   scanline, even-odd over all its loops (holes need no triangles).
 *   Its depth comes from its plane, which is linear over the screen (as
 *   1/z in perspective, as -z in parallel): one integer add and compare
 *   per pixel.
 * - No floating point per pixel, per span or per scanline: a face's
 *   edges are walked in 16.16 fixed point (x and the depth on the edge
 *   step by an add a row), a line's depth likewise.  Floating point is
 *   left for the setup of a face (its plane) and of an edge.
 * - Each vertex is projected once a frame, however many faces and edges
 *   use it.
 * - Pixels in the display's own format, colors as 4 x 4 patterns
 *   (r_soft.h): no pass converts or dithers the picture afterwards.
 * - Faces turned to the eye first: the others then mostly fail the
 *   depth test and write nothing.  The far side of a closed solid
 *   (marked by msnap.c) is not drawn at all: half the faces of most
 *   models.
 * - Only what changed is drawn again.  The view is cut into 32 x 32
 *   tiles; a tile that a face or line touched is put back to the
 *   background (and its depth cleared) at the next frame, the others
 *   are left alone, and ed_sw_damage() names the tiles the caller must
 *   send to the display.  A model that covers a quarter of the view
 *   costs a quarter.
 *
 * Shaded faces are flat: white in front, blue-grey behind (UX_SPEC
 * 4.1), lit by one light from the upper left of the viewer.  Edges are
 * tested against the depth buffer with a pixel's slack: a line shows
 * where it is not behind every surface in the 3 x 3 pixels around it,
 * so a face's own edges show and the edges behind it do not.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "render/r_soft.h"

#define PGUARD 2000.0
#define GLYPH  4
#define TIP_W  6                /* tooltip box: pixels per character */
#define TIP_H  15

#define TSHIFT 5                /* tiles of 32 x 32 pixels */
#define TSIZE  (1 << TSHIFT)
#define ZMAX   536870912.0      /* 2^29 depth steps over the model */
#define ZEDGE  8192             /* an edge this far behind still shows */
#define ZSAME  64               /* the same surface, drawn again */
#define NPAINT 64               /* paints kept (a power of two) */

static const unsigned long rgb_of[ED_NCOL] = {
    0xC8DAEAUL, 0xB4AE9CUL, 0x000000UL, 0xCC0000UL, 0x00A000UL,
    0x0000CCUL, 0x0000FFUL, 0x404040UL, 0xFFFFFFUL, 0xFFFFE1UL,
    0xA4B2BBUL, 0x00B0C0UL, 0xD000D0UL, 0xE0C000UL, 0x707070UL,
    0x9C978AUL, 0x9A8650UL, 0xF4DC78UL
};

#define SKY_TOP     0x9DBEDFUL
#define SKY_HORIZON 0xE3ECF3UL
#define FACE_FRONT  0xFFFFFFUL
#define AMBIENT     ED_SW_AMBIENT  /* on a face turned from the light */

/* to the light, in view space (x right, y up, z away): upper left,
   from the viewer's side */
static const double light[3] = { -0.35, 0.55, -0.76 };

typedef struct {
    unsigned long rgb;
    int           used;
    ed_paint      pt;
} pslot;

#define RAMP  64                /* light levels of a smooth face */
#define NRAMP 16                /* ramps kept (a power of two) */

typedef struct {
    unsigned long key;          /* the base color, | 1 << 24 faded */
    int           used;
    ed_paint      pt[RAMP];
} rslot;

#define VF_FRONT 1              /* in front of the eye: a pixel */
#define VF_NEAR  2              /* ... and inside the guard band */
#define VF_IN    4              /* ... and inside the view: vi holds it */

/* an edge of a polygon being filled: rows y0 .. y1; at the row being
   drawn its x (16.16) and the face's depth there, and their steps a row */
struct sedge {
    int    y0, y1;
    ed_i32 x, dx, z, dz;
};

typedef struct {
    ed_backend       b;
    int              w, h, bpp, stride;
    unsigned char   *own;               /* our memory for the model layer */
    unsigned char   *mod, *out, *cur;   /* cur: the layer drawn into */
    long             outsz;
    unsigned char   *rgb;               /* ed_sw_pixels */
    const ed_camera *cam;
    double          *cl[2];
    int              capcl;
    double          *px;                /* projected loop points, x y */
    int              cappx;
    int             *lo;                /* loops of one polygon */
    int              caplo;

    ed_paint_fn      mkpaint;
    void            *pctx;
    pslot            pc[NPAINT];
    rslot            rc[NRAMP];         /* smooth faces' paints */
    int              mono, flat;
    const ed_paint  *rp;                /* the smooth face's ramp, */
    double           la, lb, lc;        /* its level over the screen */

    /* depth (Hidden Line, Shaded) */
    ed_i32          *zb;                /* larger is nearer; 0: nothing */
    int              depth;             /* this frame tests depth */
    int              style;
    int              xray, back;        /* X-ray, Back Edges */
    int              lback;             /* these lines show dashed where
                                           hidden (Back Edges) */
    double           wbase, wscale;     /* depth -> integer steps */
    int              zready;
    double          *vv;                /* this frame's vertices: 6 each */
    unsigned char   *vf;                /* ... VF_* */
    ed_i32          *vi;                /* ... pixel x, y and depth */
    int              capvv, vn;
    int              among;             /* the eye is among them: the far
                                           side of a solid may show */
    const ed_v3     *vsrc;
    int             *fo;                /* per polygon: idx and llen offsets */
    double          *fpl;               /* ... and its plane */
    int              capfo, nfo;        /* nfo: this frame's polygons */
    struct sedge    *se;                /* the edges of one polygon */
    int              capse;

    /* the background, and what changed */
    int              hrz, ground;
    unsigned long   *bgrow, *bgnew;     /* each row's background color */
    int              tw, th;
    unsigned char   *td, *tu;           /* tiles: touched; to send */
    int              fresh;             /* draw everything again */
} soft;

/* ---- pixels -------------------------------------------------------- */

static const ed_paint *paint(soft *s, unsigned long rgb)
{
    pslot *e = &s->pc[(rgb ^ (rgb >> 7) ^ (rgb >> 15)) & (NPAINT - 1)];
    int i;

    if (!e->used || e->rgb != rgb) {
        if (s->mkpaint != NULL)
            s->mkpaint(s->pctx, rgb, &e->pt);
        else
            for (i = 0; i < 16; i++)
                e->pt.p[i] = (ed_u32)rgb;
        e->rgb = rgb;
        e->used = 1;
    }
    return &e->pt;
}

static void store(const soft *s, unsigned char *q, ed_u32 v)
{
    if (s->bpp == 1)
        *q = (unsigned char)v;
    else if (s->bpp == 2)
        *(ed_u16 *)(void *)q = (ed_u16)v;
    else
        *(ed_u32 *)(void *)q = v;
}

/* the same, where a call a pixel is too much (x, y inside the view) */
#define PUT(s, x, y, pt) do { \
        ed_u32 v_ = (pt)->p[(((y) & 3) << 2) | ((x) & 3)]; \
        unsigned char *q_ = (s)->cur + (long)(y) * (s)->stride + \
                            (long)(x) * (s)->bpp; \
        if ((s)->bpp == 1) \
            *q_ = (unsigned char)v_; \
        else if ((s)->bpp == 2) \
            *(ed_u16 *)(void *)q_ = (ed_u16)v_; \
        else \
            *(ed_u32 *)(void *)q_ = v_; \
    } while (0)

static void put(soft *s, int x, int y, const ed_paint *pt)
{
    if (x < 0 || y < 0 || x >= s->w || y >= s->h)
        return;
    store(s, s->cur + (long)y * s->stride + (long)x * s->bpp,
          pt->p[((y & 3) << 2) | (x & 3)]);
}

/* pixels x0 .. x1 - 1 of row y of layer base */
static void row_fill(soft *s, unsigned char *base, int y, int x0, int x1,
                     const ed_paint *pt)
{
    const ed_u32 *pr = pt->p + ((y & 3) << 2);
    unsigned char *d;
    int n, x, m, done;

    if (x0 < 0)
        x0 = 0;
    if (x1 > s->w)
        x1 = s->w;
    n = x1 - x0;
    if (n <= 0 || y < 0 || y >= s->h)
        return;
    d = base + (long)y * s->stride + (long)x0 * s->bpp;
    m = n < 4 ? n : 4;
    for (x = 0; x < m; x++)
        store(s, d + (long)x * s->bpp, pr[(x0 + x) & 3]);
    /* the pattern repeats every 4 pixels: doubling copies */
    for (done = m; done < n; done += m) {
        m = done < n - done ? done : n - done;
        memcpy(d + (long)done * s->bpp, d, (size_t)m * s->bpp);
    }
}

static void rect_fill(soft *s, int x0, int y0, int x1, int y1,
                      unsigned long rgb)
{
    const ed_paint *pt = paint(s, rgb);
    int y;

    for (y = y0; y < y1; y++)
        row_fill(s, s->cur, y, x0, x1, pt);
}

/* dash on-off lengths, as r_xwire.c */
static int dash_on(int dash, int k)
{
    int on, off;

    switch (dash) {
    case ED_DASH_DOT:
        on = 2, off = 3;
        break;
    case ED_DASH_LONG:
        on = 10, off = 4;
        break;
    case ED_DASH_SHORT:
        on = 4, off = 4;
        break;
    default:
        return 1;
    }
    return k % (on + off) < on;
}

static void line(soft *s, int x0, int y0, int x1, int y1,
                 unsigned long rgb, int dash, int width)
{
    const ed_paint *pt = paint(s, rgb);
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx - dy, e2;
    int k = 0, i, j, r0, r1;

    if (width < 1)
        width = 1;
    r0 = -(width - 1) / 2;
    r1 = r0 + width;
    for (;;) {
        if (dash_on(dash, k++))
            for (i = r0; i < r1; i++)
                for (j = r0; j < r1; j++)
                    put(s, x0 + i, y0 + j, pt);
        if (x0 == x1 && y0 == y1)
            break;
        e2 = 2 * err;
        if (e2 > -dy) {
            err -= dy;
            x0 += sx;
        }
        if (e2 < dx) {
            err += dx;
            y0 += sy;
        }
    }
}

static int ipx(double v)
{
    if (v < -30000.0)
        return -30000;
    if (v > 30000.0)
        return 30000;
    return (int)floor(v + 0.5);
}

static unsigned long mix(unsigned long a, unsigned long b, double t)
{
    unsigned long r = 0;
    int sh;
    double ca, cb;

    for (sh = 16; sh >= 0; sh -= 8) {
        ca = (double)((a >> sh) & 0xFF);
        cb = (double)((b >> sh) & 0xFF);
        r |= ((unsigned long)(ca + t * (cb - ca) + 0.5) & 0xFF) << sh;
    }
    return r;
}

/* ---- memory -------------------------------------------------------- */

static void release(soft *s)
{
    ed_free(s->own);
    ed_free(s->out);
    ed_free(s->rgb);
    ed_free(s->zb);
    ed_free(s->td);
    ed_free(s->tu);
    ed_free(s->bgrow);
    ed_free(s->bgnew);
    s->own = s->out = s->rgb = NULL;
    s->zb = NULL;
    s->td = s->tu = NULL;
    s->bgrow = s->bgnew = NULL;
    s->outsz = 0;
}

static void alloc(soft *s, int w, int h)
{
    release(s);
    s->w = w;
    s->h = h;
    s->stride = (w * s->bpp + 3) & ~3;
    s->own = (unsigned char *)ed_calloc((size_t)s->stride * h, 1);
    s->mod = s->cur = s->own;
    s->tw = (w + TSIZE - 1) >> TSHIFT;
    s->th = (h + TSIZE - 1) >> TSHIFT;
    s->td = (unsigned char *)ed_calloc((size_t)s->tw * s->th, 1);
    s->tu = (unsigned char *)ed_calloc((size_t)s->tw * s->th, 1);
    s->bgrow = (unsigned long *)ed_malloc((size_t)h * sizeof(unsigned long));
    s->bgnew = (unsigned long *)ed_malloc((size_t)h * sizeof(unsigned long));
    s->fresh = 1;
}

static void sw_resize(ed_backend *b, int w, int h)
{
    soft *s = (soft *)b;

    if (w < 1)
        w = 1;
    if (h < 1)
        h = 1;
    if (s->own != NULL && w == s->w && h == s->h)
        return;
    alloc(s, w, h);
}

void ed_sw_format(ed_backend *b, int bpp, ed_paint_fn fn, void *ctx)
{
    soft *s = (soft *)b;

    if (fn == NULL || (bpp != 1 && bpp != 2))
        bpp = 4;
    s->mkpaint = fn;
    s->pctx = ctx;
    memset(s->pc, 0, sizeof s->pc);
    memset(s->rc, 0, sizeof s->rc);
    if (bpp != s->bpp) {
        s->bpp = bpp;
        alloc(s, s->w, s->h);
    }
    s->fresh = 1;
}

void ed_sw_options(ed_backend *b, int mono, int flat_sky)
{
    soft *s = (soft *)b;

    if (s->mono != mono || s->flat != flat_sky)
        s->fresh = 1;
    s->mono = mono;
    s->flat = flat_sky;
}

void ed_sw_target(ed_backend *b, unsigned char *mem, int stride)
{
    soft *s = (soft *)b;

    if (mem == NULL) {
        mem = s->own;
        stride = (s->w * s->bpp + 3) & ~3;
    }
    if (mem == s->mod && stride == s->stride)
        return;
    s->mod = s->cur = mem;
    s->stride = stride;
    s->fresh = 1;
}

const unsigned char *ed_sw_data(ed_backend *b, int *stride)
{
    soft *s = (soft *)b;

    *stride = s->stride;
    return s->mod;
}

/* ---- the background and the tiles ----------------------------------- */

static unsigned long bg_rgb(const soft *s, int y)
{
    double t;

    if (s->mono)
        return 0xFFFFFFUL;
    if (y >= s->hrz && s->ground)
        return rgb_of[ED_COL_GROUND];
    if (s->flat)
        return rgb_of[ED_COL_SKY];
    /* the gradient spans one view height above the horizon */
    t = 1.0 - (double)(s->hrz - y) / s->h;
    if (t < 0.0)
        t = 0.0;
    if (t > 1.0)
        t = 1.0;
    return mix(SKY_TOP, SKY_HORIZON, t);
}

/* pixels x0 .. x1, rows y0 .. y1 (inclusive, inside the view) changed */
static void touch(soft *s, int x0, int y0, int x1, int y1)
{
    int tx, ty;

    for (ty = y0 >> TSHIFT; ty <= y1 >> TSHIFT; ty++)
        for (tx = x0 >> TSHIFT; tx <= x1 >> TSHIFT; tx++)
            s->td[ty * s->tw + tx] = 1;
}

static void sw_begin(ed_backend *b, const ed_camera *c, const ed_bg *bg)
{
    soft *s = (soft *)b;
    int y, tx, ty, x0, x1, y1, depth = b->style != ED_STYLE_WIRE;
    long n = (long)s->tw * s->th;

    s->cam = c;
    s->cur = s->mod;
    if (depth != s->depth || b->style != s->style ||
        (depth && b->xray) != s->xray || (depth && b->backedges) != s->back)
        s->fresh = 1;
    s->depth = depth;
    s->style = b->style;
    s->xray = depth && b->xray;
    s->back = depth && b->backedges;
    s->lback = 0;
    s->zready = 0;
    s->vsrc = NULL;
    s->nfo = 0;
    s->hrz = bg->horizon < -1.0 ? -1 : bg->horizon > s->h + 1.0 ? s->h + 1
                                                          : (int)bg->horizon;
    s->ground = bg->ground;
    for (y = 0; y < s->h; y++)
        s->bgnew[y] = bg_rgb(s, y);
    if (depth && s->zb == NULL) {
        s->zb = (ed_i32 *)ed_malloc((size_t)s->w * s->h * sizeof(ed_i32));
        s->fresh = 1;
    }

    if (!depth || s->fresh) {           /* everything */
        for (y = 0; y < s->h; y++) {
            row_fill(s, s->mod, y, 0, s->w, paint(s, s->bgnew[y]));
            s->bgrow[y] = s->bgnew[y];
        }
        if (depth)
            memset(s->zb, 0, (size_t)s->w * s->h * sizeof(ed_i32));
        memset(s->td, 0, (size_t)n);
        memset(s->tu, 1, (size_t)n);
        s->fresh = !depth;              /* after Wireframe: all again */
        return;
    }

    /* the tiles touched since the last frame, a run of them at a time:
       background, no depth */
    for (ty = 0; ty < s->th; ty++) {
        y1 = (ty << TSHIFT) + TSIZE > s->h ? s->h : (ty << TSHIFT) + TSIZE;
        for (tx = 0; tx < s->tw; tx++) {
            if (!s->td[ty * s->tw + tx])
                continue;
            x0 = tx << TSHIFT;
            for (; tx < s->tw && s->td[ty * s->tw + tx]; tx++) {
                s->td[ty * s->tw + tx] = 0;
                s->tu[ty * s->tw + tx] = 1;
            }
            x1 = tx << TSHIFT > s->w ? s->w : tx << TSHIFT;
            for (y = ty << TSHIFT; y < y1; y++) {
                row_fill(s, s->mod, y, x0, x1, paint(s, s->bgnew[y]));
                memset(s->zb + (long)y * s->w + x0, 0,
                       (size_t)(x1 - x0) * sizeof(ed_i32));
            }
        }
    }
    /* rows whose background changed: the horizon moved */
    for (y = 0; y < s->h; y++) {
        if (s->bgnew[y] == s->bgrow[y])
            continue;
        row_fill(s, s->mod, y, 0, s->w, paint(s, s->bgnew[y]));
        s->bgrow[y] = s->bgnew[y];
        memset(s->tu + (y >> TSHIFT) * s->tw, 1, (size_t)s->tw);
    }
}

/* Rectangles for the tiles to send: on each tile row the runs of them
   (runs with up to gap clean tiles between count as one); a row with one
   run like the row above makes that rectangle taller.  -1: more than
   max. */
static int tile_rects(const soft *s, int gap, int *r, int max)
{
    const unsigned char *row;
    int tx, ty, n = 0, runs, x0, x1, k, last = -1, cur = -1;

    for (ty = 0; ty < s->th; ty++) {
        row = s->tu + ty * s->tw;
        runs = 0;
        for (tx = 0; tx < s->tw; tx++) {
            if (!row[tx])
                continue;
            x0 = x1 = tx;
            for (k = tx + 1; k < s->tw && k - x1 <= gap + 1; k++)
                if (row[k])
                    x1 = k;
            tx = x1;
            if (runs == 0 && last >= 0 && r[4 * last] == x0 << TSHIFT &&
                r[4 * last + 2] == (x1 - x0 + 1) << TSHIFT) {
                cur = last;
                r[4 * cur + 3] += TSIZE;
            } else {
                if (n >= max)
                    return -1;
                cur = n++;
                r[4 * cur] = x0 << TSHIFT;
                r[4 * cur + 1] = ty << TSHIFT;
                r[4 * cur + 2] = (x1 - x0 + 1) << TSHIFT;
                r[4 * cur + 3] = TSIZE;
            }
            runs++;
        }
        last = runs == 1 ? cur : -1;
    }
    return n;
}

int ed_sw_damage(ed_backend *b, int *r, int max)
{
    soft *s = (soft *)b;
    long i, nt = (long)s->tw * s->th;
    int n, k;

    /* also the tiles this frame touched (they stay touched: the next
       frame puts them back) */
    for (i = 0; i < nt; i++)
        if (s->td[i] == 1) {
            s->td[i] = 2;
            s->tu[i] = 1;
        }
    n = tile_rects(s, 1, r, max);
    if (n < 0)
        n = tile_rects(s, s->tw, r, max);       /* one a row */
    memset(s->tu, 0, (size_t)nt);
    if (n < 0) {
        if (max < 1)
            return 0;
        r[0] = r[1] = 0;
        r[2] = s->w;
        r[3] = s->h;
        return 1;
    }
    for (k = 0; k < n; k++) {           /* the last tiles are cut off */
        if (r[4 * k] + r[4 * k + 2] > s->w)
            r[4 * k + 2] = s->w - r[4 * k];
        if (r[4 * k + 1] + r[4 * k + 3] > s->h)
            r[4 * k + 3] = s->h - r[4 * k + 1];
    }
    return n;
}

/* ---- vertices ------------------------------------------------------ */

/* One vertex: view x y z in q[0..2]; if it is in front of the eye, its
   pixel in q[3], q[4] and its depth (larger is nearer) in q[5].
   Returns 1 if it is in front. */
static int vcalc(const soft *s, ed_v3 p, double *q)
{
    const ed_camera *c = s->cam;

    ed_cam_to_view(c, p, q);
    if (c->ortho) {
        q[3] = c->w * 0.5 + c->scale * q[0];
        q[4] = c->h * 0.5 - c->scale * q[1];
        q[5] = -q[2];
        return 1;
    }
    if (q[2] < c->near_d)
        return 0;
    q[5] = 1.0 / q[2];
    q[3] = c->w * 0.5 + c->focal * q[0] * q[5];
    q[4] = c->h * 0.5 - c->focal * q[1] * q[5];
    return 1;
}

/* a depth, in the buffer's steps (not yet an integer) */
static double zsteps(const soft *s, double w)
{
    return (w - s->wbase) * s->wscale + 1.0;
}

static ed_i32 zfix(double v)
{
    if (v < 1.0)
        return 1;
    if (v > ZMAX + 1.0)
        return (ed_i32)ZMAX + 1;
    return (ed_i32)v;
}

/* All of v worked out once for this frame, however many faces and edges
   use a vertex; the depth range of the picture from it and from the nx
   points x in front of the eye (what a later faces() call draws). */
static void view_all(soft *s, const ed_v3 *v, int nv, const ed_v3 *x,
                     int nx)
{
    const ed_camera *c = s->cam;
    double zmin = 1e300, zmax = -1e300, w0, w1, pad, *q, t[6];
    double gx = c->w + PGUARD, gy = c->h + PGUARD, xm = c->w - 1.0;
    double ym = c->h - 1.0;
    int i;

    if (nv > s->capvv) {
        s->capvv = nv + nv / 2 + 64;
        ed_free(s->vv);
        ed_free(s->vf);
        ed_free(s->vi);
        s->vv = (double *)ed_malloc((size_t)s->capvv * 6 * sizeof(double));
        s->vf = (unsigned char *)ed_malloc((size_t)s->capvv);
        s->vi = (ed_i32 *)ed_malloc((size_t)s->capvv * 3 * sizeof(ed_i32));
    }
    for (i = 0, q = s->vv; i < nv; i++, q += 6) {
        s->vf[i] = (unsigned char)vcalc(s, v[i], q);
        if (q[2] < zmin)
            zmin = q[2];
        if (q[2] > zmax)
            zmax = q[2];
    }
    s->vsrc = v;
    s->vn = nv;
    if (nv == 0)
        zmin = zmax = c->ortho ? 0.0 : c->dist;
    for (i = 0; i < nx; i++)
        if (vcalc(s, x[i], t) && (c->ortho || t[2] >= c->near_d)) {
            if (t[2] < zmin)
                zmin = t[2];
            if (t[2] > zmax)
                zmax = t[2];
        }
    s->among = !c->ortho && zmin < c->near_d;
    if (c->ortho) {
        w0 = -zmax;
        w1 = -zmin;
    } else {
        if (zmin < c->near_d)
            zmin = c->near_d;
        if (zmax < zmin)
            zmax = zmin;
        w0 = 1.0 / zmax;
        w1 = 1.0 / zmin;
    }
    pad = (w1 - w0) * 0.01 + fabs(w1) * 1e-9 + 1e-30;
    s->wbase = w0 - pad;
    s->wscale = ZMAX / (w1 - w0 + 2.0 * pad);
    s->zready = 1;
    /* the pixel and depth of each as whole numbers: an edge between two
       vertices in the view then needs no floating point */
    for (i = 0, q = s->vv; i < nv; i++, q += 6) {
        if (!s->vf[i])
            continue;
        if (q[3] >= -PGUARD && q[3] <= gx && q[4] >= -PGUARD && q[4] <= gy)
            s->vf[i] |= VF_NEAR;
        if (q[3] >= 0.0 && q[3] <= xm && q[4] >= 0.0 && q[4] <= ym) {
            s->vf[i] |= VF_IN;
            s->vi[3 * i] = (ed_i32)q[3];
            s->vi[3 * i + 1] = (ed_i32)q[4];
            s->vi[3 * i + 2] = zfix(zsteps(s, q[5]));
        }
    }
}

/* vertex i of v: from this frame's table, else worked out into tmp;
   *fl gets its VF_FRONT and VF_NEAR */
static const double *vget(soft *s, const ed_v3 *v, int i, double *tmp,
                          int *fl)
{
    const ed_camera *c = s->cam;

    if (v == s->vsrc && i < s->vn) {
        *fl = s->vf[i];
        return s->vv + 6 * i;
    }
    *fl = vcalc(s, v[i], tmp);
    if (*fl && tmp[3] >= -PGUARD && tmp[3] <= c->w + PGUARD &&
        tmp[4] >= -PGUARD && tmp[4] <= c->h + PGUARD)
        *fl |= VF_NEAR;
    return tmp;
}

/* ---- polygons ------------------------------------------------------ */

static void clgrow(soft *s, int n)
{
    if (n <= s->capcl)
        return;
    s->capcl = 2 * n + 16;
    ed_free(s->cl[0]);
    ed_free(s->cl[1]);
    s->cl[0] = (double *)ed_malloc((size_t)s->capcl * 3 * sizeof(double));
    s->cl[1] = (double *)ed_malloc((size_t)s->capcl * 3 * sizeof(double));
}

static int clip1(const double *in, int n, double *out, int max, int k,
                 double side, double lim)
{
    const double *a, *b;
    double da, db, t;
    int i, m = 0, j;

    for (i = 0; i < n; i++) {
        a = in + 3 * i;
        b = in + 3 * ((i + 1) % n);
        da = side * a[k] - lim;
        db = side * b[k] - lim;
        if (m >= max - 1)
            break;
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

static void pxgrow(soft *s, int n)
{
    if (n <= s->cappx)
        return;
    s->cappx = 2 * n + 64;
    s->px = (double *)ed_realloc(s->px, (size_t)s->cappx * 2 *
                                 sizeof(double));
}

/* One loop as pixels, appended to s->px.  Returns points.  Nearly
   always its vertices are in front of the eye and near the view: their
   pixels are in the table.  Else it is clipped here. */
static int loop_pts(soft *s, const ed_pbatch *pb, const int *idx, int n,
                    int at)
{
    const ed_camera *c = s->cam;
    const double *q;
    double *a, *b, *t, tmp[6], gx = c->w + PGUARD, gy = c->h + PGUARD;
    int i, m = n, front;

    pxgrow(s, at + n);
    for (i = 0; i < n; i++) {
        q = vget(s, pb->v, idx[i], tmp, &front);
        if (!(front & VF_NEAR))
            break;
        s->px[2 * (at + i)] = q[3];
        s->px[2 * (at + i) + 1] = q[4];
    }
    if (i == n)
        return n >= 3 ? n : 0;

    clgrow(s, n * 8 + 32);
    a = s->cl[0];
    b = s->cl[1];
    for (i = 0; i < n; i++) {
        q = vget(s, pb->v, idx[i], tmp, &front);
        a[3 * i] = q[0];
        a[3 * i + 1] = q[1];
        a[3 * i + 2] = q[2];
    }
    if (!c->ortho) {
        m = clip1(a, m, b, s->capcl, 2, 1.0, c->near_d);
        t = a;
        a = b;
        b = t;
    }
    for (i = 0; i < m; i++) {
        double sx, sy;

        if (c->ortho) {
            sx = c->w * 0.5 + c->scale * a[3 * i];
            sy = c->h * 0.5 - c->scale * a[3 * i + 1];
        } else {
            sx = c->w * 0.5 + c->focal * a[3 * i] / a[3 * i + 2];
            sy = c->h * 0.5 - c->focal * a[3 * i + 1] / a[3 * i + 2];
        }
        a[3 * i] = sx;
        a[3 * i + 1] = sy;
    }
    m = clip1(a, m, b, s->capcl, 0, 1.0, -PGUARD);
    m = clip1(b, m, a, s->capcl, 0, -1.0, -gx);
    m = clip1(a, m, b, s->capcl, 1, 1.0, -PGUARD);
    m = clip1(b, m, a, s->capcl, 1, -1.0, -gy);
    if (m < 3)
        return 0;
    pxgrow(s, at + m);
    for (i = 0; i < m; i++) {
        s->px[2 * (at + i)] = a[3 * i];
        s->px[2 * (at + i) + 1] = a[3 * i + 1];
    }
    return m;
}

/* ---- depth ----------------------------------------------------------- */

/* v as a whole number, kept inside +- lim */
static ed_i32 ifix(double v, double lim)
{
    return (ed_i32)(v > lim ? lim : v < -lim ? -lim : v);
}

/* the smallest whole number not below v (|v| far inside an int) */
static int iceil(double v)
{
    int i = (int)v;

    return (double)i < v ? i + 1 : i;
}

/* A face's plane in view space (unit n, out of the face's front; then d:
   n.p = d), from its outer loop (Newell).  0 if it has no area. */
static int face_plane(soft *s, const ed_pbatch *pb, const int *idx, int n,
                      double pl[4])
{
    const double *a, *b;
    double ta[6], tb[6], len;
    int i, f;

    pl[0] = pl[1] = pl[2] = 0.0;
    for (i = 0; i < n; i++) {
        a = vget(s, pb->v, idx[i], ta, &f);
        b = vget(s, pb->v, idx[(i + 1) % n], tb, &f);
        pl[0] += (a[1] - b[1]) * (a[2] + b[2]);
        pl[1] += (a[2] - b[2]) * (a[0] + b[0]);
        pl[2] += (a[0] - b[0]) * (a[1] + b[1]);
    }
    len = sqrt(pl[0] * pl[0] + pl[1] * pl[1] + pl[2] * pl[2]);
    if (len <= 0.0)
        return 0;
    /* view space is mirrored (z points away from the viewer): the loop
       turns the other way there, so Newell's sum points inward */
    for (i = 0; i < 3; i++)
        pl[i] /= -len;
    a = vget(s, pb->v, idx[0], ta, &f);
    pl[3] = pl[0] * a[0] + pl[1] * a[1] + pl[2] * a[2];
    return 1;
}

/* 1: the eye sees the face's back */
static int is_back(const soft *s, const double pl[4])
{
    return s->cam->ortho ? pl[2] > 0.0 : pl[3] > 0.0;
}

/* The plane's depth over the screen: w = A x + B y + C at a pixel's
   center (x, y); larger is nearer.  0 if the face is seen edge on. */
static int screen_depth(const soft *s, const double pl[4], double abc[3])
{
    const ed_camera *c = s->cam;
    double cx = c->w * 0.5, cy = c->h * 0.5, f, d;

    if (c->ortho) {
        f = c->scale;
        d = pl[2];
        if (fabs(d) < 1e-9)
            return 0;
        abc[0] = pl[0] / (f * d);
        abc[1] = -pl[1] / (f * d);
        abc[2] = (-pl[0] * cx / f + pl[1] * cy / f - pl[3]) / d;
        return 1;
    }
    f = c->focal;
    d = pl[3];
    if (fabs(d) < 1e-9)
        return 0;
    abc[0] = pl[0] / (f * d);
    abc[1] = -pl[1] / (f * d);
    abc[2] = (pl[2] - pl[0] * cx / f + pl[1] * cy / f) / d;
    return 1;
}

/* A face's plane in view space from its plane in the world (the view
   only turns and moves: three dot products). */
static void view_plane(const soft *s, const double *wp, double pl[4])
{
    const ed_camera *c = s->cam;

    pl[0] = wp[0] * c->right.x + wp[1] * c->right.y + wp[2] * c->right.z;
    pl[1] = wp[0] * c->up.x + wp[1] * c->up.y + wp[2] * c->up.z;
    pl[2] = wp[0] * c->fwd.x + wp[1] * c->fwd.y + wp[2] * c->fwd.z;
    pl[3] = wp[3] - (wp[0] * c->eye.x + wp[1] * c->eye.y +
                     wp[2] * c->eye.z);
}

/* base lit by light_k (AMBIENT .. 1), faded if cls says so */
static unsigned long lit(unsigned long base, double light_k, int cls)
{
    unsigned long sky = rgb_of[ED_COL_SKY];
    int ki = (int)(256.0 * light_k + 0.5);
    int r = (int)((base >> 16) & 0xFF) * ki >> 8;
    int g = (int)((base >> 8) & 0xFF) * ki >> 8;
    int b = (int)(base & 0xFF) * ki >> 8;

    if (r > 255)
        r = 255;
    if (g > 255)
        g = 255;
    if (b > 255)
        b = 255;
    if (cls & ED_FC_FADED) {            /* 0.6 of the way to the sky */
        r = (r * (256 - ED_SW_FADE) +
             (int)((sky >> 16) & 0xFF) * ED_SW_FADE) >> 8;
        g = (g * (256 - ED_SW_FADE) +
             (int)((sky >> 8) & 0xFF) * ED_SW_FADE) >> 8;
        b = (b * (256 - ED_SW_FADE) + (int)(sky & 0xFF) * ED_SW_FADE) >> 8;
    }
    return ((unsigned long)r << 16) | ((unsigned long)g << 8) |
           (unsigned long)b;
}

/* the light on a side whose normal (view space) is n */
static double light_on(const double n[3], int back)
{
    double k = n[0] * light[0] + n[1] * light[1] + n[2] * light[2];

    if (back)
        k = -k;
    return AMBIENT + (1.0 - AMBIENT) * (k > 0.0 ? k : 0.0);
}

/* the color a face shows on the side the eye sees, its material's
   there (mrgb: front and back; NULL the defaults) */
static unsigned long side_base(int back, int style,
                               const unsigned long *mrgb)
{
    if (mrgb != NULL && style == ED_STYLE_SHADED)
        return mrgb[back ? 1 : 0];      /* Monochrome: the defaults */
    return back ? rgb_of[ED_COL_BACKFACE] : FACE_FRONT;
}

/* The flat color of a face: which side the eye sees, its material's
   color there, and the light. */
static unsigned long face_color(const double pl[4], int back, int cls,
                                int style, const unsigned long *mrgb)
{
    if (style == ED_STYLE_HIDDEN)
        return lit(0xFFFFFFUL, 1.0, cls);
    return lit(side_base(back, style, mrgb), light_on(pl, back), cls);
}

/* The colors for backends that draw the same pictures another way
   (r_pex.c): see r_soft.h. */
unsigned long ed_sw_rgb(int col)
{
    return col >= 0 && col < ED_NCOL ? rgb_of[col] : 0UL;
}

unsigned long ed_sw_face_rgb(const double pl[4], int back, int cls,
                             int style, const unsigned long *mrgb)
{
    return face_color(pl, back, cls, style, mrgb);
}

unsigned long ed_sw_corner_rgb(const double n[3], int back, int cls,
                               int style, const unsigned long *mrgb)
{
    return lit(side_base(back, style, mrgb), light_on(n, back), cls);
}

void ed_sw_light(double l[3])
{
    l[0] = light[0];
    l[1] = light[1];
    l[2] = light[2];
}

unsigned long ed_sw_base(int back, int style, const unsigned long *mrgb)
{
    return side_base(back, style, mrgb);
}

/* The paints of a smooth face of color base, from the least light
   (AMBIENT) to the most, in RAMP levels */
static const ed_paint *ramp(soft *s, unsigned long base, int cls)
{
    unsigned long key = (base & 0xFFFFFFUL) |
                        ((cls & ED_FC_FADED) ? 1UL << 24 : 0UL);
    rslot *e = &s->rc[(key ^ (key >> 9) ^ (key >> 17)) & (NRAMP - 1)];
    unsigned long rgb;
    int i, j;

    if (!e->used || e->key != key) {
        for (i = 0; i < RAMP; i++) {
            rgb = lit(base, AMBIENT + (1.0 - AMBIENT) * i / (RAMP - 1),
                      cls);
            if (s->mkpaint != NULL)
                s->mkpaint(s->pctx, rgb, &e->pt[i]);
            else
                for (j = 0; j < 16; j++)
                    e->pt[i].p[j] = (ed_u32)rgb;
        }
        e->key = key;
        e->used = 1;
    }
    return e->pt;
}

/* One span of a face: pixels k0 .. k1 of the row whose depths start at
   zrow and whose pixels start at row, from depth zi by dz a pixel:
   drawn where it is nearer.  The inner loop of Shaded. */
static void span(int bpp, ed_i32 *zrow, unsigned char *row, int k0, int k1,
                 ed_i32 zi, ed_i32 dz, const ed_u32 *pr)
{
    ed_i32 *zp = zrow + k0;
    int k;

    if (bpp == 1) {
        unsigned char *p = row + k0, c[4];

        c[0] = (unsigned char)pr[0];
        c[1] = (unsigned char)pr[1];
        c[2] = (unsigned char)pr[2];
        c[3] = (unsigned char)pr[3];
        for (k = k0; k <= k1; k++, zp++, p++, zi += dz)
            if (zi > *zp) {
                *zp = zi;
                *p = c[k & 3];
            }
    } else if (bpp == 2) {
        ed_u16 *p = (ed_u16 *)(void *)row + k0;

        for (k = k0; k <= k1; k++, zp++, p++, zi += dz)
            if (zi > *zp) {
                *zp = zi;
                *p = (ed_u16)pr[k & 3];
            }
    } else {
        ed_u32 *p = (ed_u32 *)(void *)row + k0;

        for (k = k0; k <= k1; k++, zp++, p++, zi += dz)
            if (zi > *zp) {
                *zp = zi;
                *p = pr[k & 3];
            }
    }
}

/* The edges of loops lo[0..nl-1] (start, count) of s->px, for the rows
   inside the view, into s->se; with abc (the face's depth over the
   screen, in the buffer's steps), the depth along them.
   An edge always runs from its upper end, whichever way its loop goes:
   two faces that share it then get the very same pixels on it, and no
   gap between them.  Returns how many; the rows they span in *ya, *yb. */
static int edges(soft *s, const int *lo, int nl, const double *abc,
                 int *ya, int *yb)
{
    struct sedge *e;
    const double *a, *b, *t;
    double slope, xs;
    int l, i, n = 0, r0, r1;

    for (l = 0; l < nl; l++)
        n += lo[2 * l + 1];
    if (n > s->capse) {
        s->capse = n + 32;
        ed_free(s->se);
        s->se = (struct sedge *)ed_malloc((size_t)s->capse *
                                          sizeof(struct sedge));
    }
    n = 0;
    *ya = s->h;
    *yb = -1;
    for (l = 0; l < nl; l++)
        for (i = 0; i < lo[2 * l + 1]; i++) {
            a = s->px + 2 * (lo[2 * l] + i);
            b = s->px + 2 * (lo[2 * l] + (i + 1) % lo[2 * l + 1]);
            if (a[1] > b[1]) {
                t = a;
                a = b;
                b = t;
            }
            /* the rows whose centers lie in [a.y, b.y) */
            r0 = iceil(a[1] - 0.5);
            r1 = iceil(b[1] - 0.5) - 1;
            if (r0 < 0)
                r0 = 0;
            if (r1 > s->h - 1)
                r1 = s->h - 1;
            if (r0 > r1)
                continue;
            e = &s->se[n++];
            slope = (b[0] - a[0]) / (b[1] - a[1]);
            xs = a[0] + (r0 + 0.5 - a[1]) * slope;
            e->y0 = r0;
            e->y1 = r1;
            e->x = ifix(xs * 65536.0, 1073741824.0);
            e->dx = ifix(slope * 65536.0, 1073741824.0);
            if (abc != NULL) {          /* abc: depth in the buffer's steps */
                e->z = ifix(abc[0] * xs + abc[1] * (r0 + 0.5) + abc[2],
                            1073741824.0);
                e->dz = ifix(abc[0] * slope + abc[1], ZMAX);
            } else {
                e->z = e->dz = 0;
            }
            if (r0 < *ya)
                *ya = r0;
            if (r1 > *yb)
                *yb = r1;
        }
    return n;
}

/* Fill loops lo[0..nl-1] (start, count) of s->px, even-odd.  mode 0: a
   face, drawn where it is nearer; 1: the selection stipple, on its dots
   ((0,0) and (2,2) of each 4 x 4 cell), where the face is the surface
   shown; 2: the stipple with no depth (Wireframe); 3: see-through, every
   other pixel (a checkerboard) where it is nearer, no depth written. */
static void fill_poly(soft *s, const int *lo, int nl, const ed_paint *pt,
                      const double *abc, int mode)
{
    struct sedge *e, *e1;
    ed_i32 xs[256], zs[256], dz = 0, x, z, zi, df, m, ad, f, *zp;
    int yy, i, j, n, k, kmin, kmax, ya, yb, ph;
    int bx0 = s->w, bx1 = -1, by0 = s->h, by1 = -1;
    double sabc[3];
    ed_i32 *zrow;
    unsigned char *prow;

    if (mode != 2) {                    /* the plane in depth steps */
        sabc[0] = abc[0] * s->wscale;
        sabc[1] = abc[1] * s->wscale;
        sabc[2] = (abc[2] - s->wbase) * s->wscale + 1.0;
        dz = ifix(sabc[0] < 0.0 ? sabc[0] - 0.5 : sabc[0] + 0.5, ZMAX);
    }
    n = edges(s, lo, nl, mode == 2 ? NULL : sabc, &ya, &yb);
    if (n == 0)
        return;
    e1 = s->se + n;
    ad = dz < 0 ? -dz : dz;
    zrow = s->zb != NULL ? s->zb + (long)ya * s->w : NULL;
    prow = s->cur + (long)ya * s->stride;
    for (yy = ya; yy <= yb; yy++, prow += s->stride) {
        if (yy > ya && zrow != NULL)
            zrow += s->w;
        /* the crossings of this row, sorted; each edge on to the next */
        n = 0;
        for (e = s->se; e < e1; e++) {
            if (yy < e->y0 || yy > e->y1)
                continue;
            x = e->x;
            z = e->z;
            e->x += e->dx;
            e->z += e->dz;
            if (n >= 256)
                continue;
            for (j = n; j > 0 && xs[j - 1] > x; j--) {
                xs[j] = xs[j - 1];
                zs[j] = zs[j - 1];
            }
            xs[j] = x;
            zs[j] = z;
            n++;
        }
        if ((mode == 1 || mode == 2) && (yy & 1))
            continue;
        for (i = 0; i + 1 < n; i += 2) {
            /* the pixels whose centers lie in [xs[i], xs[i + 1]) */
            if (xs[i + 1] <= 32768)
                continue;
            kmin = xs[i] <= 32768 ? 0 : (int)((xs[i] + 32767) >> 16);
            kmax = (int)((xs[i + 1] + 32767) >> 16) - 1;
            if (kmax > s->w - 1)
                kmax = s->w - 1;
            if (kmin > kmax)
                continue;
            /* the depth at the first pixel: on from the crossing */
            df = ((ed_i32)kmin << 16) + 32768 - xs[i];
            if (mode == 2) {
                zi = 0;
            } else if (df >= 0 && df < 65536) {
                f = df >> 1;
                m = f * (ad >> 15) + ((f * (ad & 0x7FFF)) >> 15);
                zi = zs[i] + (dz < 0 ? -m : m);
            } else {                    /* the crossing is off the view */
                zi = ifix((double)zs[i] + (double)df * dz / 65536.0,
                          1073741824.0);
            }
            if (mode == 0) {
                span(s->bpp, zrow, prow, kmin, kmax, zi, dz,
                     pt->p + ((yy & 3) << 2));
            } else if (mode == 5) {
                /* smooth: the light level of each pixel from the plane
                   fitted to the corners' (s->la, lb, lc), in 24.8 */
                double lv = s->la * (kmin + 0.5) + s->lb * (yy + 0.5) +
                            s->lc;
                ed_i32 li, ld = (ed_i32)(s->la * 256.0);

                if (lv < -65536.0)
                    lv = -65536.0;
                else if (lv > 65536.0)
                    lv = 65536.0;
                li = (ed_i32)(lv * 256.0) + 128;
                for (k = kmin, zp = zrow + k; k <= kmax;
                     k++, zp++, zi += dz, li += ld)
                    if (zi > *zp) {
                        *zp = zi;
                        j = li < 0 ? 0 : (int)(li >> 8);
                        if (j > RAMP - 1)
                            j = RAMP - 1;
                        store(s, prow + (long)k * s->bpp,
                              s->rp[j].p[((yy & 3) << 2) | (k & 3)]);
                    }
            } else if (mode == 3 || mode == 4) {
                /* the paint's columns at half speed: every cell of a
                   dither shows, not only the half on the checkerboard;
                   4 (X-ray) keeps the depth of what it draws */
                k = kmin + ((kmin + yy) & 1);
                zi += (k - kmin) * dz;
                for (zp = zrow + k; k <= kmax; k += 2, zp += 2,
                     zi += 2 * dz)
                    if (zi > *zp) {
                        if (mode == 4)
                            *zp = zi;
                        store(s, prow + (long)k * s->bpp,
                              pt->p[((yy & 3) << 2) | ((k >> 1) & 3)]);
                    }
            } else {
                ph = (yy & 3) == 0 ? 0 : 2;
                k = kmin + ((ph - kmin) & 3);
                zi += (k - kmin) * dz;
                zp = zrow != NULL ? zrow + k : NULL;
                for (; k <= kmax; k += 4, zi += 4 * dz) {
                    if (mode == 2 || zi + ZSAME >= *zp)
                        PUT(s, k, yy, pt);
                    if (zp != NULL)
                        zp += 4;
                }
            }
            if (kmin < bx0)
                bx0 = kmin;
            if (kmax > bx1)
                bx1 = kmax;
            if (yy < by0)
                by0 = yy;
            by1 = yy;
        }
    }
    if (mode != 2 && bx1 >= bx0 && by1 >= by0)
        touch(s, bx0, by0, bx1, by1);
}

/* Polygon p (its first index at idx[off], nidx of them) is smooth:
   the light level (0 .. RAMP - 1) at its corners, from their normals,
   on its back or front, fitted by a plane over the screen into s->la,
   lb, lc (least squares).  0 if a corner is behind the eye. */
static int smooth_fit(soft *s, const ed_pbatch *pb, int off, int nidx,
                      int back)
{
    const ed_camera *c = s->cam;
    double q[6], nv[3], *xs, sx = 0, sy = 0, sl = 0, mx, my, ml;
    double xx = 0, xy = 0, yy = 0, xl = 0, yl = 0, dx, dy, dl, det;
    const double *n;
    int j;

    if (nidx < 1)
        return 0;
    clgrow(s, nidx);                    /* x y level each, in cl[0] */
    xs = s->cl[0];
    for (j = 0; j < nidx; j++) {
        if (!vcalc(s, pb->v[pb->idx[off + j]], q))
            return 0;
        n = pb->vn + 3 * (off + j);
        nv[0] = n[0] * c->right.x + n[1] * c->right.y + n[2] * c->right.z;
        nv[1] = n[0] * c->up.x + n[1] * c->up.y + n[2] * c->up.z;
        nv[2] = n[0] * c->fwd.x + n[1] * c->fwd.y + n[2] * c->fwd.z;
        xs[3 * j] = q[3];
        xs[3 * j + 1] = q[4];
        xs[3 * j + 2] = (light_on(nv, back) - AMBIENT) / (1.0 - AMBIENT) *
                        (RAMP - 1);
        sx += q[3];
        sy += q[4];
        sl += xs[3 * j + 2];
    }
    mx = sx / nidx;
    my = sy / nidx;
    ml = sl / nidx;
    for (j = 0; j < nidx; j++) {
        dx = xs[3 * j] - mx;
        dy = xs[3 * j + 1] - my;
        dl = xs[3 * j + 2] - ml;
        xx += dx * dx;
        xy += dx * dy;
        yy += dy * dy;
        xl += dx * dl;
        yl += dy * dl;
    }
    det = xx * yy - xy * xy;
    if (nidx < 3 || det <= 1e-9 * (xx + yy) * (xx + yy)) {
        s->la = s->lb = 0.0;
    } else {
        s->la = (xl * yy - yl * xy) / det;
        s->lb = (yl * xx - xl * xy) / det;
    }
    /* steeper than 16 levels a pixel: a sliver; keep the sums small */
    if (s->la > 16.0 || s->la < -16.0 || s->lb > 16.0 || s->lb < -16.0)
        s->la = s->lb = 0.0;
    s->lc = ml - s->la * mx - s->lb * my;
    return 1;
}

/* the loops of the polygon whose first loop length is llen[k] and whose
   first index is idx[off], as pixels in s->px: s->lo gets (start, count)
   of each.  Returns how many. */
static int poly_loops(soft *s, const ed_pbatch *pb, int p, int k, int off)
{
    int l, n, m, at = 0, nl = 0;

    if (pb->nloop[p] > s->caplo) {
        s->caplo = pb->nloop[p] + 16;
        ed_free(s->lo);
        s->lo = (int *)ed_malloc((size_t)s->caplo * 2 * sizeof(int));
    }
    for (l = 0; l < pb->nloop[p]; l++, k++) {
        n = pb->llen[k];
        m = loop_pts(s, pb, pb->idx + off, n, at);
        off += n;
        if (m >= 3) {
            s->lo[2 * nl] = at;
            s->lo[2 * nl + 1] = m;
            nl++;
            at += m;
        }
    }
    return nl;
}

/* A later faces() batch of the frame (the scale figure): see-through,
   in the first batch's depth range, each polygon in its own flat color
   (white in Hidden Line), and nothing of the first batch's data
   changed. */
static void more_faces(soft *s, const ed_pbatch *pb)
{
    double pl[4], abc[3];
    unsigned long rgb;
    int p, l, k = 0, off = 0, nl, k0, off0;

    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!face_plane(s, pb, pb->idx + off0, pb->llen[k0], pl) ||
            !screen_depth(s, pl, abc))
            continue;
        nl = poly_loops(s, pb, p, k0, off0);
        if (nl <= 0)
            continue;
        rgb = s->style == ED_STYLE_HIDDEN || pb->rgb == NULL ? FACE_FRONT
                                                             : pb->rgb[p];
        fill_poly(s, s->lo, nl, paint(s, rgb), abc, 3);
    }
}

static void sw_faces(ed_backend *b, const ed_pbatch *pb)
{
    soft *s = (soft *)b;
    double abc[3], *pl;
    const unsigned long *mr;
    int p, l, k = 0, off = 0, nl, pass, *fo, cls, back, nidx;

    if (!s->depth || pb == NULL)
        return;
    if (s->zready) {
        more_faces(s, pb);
        return;
    }
    view_all(s, pb->v, pb->nv, pb->xv, pb->nxv);
    if (pb->np <= 0)
        return;
    if (pb->np > s->capfo) {
        s->capfo = pb->np + pb->np / 2 + 64;
        ed_free(s->fo);
        ed_free(s->fpl);
        s->fo = (int *)ed_malloc((size_t)s->capfo * 3 * sizeof(int));
        s->fpl = (double *)ed_malloc((size_t)s->capfo * 4 * sizeof(double));
    }
    /* per polygon: where its loops start, its plane, and which side
       the eye sees (2: not drawn, no area; 3: not drawn, the far side
       of a solid) */
    s->nfo = pb->np;
    for (p = 0, fo = s->fo, pl = s->fpl; p < pb->np; p++, fo += 3, pl += 4) {
        fo[0] = k;
        fo[1] = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (pb->pl != NULL)
            view_plane(s, pb->pl + 4 * p, pl);
        else if (!face_plane(s, pb, pb->idx + fo[1], pb->llen[fo[0]], pl)) {
            fo[2] = 2;
            continue;
        }
        back = is_back(s, pl);
        cls = pb->cls != NULL ? pb->cls[p] : 0;
        fo[2] = !s->among && !s->xray &&
                (cls & (back ? ED_FC_CULLB : ED_FC_CULLF)) ? 3 : back;
    }
    /* the faces turned to the eye, then the others: most of those are
       hidden, and fail the depth test without a write */
    for (pass = 0; pass < 2; pass++)
        for (p = 0, fo = s->fo, pl = s->fpl; p < pb->np;
             p++, fo += 3, pl += 4) {
            if (fo[2] != pass || !screen_depth(s, pl, abc))
                continue;
            nl = poly_loops(s, pb, p, fo[0], fo[1]);
            if (nl <= 0)
                continue;
            cls = pb->cls != NULL ? pb->cls[p] : 0;
            mr = pb->mrgb != NULL ? pb->mrgb + 2 * p : NULL;
            for (l = 0, nidx = 0; l < pb->nloop[p]; l++)
                nidx += pb->llen[fo[0] + l];
            if ((cls & ED_FC_SMOOTH) && pb->vn != NULL && !s->xray &&
                (b->style == ED_STYLE_SHADED || b->style == ED_STYLE_MONO)
                && smooth_fit(s, pb, fo[1], nidx, pass)) {
                s->rp = ramp(s, side_base(pass, b->style, mr), cls);
                fill_poly(s, s->lo, nl, s->rp, abc, 5);
            } else {
                fill_poly(s, s->lo, nl, paint(s, face_color(pl, pass, cls,
                                                            b->style, mr)),
                          abc, s->xray ? 4 : 0);
            }
        }
}

static void sw_polys(ed_backend *b, const ed_pbatch *pb)
{
    soft *s = (soft *)b;
    double pl[4], abc[3];
    int p, l, k = 0, off = 0, nl, k0, off0;

    if (pb == NULL || pb->np <= 0)
        return;
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        nl = poly_loops(s, pb, p, k0, off0);
        if (nl > 0 && !s->depth)
            fill_poly(s, s->lo, nl, paint(s, rgb_of[pb->color]), NULL, 2);
        else if (nl > 0 && s->zready &&
                 face_plane(s, pb, pb->idx + off0, pb->llen[k0], pl) &&
                 screen_depth(s, pl, abc))
            fill_poly(s, s->lo, nl, paint(s, rgb_of[pb->color]), abc, 1);
    }
}

/* 1: at (x, y) a line of depth zi is behind every surface in the 3 x 3
   pixels around */
static int behind(const soft *s, int x, int y, ed_i32 zi)
{
    const ed_i32 *zp = s->zb + (long)y * s->w + x;
    int i, j;

    zi += ZEDGE;
    if (zi >= *zp)
        return 0;                       /* the usual case: one read */
    if (x > 0 && y > 0 && x < s->w - 1 && y < s->h - 1) {
        zp -= s->w + 1;
        for (j = 0; j < 3; j++, zp += s->w)
            if (zi >= zp[0] || zi >= zp[1] || zi >= zp[2])
                return 0;
        return 1;
    }
    for (j = -1; j <= 1; j++)
        for (i = -1; i <= 1; i++) {
            if (x + i < 0 || y + j < 0 || x + i >= s->w || y + j >= s->h)
                continue;
            if (zi >= s->zb[(long)(y + j) * s->w + x + i])
                return 0;
        }
    return 1;
}

/* Pixels (ix, iy) to (ix1, iy1), each shown where it is not behind
   every surface around it.  The depth, in whole numbers: steps ka .. kb
   go from zka to zkb; before them it is zc0, after them zc1.  No
   multiply in the loop: the pixel, its depth and its tile are kept as
   pointers that step along. */
static void zrun(soft *s, int ix, int iy, int ix1, int iy1, int ka, int kb,
                 ed_i32 zc0, ed_i32 zc1, ed_i32 zka, ed_i32 zkb,
                 const ed_paint *pt, int dash, int width)
{
    int adx = ix1 > ix ? ix1 - ix : ix - ix1;
    int ady = iy1 > iy ? iy1 - iy : iy - iy1;
    int sx = ix1 > ix ? 1 : -1, sy = iy1 > iy ? 1 : -1;
    int steps = adx > ady ? adx : ady, k, i, j, r0, r1, e = 0;
    int n2, zq = 0, zr = 0, ze = 0, zs = 1, bpp = s->bpp;
    int tx = -1, ty = -1, zstep;
    long pdx = (long)sx * bpp, pdy = (long)sy * s->stride, zdy = (long)sy * s->w;
    ed_i32 zi = 0, zt;
    const ed_i32 *zp = s->zb + (long)iy * s->w + ix;
    unsigned char *pp = s->cur + (long)iy * s->stride + (long)ix * bpp;
    unsigned char *tp = s->td;
    ed_u32 v;

    if (kb > steps)
        kb = steps;
    n2 = kb - ka;
    if (n2 > 0) {
        zq = zkb - zka;
        zs = zq < 0 ? -1 : 1;
        zq = zq < 0 ? -zq : zq;
        zr = zq % n2;
        zq = zq / n2;
    }
    zstep = zs * zq;
    if (width < 1)
        width = 1;
    r0 = -(width - 1) / 2;
    r1 = r0 + width;
    for (k = 0; k <= steps; k++) {
        if (k < ka) {
            zi = zc0;
        } else if (k > kb) {
            zi = zc1;
        } else if (k == ka) {
            zi = zka;
        } else {
            zi += zstep;
            ze += zr;
            if (ze >= n2) {
                zi += zs;
                ze -= n2;
            }
        }
        zt = zi + ZEDGE;
        if ((dash == ED_DASH_SOLID || dash_on(dash, k)) &&
            (s->xray || zt >= *zp || !behind(s, ix, iy, zi) ||
             (s->lback && dash_on(ED_DASH_SHORT, k)))) {
            if ((ix >> TSHIFT) != tx || (iy >> TSHIFT) != ty) {
                tx = ix >> TSHIFT;      /* another tile */
                ty = iy >> TSHIFT;
                tp = s->td + ty * s->tw + tx;
            }
            if (width == 1) {
                v = pt->p[((iy & 3) << 2) | (ix & 3)];
                if (bpp == 1)
                    *pp = (unsigned char)v;
                else if (bpp == 2)
                    *(ed_u16 *)(void *)pp = (ed_u16)v;
                else
                    *(ed_u32 *)(void *)pp = v;
                *tp = 1;
            } else {
                for (i = r0; i < r1; i++)
                    for (j = r0; j < r1; j++)
                        put(s, ix + i, iy + j, pt);
                touch(s, ix + r0 < 0 ? 0 : ix + r0, iy + r0 < 0 ? 0 : iy + r0,
                      ix + r1 >= s->w ? s->w - 1 : ix + r1,
                      iy + r1 >= s->h ? s->h - 1 : iy + r1);
            }
        }
        /* the next pixel */
        if (adx >= ady) {
            ix += sx;
            zp += sx;
            pp += pdx;
            e += ady;
            if (2 * e >= adx && adx > 0) {
                iy += sy;
                zp += zdy;
                pp += pdy;
                e -= adx;
            }
        } else {
            iy += sy;
            zp += zdy;
            pp += pdy;
            e += adx;
            if (2 * e >= ady) {
                ix += sx;
                zp += sx;
                pp += pdx;
                e -= ady;
            }
        }
    }
}

/* A line from (x0, y0) at depth w0 to (x1, y1) at w1: cut to the view,
   then zrun.  (Edges between two vertices in the view skip this: see
   sw_lines.) */
static void zline(soft *s, double x0, double y0, double w0, double x1,
                  double y1, double w1, const ed_paint *pt, int dash,
                  int width)
{
    double xm = s->w - 1.0, ym = s->h - 1.0, t0 = 0.0, t1 = 1.0;
    double dx = x1 - x0, dy = y1 - y0, p[4], q[4], t, u, za, zb, zd;
    int i, ix, iy, ix1, iy1, adx, ady, steps, ka, kb;
    ed_i32 zc0, zc1, zka, zkb;

    if (x0 < 0.0 || x0 > xm || y0 < 0.0 || y0 > ym || x1 < 0.0 ||
        x1 > xm || y1 < 0.0 || y1 > ym) {
        p[0] = -dx; q[0] = x0;
        p[1] = dx;  q[1] = xm - x0;
        p[2] = -dy; q[2] = y0;
        p[3] = dy;  q[3] = ym - y0;
        for (i = 0; i < 4; i++) {
            if (p[i] == 0.0) {
                if (q[i] < 0.0)
                    return;
                continue;
            }
            t = q[i] / p[i];
            if (p[i] < 0.0) {
                if (t > t1)
                    return;
                if (t > t0)
                    t0 = t;
            } else {
                if (t < t0)
                    return;
                if (t < t1)
                    t1 = t;
            }
        }
    }
    /* pixel k spans k .. k + 1, as for faces (centers at k + 0.5):
       else the line and a face's border differ by half a pixel, and the
       face shows past the line at each step */
    ix = (int)(x0 + t0 * dx);
    iy = (int)(y0 + t0 * dy);
    ix1 = (int)(x0 + t1 * dx);
    iy1 = (int)(y0 + t1 * dy);
    ix = ix < 0 ? 0 : ix >= s->w ? s->w - 1 : ix;
    iy = iy < 0 ? 0 : iy >= s->h ? s->h - 1 : iy;
    ix1 = ix1 < 0 ? 0 : ix1 >= s->w ? s->w - 1 : ix1;
    iy1 = iy1 < 0 ? 0 : iy1 >= s->h ? s->h - 1 : iy1;
    adx = ix1 > ix ? ix1 - ix : ix - ix1;
    ady = iy1 > iy ? iy1 - iy : iy - iy1;
    steps = adx > ady ? adx : ady;

    /* Steps ka .. kb are inside the picture's depth range (all of them
       for the model's edges); before and after (an axis, a guide), the
       depth stays at the range's end. */
    za = zsteps(s, w0 + t0 * (w1 - w0));
    zb = zsteps(s, w0 + t1 * (w1 - w0));
    zc0 = zka = zfix(za);
    zc1 = zkb = zfix(zb);
    ka = 0;
    kb = steps;
    if (steps > 0 && (za < 1.0 || za > ZMAX + 1.0 || zb < 1.0 ||
                      zb > ZMAX + 1.0)) {
        zd = (zb - za) / steps;
        if (zd == 0.0) {
            kb = -1;
        } else {
            t = (1.0 - za) / zd;
            u = (ZMAX + 1.0 - za) / zd;
            if (t > u) {
                double tmp = t;

                t = u;
                u = tmp;
            }
            ka = t <= 0.0 ? 0 : t >= steps ? steps + 1 : iceil(t);
            kb = u >= steps ? steps : u < 0.0 ? -1 : (int)u;
            if (ka <= kb) {
                zka = zfix(za + ka * zd);
                zkb = zfix(za + kb * zd);
            }
        }
    }
    zrun(s, ix, iy, ix1, iy1, ka, kb, zc0, zc1, zka, zkb, pt, dash, width);
}

/* an edge between two vertices (vcalc's six numbers each), depth tested */
static void depth_edge(soft *s, const double *a, int fa, const double *b,
                       int fb, const ed_paint *pt, int dash, int width)
{
    const ed_camera *c = s->cam;
    double m[3], t, w;
    int i;

    if (fa && fb) {
        zline(s, a[3], a[4], a[5], b[3], b[4], b[5], pt, dash, width);
        return;
    }
    if (!fa && !fb)
        return;
    /* one end behind the eye: cut at the near plane */
    t = (c->near_d - a[2]) / (b[2] - a[2]);
    for (i = 0; i < 3; i++)
        m[i] = a[i] + t * (b[i] - a[i]);
    w = 1.0 / m[2];
    m[0] = c->w * 0.5 + c->focal * m[0] * w;
    m[1] = c->h * 0.5 - c->focal * m[1] * w;
    if (fa)
        zline(s, a[3], a[4], a[5], m[0], m[1], w, pt, dash, width);
    else
        zline(s, m[0], m[1], w, b[3], b[4], b[5], pt, dash, width);
}

static int sw_lines(ed_backend *b, const ed_lbatch *lb)
{
    soft *s = (soft *)b;
    const ed_camera *c = s->cam;
    const ed_paint *pt;
    const double *pa, *pb;
    const ed_i32 *za, *zb;
    double va[6], vb[6], o[4];
    int i, fa, fb, ia, ib;

    if (lb->ne <= 0)
        return 1;
    if (s->depth) {
        if (!s->zready)
            view_all(s, NULL, 0, NULL, 0);  /* no faces: any range */
        pt = paint(s, rgb_of[lb->color]);
        s->lback = s->back && lb->dash == ED_DASH_SOLID &&
                   (lb->color == ED_COL_EDGE || lb->color == ED_COL_SELECT);
        for (i = 0; i < lb->ne; i++) {
            /* between two faces on the far side of a solid: hidden */
            if (lb->ef != NULL && s->nfo > 0 && !s->xray && !s->lback) {
                ia = lb->ef[2 * i];
                ib = lb->ef[2 * i + 1];
                if (ia >= 0 && ib >= 0 && ia < s->nfo && ib < s->nfo &&
                    s->fo[3 * ia + 2] == 3 && s->fo[3 * ib + 2] == 3)
                    continue;
            }
            ia = lb->e[2 * i];
            ib = lb->e[2 * i + 1];
            if (lb->v == s->vsrc && ia < s->vn && ib < s->vn &&
                (s->vf[ia] & s->vf[ib] & VF_IN)) {
                /* both ends in the view: whole numbers only */
                za = s->vi + 3 * ia;
                zb = s->vi + 3 * ib;
                zrun(s, za[0], za[1], zb[0], zb[1], 0, 32767, za[2], zb[2],
                     za[2], zb[2], pt, lb->dash, lb->width);
                continue;
            }
            pa = vget(s, lb->v, ia, va, &fa);
            pb = vget(s, lb->v, ib, vb, &fb);
            depth_edge(s, pa, fa & VF_FRONT, pb, fb & VF_FRONT, pt, lb->dash,
                       lb->width);
        }
        return 1;
    }
    for (i = 0; i < lb->ne; i++) {
        ed_cam_to_view(c, lb->v[lb->e[2 * i]], va);
        ed_cam_to_view(c, lb->v[lb->e[2 * i + 1]], vb);
        if (ed_cam_seg_view(c, va, vb, o))
            line(s, ipx(o[0]), ipx(o[1]), ipx(o[2]), ipx(o[3]),
                 rgb_of[lb->color], lb->dash, lb->width);
    }
    return 1;
}

/* ---- overlays ------------------------------------------------------ */

static void glyph(soft *s, const ed_oitem *o)
{
    ed_paint fg = *paint(s, rgb_of[o->color]);
    ed_paint ink = *paint(s, rgb_of[ED_COL_EDGE]);
    unsigned long inkc = rgb_of[ED_COL_EDGE];
    int r = GLYPH, cx = o->x0, cy = o->y0, x, y, d;

    switch (o->shape) {
    case ED_GL_SQUARE:
        rect_fill(s, cx - r, cy - r, cx + r + 1, cy + r + 1,
                  rgb_of[o->color]);
        line(s, cx - r, cy - r, cx + r, cy - r, inkc, 0, 1);
        line(s, cx + r, cy - r, cx + r, cy + r, inkc, 0, 1);
        line(s, cx + r, cy + r, cx - r, cy + r, inkc, 0, 1);
        line(s, cx - r, cy + r, cx - r, cy - r, inkc, 0, 1);
        break;
    case ED_GL_DIAMOND:
        for (y = -r - 1; y <= r + 1; y++)
            for (x = -r - 1; x <= r + 1; x++) {
                d = (x < 0 ? -x : x) + (y < 0 ? -y : y);
                if (d <= r + 1)
                    put(s, cx + x, cy + y, d == r + 1 ? &ink : &fg);
            }
        break;
    case ED_GL_CROSS:
        line(s, cx - r, cy - r, cx + r, cy + r, rgb_of[o->color], 0, 2);
        line(s, cx - r, cy + r, cx + r, cy - r, rgb_of[o->color], 0, 2);
        break;
    default:
        for (y = -r - 1; y <= r + 1; y++)
            for (x = -r - 1; x <= r + 1; x++) {
                d = x * x + y * y;
                if (d <= r * r)
                    put(s, cx + x, cy + y, &fg);
                else if (d <= (r + 1) * (r + 1))
                    put(s, cx + x, cy + y, &ink);
            }
        break;
    }
}

/* a tooltip box: no font here, so a box as wide as the text would be */
static void tip(soft *s, const ed_oitem *o)
{
    int tw, bx = o->x0, by = o->y0;

    if (o->text == NULL || o->text[0] == '\0')
        return;
    tw = (int)strlen(o->text) * TIP_W + 6;
    if (bx + tw > s->w)
        bx = s->w - tw - 1;
    if (by + TIP_H > s->h)
        by = s->h - TIP_H - 1;
    rect_fill(s, bx, by, bx + tw, by + TIP_H, rgb_of[ED_COL_TIP]);
    line(s, bx, by, bx + tw, by, rgb_of[ED_COL_EDGE], 0, 1);
    line(s, bx + tw, by, bx + tw, by + TIP_H, rgb_of[ED_COL_EDGE], 0, 1);
    line(s, bx + tw, by + TIP_H, bx, by + TIP_H, rgb_of[ED_COL_EDGE], 0, 1);
    line(s, bx, by + TIP_H, bx, by, rgb_of[ED_COL_EDGE], 0, 1);
    /* grey bars where the words would be */
    rect_fill(s, bx + 3, by + 6, bx + tw - 3, by + 9, rgb_of[ED_COL_GUIDE]);
}

static void sw_compose(ed_backend *b, const ed_oitem *o, int n)
{
    soft *s = (soft *)b;
    long sz = (long)s->stride * s->h;
    int i, x0, y0, x1, y1;
    unsigned long rgb;

    if (s->out == NULL || s->outsz != sz) {
        ed_free(s->out);
        s->out = (unsigned char *)ed_malloc((size_t)sz);
        s->outsz = sz;
    }
    memcpy(s->out, s->mod, (size_t)sz);
    s->cur = s->out;
    for (i = 0; i < n; i++) {
        rgb = rgb_of[o[i].color];
        switch (o[i].kind) {
        case ED_OV_GLYPH:
            glyph(s, &o[i]);
            break;
        case ED_OV_TEXT:
            tip(s, &o[i]);
            break;
        case ED_OV_RECT:
            x0 = o[i].x0 < o[i].x1 ? o[i].x0 : o[i].x1;
            y0 = o[i].y0 < o[i].y1 ? o[i].y0 : o[i].y1;
            x1 = o[i].x0 < o[i].x1 ? o[i].x1 : o[i].x0;
            y1 = o[i].y0 < o[i].y1 ? o[i].y1 : o[i].y0;
            line(s, x0, y0, x1, y0, rgb, o[i].dash, o[i].width);
            line(s, x1, y0, x1, y1, rgb, o[i].dash, o[i].width);
            line(s, x1, y1, x0, y1, rgb, o[i].dash, o[i].width);
            line(s, x0, y1, x0, y0, rgb, o[i].dash, o[i].width);
            break;
        default:
            line(s, o[i].x0, o[i].y0, o[i].x1, o[i].y1, rgb, o[i].dash,
                 o[i].width);
            break;
        }
    }
    s->cur = s->mod;
}

static void sw_present(ed_backend *b)
{
    ED_UNUSED(b);
}

static void sw_expose(ed_backend *b, int x, int y, int w, int h)
{
    ED_UNUSED(b);
    ED_UNUSED(x);
    ED_UNUSED(y);
    ED_UNUSED(w);
    ED_UNUSED(h);
}

static void sw_close(ed_backend *b)
{
    soft *s = (soft *)b;

    release(s);
    ed_free(s->cl[0]);
    ed_free(s->cl[1]);
    ed_free(s->px);
    ed_free(s->lo);
    ed_free(s->vv);
    ed_free(s->vf);
    ed_free(s->vi);
    ed_free(s->fo);
    ed_free(s->fpl);
    ed_free(s->se);
    ed_free(s);
}

ed_backend *ed_sw_create(int w, int h)
{
    soft *s = (soft *)ed_calloc(1, sizeof *s);

    s->b.name = "soft";
    s->b.resize = sw_resize;
    s->b.begin = sw_begin;
    s->b.faces = sw_faces;
    s->b.polys = sw_polys;
    s->b.lines = sw_lines;
    s->b.compose = sw_compose;
    s->b.present = sw_present;
    s->b.expose = sw_expose;
    s->b.close = sw_close;
    s->bpp = 4;
    sw_resize(&s->b, w, h);
    return &s->b;
}

const unsigned char *ed_sw_pixels(ed_backend *b, int *w, int *h)
{
    soft *s = (soft *)b;
    const unsigned char *src = s->out != NULL ? s->out : s->mod;
    unsigned char *d;
    ed_u32 v;
    int x, y;

    *w = s->w;
    *h = s->h;
    if (s->rgb == NULL)
        s->rgb = (unsigned char *)ed_calloc((size_t)s->w * s->h, 3);
    if (s->bpp != 4)
        return s->rgb;                  /* not the default format */
    for (y = 0, d = s->rgb; y < s->h; y++)
        for (x = 0; x < s->w; x++, d += 3) {
            v = ((const ed_u32 *)(const void *)(src + (long)y * s->stride))
                [x];
            d[0] = (unsigned char)((v >> 16) & 0xFF);
            d[1] = (unsigned char)((v >> 8) & 0xFF);
            d[2] = (unsigned char)(v & 0xFF);
        }
    return s->rgb;
}

int ed_sw_write_ppm(ed_backend *b, const char *path)
{
    const unsigned char *rgb;
    FILE *f = fopen(path, "wb");
    size_t n;
    int w, h;

    if (f == NULL)
        return 0;
    rgb = ed_sw_pixels(b, &w, &h);
    n = (size_t)w * h * 3;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    if (fwrite(rgb, 1, n, f) != n) {
        fclose(f);
        return 0;
    }
    return fclose(f) == 0;
}
