/*
 * r_sgi.c - the SGI backend (see r_sgi.h).
 *
 * A frame: begin() picks OpenGL (every style but X-ray and Back Edges)
 * or r_xwire.c; faces(), polys() and lines() go to the one picked;
 * compose() draws the overlays into the overlay window; present()
 * swaps OpenGL's back buffer to the front (or lets r_xwire.c put its
 * image on the window).  A frame of overlays only is compose() and
 * present() with nothing drawn: only the overlay planes change.
 *
 * The overlays are drawn into a Pixmap of the overlay's depth and
 * copied to the window, the box where they were and the box where they
 * are, so they never show half drawn.  The overlay window takes no
 * input: the pointer's events go through to the viewport window under
 * it, and its cursor is the viewport's.
 *
 * Expose: OpenGL's picture is not kept anywhere but on the screen, so
 * the view is drawn again (stale); the overlays come from the Pixmap.
 */
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#include "render/r_sgi.h"

#if defined(OC_IRIX6) && defined(ED_HAVE_OGL)

#include "render/r_xwire.h"
#include "render/r_soft.h"
#include "render/r_ogl.h"

#define GLYPH 4                 /* inference glyph radius, pixels (as
                                   r_xwire.c's) */

enum { SHOW_NONE, SHOW_GL, SHOW_XW };

typedef struct {
    ed_backend       b;         /* first: the interface */
    ed_backend      *xw;        /* X-ray, Back Edges: r_xwire.c */
    ed_ogl          *og;
    Display         *dpy;
    Window           win;
    int              w, h;
    ed_xpal         *pal;
    int              glf;       /* this frame is OpenGL's ... */
    int              pend;      /* ... and not yet swapped */
    int              xpend;     /* this frame is r_xwire.c's, to show */
    int              shown;     /* SHOW_*: what the window shows */
    char             name[140];

    /* the overlays */
    Window           ow;
    Colormap         ocm;
    Pixmap           op;        /* what the overlay window shows */
    GC               gc;
    int              odepth;
    unsigned long    tpix;      /* transparent */
    unsigned long    pix[ED_NCOL];
    unsigned long    cells[ED_NCOL];
    int              ncells;
    XFontStruct     *font;
    int              ovb[4], have_ovb;     /* their box on the window */
    unsigned long    g_pix;
    int              g_dash, g_width;
} sgb;

/* ---- the overlays -------------------------------------------------- */

/* as r_xwire.c's set_pen() */
static void set_pen(sgb *s, unsigned long pix, int dash, int width)
{
    static char dot[2] = { 2, 3 }, lng[2] = { 10, 4 }, sht[2] = { 4, 4 };
    char *d;

    if (width <= 1)
        width = 0;
    if (pix != s->g_pix) {
        XSetForeground(s->dpy, s->gc, pix);
        s->g_pix = pix;
    }
    if (dash == s->g_dash && width == s->g_width)
        return;
    if (dash != ED_DASH_SOLID && dash != s->g_dash) {
        d = dash == ED_DASH_LONG ? lng : dash == ED_DASH_SHORT ? sht : dot;
        XSetDashes(s->dpy, s->gc, 0, d, 2);
    }
    XSetLineAttributes(s->dpy, s->gc, (unsigned int)width,
                       dash == ED_DASH_SOLID ? LineSolid : LineOnOffDash,
                       CapButt, JoinMiter);
    s->g_dash = dash;
    s->g_width = width;
}

static void glyph(sgb *s, const ed_oitem *o)
{
    unsigned long fg = s->pix[o->color], ink = s->pix[ED_COL_EDGE];
    int r = GLYPH, cx = o->x0, cy = o->y0;
    XPoint d[5];

    switch (o->shape) {
    case ED_GL_SQUARE:
        set_pen(s, fg, ED_DASH_SOLID, 1);
        XFillRectangle(s->dpy, s->op, s->gc, cx - r, cy - r,
                       (unsigned int)(2 * r), (unsigned int)(2 * r));
        set_pen(s, ink, ED_DASH_SOLID, 1);
        XDrawRectangle(s->dpy, s->op, s->gc, cx - r, cy - r,
                       (unsigned int)(2 * r), (unsigned int)(2 * r));
        break;
    case ED_GL_DIAMOND:
        d[0].x = (short)cx;
        d[0].y = (short)(cy - r - 1);
        d[1].x = (short)(cx + r + 1);
        d[1].y = (short)cy;
        d[2].x = (short)cx;
        d[2].y = (short)(cy + r + 1);
        d[3].x = (short)(cx - r - 1);
        d[3].y = (short)cy;
        d[4] = d[0];
        set_pen(s, fg, ED_DASH_SOLID, 1);
        XFillPolygon(s->dpy, s->op, s->gc, d, 4, Convex, CoordModeOrigin);
        set_pen(s, ink, ED_DASH_SOLID, 1);
        XDrawLines(s->dpy, s->op, s->gc, d, 5, CoordModeOrigin);
        break;
    case ED_GL_CROSS:
        set_pen(s, fg, ED_DASH_SOLID, 2);
        XDrawLine(s->dpy, s->op, s->gc, cx - r, cy - r, cx + r, cy + r);
        XDrawLine(s->dpy, s->op, s->gc, cx - r, cy + r, cx + r, cy - r);
        break;
    default:
        set_pen(s, fg, ED_DASH_SOLID, 1);
        XFillArc(s->dpy, s->op, s->gc, cx - r, cy - r,
                 (unsigned int)(2 * r), (unsigned int)(2 * r), 0, 360 * 64);
        set_pen(s, ink, ED_DASH_SOLID, 1);
        XDrawArc(s->dpy, s->op, s->gc, cx - r, cy - r,
                 (unsigned int)(2 * r), (unsigned int)(2 * r), 0, 360 * 64);
        break;
    }
}

/* where a tooltip goes: its box (as r_xwire.c's) */
static int text_box(const sgb *s, const ed_oitem *o, int *bx, int *by,
                    int *tw, int *th)
{
    if (s->font == NULL || o->text == NULL)
        return 0;
    *tw = XTextWidth(s->font, o->text, (int)strlen(o->text)) + 6;
    *th = s->font->ascent + s->font->descent + 4;
    *bx = o->x0;
    *by = o->y0;
    if (*bx + *tw > s->w)
        *bx = s->w - *tw - 1;
    if (*by + *th > s->h)
        *by = s->h - *th - 1;
    return 1;
}

/* a tooltip: dark text in a pale box with a thin border */
static void text(sgb *s, const ed_oitem *o)
{
    int tw, th, bx, by;

    if (!text_box(s, o, &bx, &by, &tw, &th))
        return;
    set_pen(s, s->pix[ED_COL_TIP], ED_DASH_SOLID, 1);
    XFillRectangle(s->dpy, s->op, s->gc, bx, by, (unsigned int)tw,
                   (unsigned int)th);
    set_pen(s, s->pix[ED_COL_EDGE], ED_DASH_SOLID, 1);
    XDrawRectangle(s->dpy, s->op, s->gc, bx, by, (unsigned int)tw,
                   (unsigned int)th);
    XDrawString(s->dpy, s->op, s->gc, bx + 3, by + 2 + s->font->ascent,
                o->text, (int)strlen(o->text));
}

/* the box around all the overlays (x, y, w, h; w 0 if none) */
static void ov_box(const sgb *s, const ed_oitem *o, int n, int *r)
{
    int x0 = 32767, y0 = 32767, x1 = -32768, y1 = -32768;
    int i, a0, b0, a1, b1, pad, tw, th;

    for (i = 0; i < n; i++) {
        switch (o[i].kind) {
        case ED_OV_GLYPH:
            a0 = o[i].x0 - GLYPH - 3;
            b0 = o[i].y0 - GLYPH - 3;
            a1 = o[i].x0 + GLYPH + 3;
            b1 = o[i].y0 + GLYPH + 3;
            break;
        case ED_OV_TEXT:
            if (!text_box(s, &o[i], &a0, &b0, &tw, &th))
                continue;
            a1 = a0 + tw + 1;
            b1 = b0 + th + 1;
            a0--;
            b0--;
            break;
        default:
            pad = o[i].width / 2 + 2;
            a0 = ED_MIN(o[i].x0, o[i].x1) - pad;
            b0 = ED_MIN(o[i].y0, o[i].y1) - pad;
            a1 = ED_MAX(o[i].x0, o[i].x1) + pad;
            b1 = ED_MAX(o[i].y0, o[i].y1) + pad;
            break;
        }
        x0 = ED_MIN(x0, a0);
        y0 = ED_MIN(y0, b0);
        x1 = ED_MAX(x1, a1);
        y1 = ED_MAX(y1, b1);
    }
    x0 = ED_MAX(x0, 0);
    y0 = ED_MAX(y0, 0);
    x1 = ED_MIN(x1, s->w - 1);
    y1 = ED_MIN(y1, s->h - 1);
    r[0] = x0;
    r[1] = y0;
    r[2] = x1 >= x0 && y1 >= y0 ? x1 - x0 + 1 : 0;
    r[3] = x1 >= x0 && y1 >= y0 ? y1 - y0 + 1 : 0;
}

static void clear_box(sgb *s, const int *r)
{
    if (r[2] <= 0 || r[3] <= 0)
        return;
    set_pen(s, s->tpix, ED_DASH_SOLID, 1);
    XFillRectangle(s->dpy, s->op, s->gc, r[0], r[1], (unsigned int)r[2],
                   (unsigned int)r[3]);
}

static void show_box(sgb *s, const int *r)
{
    if (r[2] > 0 && r[3] > 0)
        XCopyArea(s->dpy, s->op, s->ow, s->gc, r[0], r[1],
                  (unsigned int)r[2], (unsigned int)r[3], r[0], r[1]);
}

/* the overlays o[0..n-1] in place of the ones shown */
static void overlays(sgb *s, const ed_oitem *o, int n)
{
    int nb[4], i, x0, y0, x1, y1;

    ov_box(s, o, n, nb);
    if (!s->have_ovb && nb[2] <= 0)
        return;                 /* none before, none now */
    if (s->have_ovb)
        clear_box(s, s->ovb);
    clear_box(s, nb);
    for (i = 0; i < n; i++) {
        switch (o[i].kind) {
        case ED_OV_GLYPH:
            glyph(s, &o[i]);
            continue;
        case ED_OV_TEXT:
            text(s, &o[i]);
            continue;
        }
        set_pen(s, s->pix[o[i].color], o[i].dash, o[i].width);
        x0 = o[i].x0 < o[i].x1 ? o[i].x0 : o[i].x1;
        y0 = o[i].y0 < o[i].y1 ? o[i].y0 : o[i].y1;
        x1 = o[i].x0 < o[i].x1 ? o[i].x1 : o[i].x0;
        y1 = o[i].y0 < o[i].y1 ? o[i].y1 : o[i].y0;
        if (o[i].kind == ED_OV_RECT)
            XDrawRectangle(s->dpy, s->op, s->gc, x0, y0,
                           (unsigned int)(x1 - x0), (unsigned int)(y1 - y0));
        else
            XDrawLine(s->dpy, s->op, s->gc, o[i].x0, o[i].y0, o[i].x1,
                      o[i].y1);
    }
    if (s->have_ovb)
        show_box(s, s->ovb);
    show_box(s, nb);
    memcpy(s->ovb, nb, sizeof nb);
    s->have_ovb = nb[2] > 0;
}

/* ---- the backend --------------------------------------------------- */

/* the frame's settings, for r_xwire.c */
static void pass(sgb *s)
{
    ed_backend *x = s->xw;

    x->poll = s->b.poll;
    x->poll_arg = s->b.poll_arg;
    x->interruptible = s->b.interruptible;
    x->style = s->b.style;
    x->xray = s->b.xray;
    x->backedges = s->b.backedges;
    x->lod = s->b.lod;
    x->standin = s->b.standin;
}

static void sg_resize(ed_backend *b, int w, int h)
{
    sgb *s = (sgb *)b;

    if (w < 1)
        w = 1;
    if (h < 1)
        h = 1;
    s->xw->resize(s->xw, w, h);
    if (s->op != None && w == s->w && h == s->h)
        return;
    s->w = w;
    s->h = h;
    XResizeWindow(s->dpy, s->ow, (unsigned int)w, (unsigned int)h);
    if (s->op != None)
        XFreePixmap(s->dpy, s->op);
    s->op = XCreatePixmap(s->dpy, s->ow, (unsigned int)w, (unsigned int)h,
                          (unsigned int)s->odepth);
    s->ovb[0] = s->ovb[1] = 0;
    s->ovb[2] = w;
    s->ovb[3] = h;
    clear_box(s, s->ovb);
    s->have_ovb = 0;
    s->shown = SHOW_NONE;
}

/* the sky and ground (r_xwire.c's og_sky()) */
static void sky(sgb *s, const ed_camera *c, const ed_bg *bg)
{
    int hrz, k, n = s->pal->nsky;
    unsigned long last = ed_sw_rgb(ED_COL_SKY);

    hrz = bg->horizon < -1.0 ? -1 : bg->horizon > c->h + 1.0 ? c->h + 1
                                                     : (int)bg->horizon;
    if (n == 0) {
        ed_og_band(s->og, 0, hrz, last);
    } else {
        for (k = 0; k < n; k++)
            ed_og_band(s->og, k == 0 ? 0 : hrz - (c->h * (n - k)) / n,
                       hrz - (c->h * (n - k - 1)) / n, ed_xc_sky_rgb(k));
        last = ed_xc_sky_rgb(n - 1);
    }
    ed_og_band(s->og, hrz < 0 ? 0 : hrz, c->h,
               bg->ground ? ed_sw_rgb(ED_COL_GROUND) : last);
}

static void sg_begin(ed_backend *b, const ed_camera *c, const ed_bg *bg)
{
    sgb *s = (sgb *)b;

    s->glf = !b->xray && !b->backedges;
    s->pend = s->xpend = 0;
    if (s->glf) {
        ed_og_begin(s->og, c, b->style);
        sky(s, c, bg);
        s->pend = 1;
        return;
    }
    pass(s);
    s->xw->begin(s->xw, c, bg);
    s->xpend = 1;
}

static void sg_faces(ed_backend *b, const ed_pbatch *pb)
{
    sgb *s = (sgb *)b;

    if (!s->glf)
        s->xw->faces(s->xw, pb);
    else if (b->style != ED_STYLE_WIRE)
        ed_og_faces(s->og, pb);
}

static void sg_polys(ed_backend *b, const ed_pbatch *pb)
{
    sgb *s = (sgb *)b;

    if (s->glf)
        ed_og_polys(s->og, pb);
    else
        s->xw->polys(s->xw, pb);
}

static int sg_lines(ed_backend *b, const ed_lbatch *lb)
{
    sgb *s = (sgb *)b;

    if (s->glf)
        return ed_og_lines(s->og, lb, b->interruptible ? b->poll : NULL,
                           b->poll_arg);
    return s->xw->lines(s->xw, lb);
}

static void sg_compose(ed_backend *b, const ed_oitem *o, int n)
{
    sgb *s = (sgb *)b;

    if (s->xpend)
        s->xw->compose(s->xw, NULL, 0);     /* its image, no overlays */
    overlays(s, o, n);
}

static void sg_present(ed_backend *b)
{
    sgb *s = (sgb *)b;

    if (s->pend) {
        ed_og_end(s->og, NULL);
        s->pend = 0;
        s->shown = SHOW_GL;
    } else if (s->xpend) {
        s->xw->present(s->xw);
        if (s->shown != SHOW_XW)    /* it thinks it showed the last one */
            s->xw->expose(s->xw, 0, 0, s->w, s->h);
        s->xpend = 0;
        s->shown = SHOW_XW;
    }
    /* never queue frames faster than the server shows them */
    XSync(s->dpy, False);
}

static void sg_expose(ed_backend *b, int ex, int ey, int ew, int eh)
{
    sgb *s = (sgb *)b;
    int r[4];

    if (s->shown == SHOW_XW) {
        s->xw->expose(s->xw, ex, ey, ew, eh);
        if (s->xw->stale) {
            s->xw->stale = 0;
            b->stale = 1;
        }
    } else {
        b->stale = 1;           /* OpenGL's picture is gone there */
    }
    r[0] = ex < 0 ? 0 : ex;
    r[1] = ey < 0 ? 0 : ey;
    r[2] = ex + ew > s->w ? s->w - r[0] : ex + ew - r[0];
    r[3] = ey + eh > s->h ? s->h - r[1] : ey + eh - r[1];
    show_box(s, r);
}

static void sg_close(ed_backend *b)
{
    sgb *s = (sgb *)b;

    s->xw->close(s->xw);
    ed_og_close(s->og);
    if (s->op != None)
        XFreePixmap(s->dpy, s->op);
    if (s->font != NULL)
        XFreeFont(s->dpy, s->font);
    XFreeGC(s->dpy, s->gc);
    XDestroyWindow(s->dpy, s->ow);
    if (s->ncells > 0)
        XFreeColors(s->dpy, s->ocm, s->cells, s->ncells, 0UL);
    XFreeColormap(s->dpy, s->ocm);
    ed_free(s);
}

ed_backend *ed_sg_create(Display *dpy, Window win, int depth, ed_xpal *pal,
                         int w, int h, const char *font, const ed_sgovl *ov,
                         int hard, char *why, size_t n)
{
    static const int order[ED_NCOL] = {
        ED_COL_EDGE, ED_COL_RED, ED_COL_GREEN, ED_COL_BLUE, ED_COL_GUIDE,
        ED_COL_SELECT, ED_COL_TIP, ED_COL_MAGENTA, ED_COL_CYAN,
        ED_COL_YELLOW, ED_COL_WHITE, ED_COL_SKY, ED_COL_GROUND,
        ED_COL_BACKFACE, ED_COL_BED, ED_COL_BEDGRID, ED_COL_FIGURE,
        ED_COL_FIGFILL
    };
    XSetWindowAttributes swa;
    XColor c;
    unsigned long rgb;
    ed_ogl *og;
    sgb *s;
    int i, j, k;

    if (ov == NULL || ov->visual == NULL || pal->mono) {
        ed_strlcpy(why, "no overlay planes", n);
        return NULL;
    }
    og = ed_og_open(dpy, win, pal->visual, why, n);
    if (og == NULL)
        return NULL;
    if (hard && ed_og_soft(og) == 1) {
        ed_snprintf(why, n, "%s draws on the CPU", ed_og_name(og));
        ed_og_close(og);
        return NULL;
    }
    s = (sgb *)ed_calloc(1, sizeof *s);
    s->b.name = "sgi";
    s->b.resize = sg_resize;
    s->b.begin = sg_begin;
    s->b.faces = sg_faces;
    s->b.polys = sg_polys;
    s->b.lines = sg_lines;
    s->b.compose = sg_compose;
    s->b.present = sg_present;
    s->b.expose = sg_expose;
    s->b.close = sg_close;
    s->dpy = dpy;
    s->win = win;
    s->pal = pal;
    s->og = og;
    ed_og_show(og);
    s->xw = ed_xw_create(dpy, win, depth, pal, w, h, font);
    s->odepth = ov->depth;
    s->tpix = ov->tpix;

    /* the overlay colors: the palette's, in a colormap of their own
       (the transparent pixel is never given out).  The ones overlays
       draw in come first, edge first of all: a 4-bit overlay (Express)
       has only 15, and the model's colors left over take the edge's. */
    s->ocm = XCreateColormap(dpy, win, ov->visual, AllocNone);
    for (j = 0; j < ED_NCOL; j++) {
        i = order[j];
        rgb = ed_sw_rgb(i);
        c.red = (unsigned short)(((rgb >> 16) & 0xFF) * 257);
        c.green = (unsigned short)(((rgb >> 8) & 0xFF) * 257);
        c.blue = (unsigned short)((rgb & 0xFF) * 257);
        c.flags = DoRed | DoGreen | DoBlue;
        if (XAllocColor(dpy, s->ocm, &c)) {
            s->pix[i] = c.pixel;
            for (k = 0; k < s->ncells && s->cells[k] != c.pixel; k++)
                ;
            if (k == s->ncells)
                s->cells[s->ncells++] = c.pixel;
        } else {
            s->pix[i] = j > 0 ? s->pix[ED_COL_EDGE] : s->tpix ^ 1UL;
        }
    }

    /* the overlay window: no input of its own, the viewport's cursor */
    swa.colormap = s->ocm;
    swa.border_pixel = 0;
    swa.background_pixel = s->tpix;
    swa.event_mask = 0;
    swa.do_not_propagate_mask = 0;
    s->ow = XCreateWindow(dpy, win, 0, 0, (unsigned int)w, (unsigned int)h,
                          0, ov->depth, InputOutput, ov->visual,
                          CWColormap | CWBorderPixel | CWBackPixel |
                          CWEventMask | CWDontPropagate, &swa);
    s->gc = XCreateGC(dpy, s->ow, 0L, NULL);
    XSetGraphicsExposures(dpy, s->gc, False);
    if (font != NULL)
        s->font = XLoadQueryFont(dpy, font);
    if (s->font == NULL)
        s->font = XLoadQueryFont(dpy, "fixed");
    if (s->font != NULL)
        XSetFont(dpy, s->gc, s->font->fid);
    s->g_pix = (unsigned long)-1;
    s->g_dash = -1;
    s->g_width = -1;
    s->op = None;
    sg_resize(&s->b, w, h);
    XMapWindow(dpy, s->ow);
    ed_snprintf(s->name, sizeof s->name, "%s, overlay planes",
                ed_og_name(og));
    return &s->b;
}

Window ed_sg_overlay(ed_backend *b)
{
    return ((sgb *)b)->ow;
}

ed_backend *ed_sg_xwire(ed_backend *b)
{
    return ((sgb *)b)->xw;
}

const char *ed_sg_name(ed_backend *b)
{
    return ((sgb *)b)->name;
}

#else /* not IRIX 6 with OpenGL */

ed_backend *ed_sg_create(Display *dpy, Window win, int depth, ed_xpal *pal,
                         int w, int h, const char *font, const ed_sgovl *ov,
                         int hard, char *why, size_t n)
{
    ED_UNUSED(dpy);
    ED_UNUSED(win);
    ED_UNUSED(depth);
    ED_UNUSED(pal);
    ED_UNUSED(w);
    ED_UNUSED(h);
    ED_UNUSED(font);
    ED_UNUSED(ov);
    ED_UNUSED(hard);
    ed_strlcpy(why, "built without the SGI backend", n);
    return NULL;
}

Window ed_sg_overlay(ed_backend *b)
{
    ED_UNUSED(b);
    return None;
}

ed_backend *ed_sg_xwire(ed_backend *b)
{
    return b;
}

const char *ed_sg_name(ed_backend *b)
{
    ED_UNUSED(b);
    return "";
}

#endif
