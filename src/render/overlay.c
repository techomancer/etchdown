/*
 * overlay.c - the overlays (see overlay.h).
 *
 * The overlay window's picture is made in a Pixmap and copied to the
 * window: the box where overlays were and the box where they are, so
 * they never show half drawn.  Its background is the transparent
 * pixel, so where the server clears it nothing shows until the copy.
 */
#include <string.h>
#include "port/ed_port.h"
#include "render/overlay.h"
#include "render/r_soft.h"

#define GLYPH ED_OV_RADIUS

/* ---- drawing ------------------------------------------------------- */

void ed_pen_open(ed_pen *p, Display *dpy, Drawable d,
                 const unsigned long *pix, XFontStruct *font)
{
    memset(p, 0, sizeof *p);
    p->dpy = dpy;
    p->pix = pix;
    p->font = font;
    p->gc = XCreateGC(dpy, d, 0L, NULL);
    /* No GraphicsExpose/NoExpose events from our own XCopyArea. */
    XSetGraphicsExposures(dpy, p->gc, False);
    if (font != NULL)
        XSetFont(dpy, p->gc, font->fid);
    p->g_pix = (unsigned long)-1;
    p->g_dash = -1;
    p->g_width = -1;
    ed_pen_set(p, pix[ED_COL_EDGE], ED_DASH_SOLID, 1);
}

void ed_pen_close(ed_pen *p)
{
    XFreeGC(p->dpy, p->gc);
}

void ed_pen_set(ed_pen *p, unsigned long pix, int dash, int width)
{
    static char dot[2] = { 2, 3 }, lng[2] = { 10, 4 }, sht[2] = { 4, 4 };
    char *d;

    if (width <= 1)
        width = 0;              /* X "thin" lines: the fast path */
    if (pix != p->g_pix) {
        XSetForeground(p->dpy, p->gc, pix);
        p->g_pix = pix;
    }
    if (dash == p->g_dash && width == p->g_width)
        return;
    if (dash != ED_DASH_SOLID && dash != p->g_dash) {
        d = dash == ED_DASH_LONG ? lng : dash == ED_DASH_SHORT ? sht : dot;
        XSetDashes(p->dpy, p->gc, 0, d, 2);
    }
    XSetLineAttributes(p->dpy, p->gc, (unsigned int)width,
                       dash == ED_DASH_SOLID ? LineSolid : LineOnOffDash,
                       CapButt, JoinMiter);
    p->g_dash = dash;
    p->g_width = width;
}

static void glyph(ed_pen *p, Drawable d, const ed_oitem *o)
{
    unsigned long fg = p->pix[o->color], ink = p->pix[ED_COL_EDGE];
    int r = GLYPH, cx = o->x0, cy = o->y0;
    XPoint q[5];

    switch (o->shape) {
    case ED_GL_SQUARE:
        ed_pen_set(p, fg, ED_DASH_SOLID, 1);
        XFillRectangle(p->dpy, d, p->gc, cx - r, cy - r,
                       (unsigned int)(2 * r), (unsigned int)(2 * r));
        ed_pen_set(p, ink, ED_DASH_SOLID, 1);
        XDrawRectangle(p->dpy, d, p->gc, cx - r, cy - r,
                       (unsigned int)(2 * r), (unsigned int)(2 * r));
        break;
    case ED_GL_DIAMOND:
        q[0].x = (short)cx;
        q[0].y = (short)(cy - r - 1);
        q[1].x = (short)(cx + r + 1);
        q[1].y = (short)cy;
        q[2].x = (short)cx;
        q[2].y = (short)(cy + r + 1);
        q[3].x = (short)(cx - r - 1);
        q[3].y = (short)cy;
        q[4] = q[0];
        ed_pen_set(p, fg, ED_DASH_SOLID, 1);
        XFillPolygon(p->dpy, d, p->gc, q, 4, Convex, CoordModeOrigin);
        ed_pen_set(p, ink, ED_DASH_SOLID, 1);
        XDrawLines(p->dpy, d, p->gc, q, 5, CoordModeOrigin);
        break;
    case ED_GL_CROSS:
        ed_pen_set(p, fg, ED_DASH_SOLID, 2);
        XDrawLine(p->dpy, d, p->gc, cx - r, cy - r, cx + r, cy + r);
        XDrawLine(p->dpy, d, p->gc, cx - r, cy + r, cx + r, cy - r);
        break;
    default:
        ed_pen_set(p, fg, ED_DASH_SOLID, 1);
        XFillArc(p->dpy, d, p->gc, cx - r, cy - r,
                 (unsigned int)(2 * r), (unsigned int)(2 * r), 0, 360 * 64);
        ed_pen_set(p, ink, ED_DASH_SOLID, 1);
        XDrawArc(p->dpy, d, p->gc, cx - r, cy - r,
                 (unsigned int)(2 * r), (unsigned int)(2 * r), 0, 360 * 64);
        break;
    }
}

void ed_ov_tip(const ed_oitem *o, int tw, int fh, int w, int h, int *bx,
               int *by, int *bw, int *bh)
{
    *bw = tw + 6;
    *bh = fh + 4;
    *bx = o->x0;
    *by = o->y0;
    if (*bx + *bw > w)
        *bx = w - *bw - 1;          /* keep it on the screen */
    if (*by + *bh > h)
        *by = h - *bh - 1;
}

/* where a tooltip goes: its box */
static int text_box(const ed_pen *p, const ed_oitem *o, int *bx, int *by,
                    int *tw, int *th)
{
    if (p->font == NULL || o->text == NULL)
        return 0;
    ed_ov_tip(o, XTextWidth(p->font, o->text, (int)strlen(o->text)),
              p->font->ascent + p->font->descent, p->w, p->h, bx, by, tw,
              th);
    return 1;
}

/* A tooltip: dark text in a pale box with a thin border (UX_SPEC 4.1). */
static void text(ed_pen *p, Drawable d, const ed_oitem *o)
{
    int tw, th, bx, by;

    if (!text_box(p, o, &bx, &by, &tw, &th))
        return;
    ed_pen_set(p, p->pix[ED_COL_TIP], ED_DASH_SOLID, 1);
    XFillRectangle(p->dpy, d, p->gc, bx, by, (unsigned int)tw,
                   (unsigned int)th);
    ed_pen_set(p, p->pix[ED_COL_EDGE], ED_DASH_SOLID, 1);
    XDrawRectangle(p->dpy, d, p->gc, bx, by, (unsigned int)tw,
                   (unsigned int)th);
    XDrawString(p->dpy, d, p->gc, bx + 3, by + 2 + p->font->ascent,
                o->text, (int)strlen(o->text));
}

void ed_ov_box(const ed_pen *p, const ed_oitem *o, int n, int *r)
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
            if (!text_box(p, &o[i], &a0, &b0, &tw, &th))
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
    x1 = ED_MIN(x1, p->w - 1);
    y1 = ED_MIN(y1, p->h - 1);
    r[0] = x0;
    r[1] = y0;
    r[2] = x1 >= x0 && y1 >= y0 ? x1 - x0 + 1 : 0;
    r[3] = x1 >= x0 && y1 >= y0 ? y1 - y0 + 1 : 0;
}

void ed_ov_draw(ed_pen *p, Drawable d, const ed_oitem *o, int n)
{
    int i, x0, y0, x1, y1;

    for (i = 0; i < n; i++) {
        switch (o[i].kind) {
        case ED_OV_GLYPH:
            glyph(p, d, &o[i]);
            continue;
        case ED_OV_TEXT:
            text(p, d, &o[i]);
            continue;
        }
        ed_pen_set(p, p->pix[o[i].color], o[i].dash, o[i].width);
        x0 = o[i].x0 < o[i].x1 ? o[i].x0 : o[i].x1;
        y0 = o[i].y0 < o[i].y1 ? o[i].y0 : o[i].y1;
        x1 = o[i].x0 < o[i].x1 ? o[i].x1 : o[i].x0;
        y1 = o[i].y0 < o[i].y1 ? o[i].y1 : o[i].y0;
        if (o[i].kind == ED_OV_RECT)
            XDrawRectangle(p->dpy, d, p->gc, x0, y0,
                           (unsigned int)(x1 - x0), (unsigned int)(y1 - y0));
        else
            XDrawLine(p->dpy, d, p->gc, o[i].x0, o[i].y0, o[i].x1, o[i].y1);
    }
}

/* ---- the overlay planes -------------------------------------------- */

struct ed_ovwin {
    Display      *dpy;
    Window        win;
    Colormap      cmap;
    Pixmap        pm;           /* what the window shows */
    int           depth;
    unsigned long tpix;
    unsigned long pix[ED_NCOL];
    ed_pen        pen;
    int           box[4];       /* the overlays shown (w 0: none) */
};

static int ow_err;

static int trap(Display *dpy, XErrorEvent *ev)
{
    ED_UNUSED(dpy);
    ED_UNUSED(ev);
    ow_err = 1;
    return 0;
}

/* Color rgb in our colormap; 0: it is full.  Never the transparent
   pixel: most servers keep that one back, but a cell we got stays
   taken, so nearly the same color gets another. */
static int color(ed_ovwin *ow, unsigned long rgb, unsigned long *pix)
{
    XColor c;
    int k;

    for (k = 0; k < 2; k++) {
        c.red = (unsigned short)(((rgb >> 16) & 0xFF) * 257);
        c.green = (unsigned short)(((rgb >> 8) & 0xFF) * 257);
        c.blue = (unsigned short)(((rgb & 0xFF) ^ (unsigned)k) * 257);
        c.flags = DoRed | DoGreen | DoBlue;
        if (!XAllocColor(ow->dpy, ow->cmap, &c))
            return 0;
        *pix = c.pixel;
        if (c.pixel != ow->tpix)
            return 1;
    }
    return 0;
}

/* The palette's colors.  The ones overlays draw in come first, the
   edges' first of all: 4 planes (SGI's Express) hold only 15.  The
   model's colors left over take the edges'. */
static void colors(ed_ovwin *ow)
{
    static const int order[ED_NCOL] = {
        ED_COL_EDGE, ED_COL_RED, ED_COL_GREEN, ED_COL_BLUE, ED_COL_GUIDE,
        ED_COL_SELECT, ED_COL_TIP, ED_COL_MAGENTA, ED_COL_CYAN,
        ED_COL_YELLOW, ED_COL_WHITE, ED_COL_SKY, ED_COL_GROUND,
        ED_COL_BACKFACE, ED_COL_BED, ED_COL_BEDGRID, ED_COL_FIGURE,
        ED_COL_FIGFILL
    };
    int i, j;

    for (j = 0; j < ED_NCOL; j++) {
        i = order[j];
        if (!color(ow, ed_sw_rgb(i), &ow->pix[i]))
            ow->pix[i] = j > 0 ? ow->pix[ED_COL_EDGE] : ow->tpix ^ 1UL;
    }
}

ed_ovwin *ed_ow_open(Display *dpy, Window win, const ed_ovvis *v,
                     XFontStruct *font, int w, int h)
{
    int (*old)(Display *, XErrorEvent *);
    XSetWindowAttributes wa;
    ed_ovwin *ow = (ed_ovwin *)ed_calloc(1, sizeof *ow);

    ow->dpy = dpy;
    ow->depth = v->depth;
    ow->tpix = v->tpix;
    ow->pm = None;
    XSync(dpy, False);
    ow_err = 0;
    old = XSetErrorHandler(trap);
    ow->cmap = XCreateColormap(dpy, win, v->visual, AllocNone);
    colors(ow);
    /* no pointer events: they go on to win; its cursor is win's */
    wa.colormap = ow->cmap;
    wa.border_pixel = 0;
    wa.background_pixel = ow->tpix;
    wa.event_mask = ExposureMask;
    ow->win = XCreateWindow(dpy, win, 0, 0, (unsigned int)w,
                            (unsigned int)h, 0, v->depth, InputOutput,
                            v->visual, CWColormap | CWBorderPixel |
                            CWBackPixel | CWEventMask, &wa);
    ed_pen_open(&ow->pen, dpy, ow->win, ow->pix, font);
    ed_ow_resize(ow, w, h);
    XMapWindow(dpy, ow->win);
    XSync(dpy, False);
    if (ow_err) {
        ed_ow_close(ow);
        ow = NULL;
        XSync(dpy, False);
    }
    XSetErrorHandler(old);
    return ow;
}

Window ed_ow_window(const ed_ovwin *ow)
{
    return ow->win;
}

static void clear_box(ed_ovwin *ow, const int *r)
{
    if (r[2] <= 0 || r[3] <= 0)
        return;
    ed_pen_set(&ow->pen, ow->tpix, ED_DASH_SOLID, 1);
    XFillRectangle(ow->dpy, ow->pm, ow->pen.gc, r[0], r[1],
                   (unsigned int)r[2], (unsigned int)r[3]);
}

static void show_box(ed_ovwin *ow, const int *r)
{
    if (r[2] > 0 && r[3] > 0)
        XCopyArea(ow->dpy, ow->pm, ow->win, ow->pen.gc, r[0], r[1],
                  (unsigned int)r[2], (unsigned int)r[3], r[0], r[1]);
}

void ed_ow_resize(ed_ovwin *ow, int w, int h)
{
    int all[4];

    if (ow->pm != None && w == ow->pen.w && h == ow->pen.h)
        return;
    if (ow->pm != None)
        XFreePixmap(ow->dpy, ow->pm);
    ow->pm = XCreatePixmap(ow->dpy, ow->win, (unsigned int)w,
                           (unsigned int)h, (unsigned int)ow->depth);
    ow->pen.w = w;
    ow->pen.h = h;
    all[0] = all[1] = 0;
    all[2] = w;
    all[3] = h;
    clear_box(ow, all);
    memset(ow->box, 0, sizeof ow->box);
    XResizeWindow(ow->dpy, ow->win, (unsigned int)w, (unsigned int)h);
    XClearWindow(ow->dpy, ow->win);
}

void ed_ow_show(ed_ovwin *ow, const ed_oitem *o, int n)
{
    int r[4];

    ed_ov_box(&ow->pen, o, n, r);
    if (ow->box[2] <= 0 && r[2] <= 0)
        return;                 /* none before, none now */
    clear_box(ow, ow->box);
    clear_box(ow, r);
    ed_ov_draw(&ow->pen, ow->pm, o, n);
    show_box(ow, ow->box);
    show_box(ow, r);
    memcpy(ow->box, r, sizeof r);
}

void ed_ow_expose(ed_ovwin *ow, int x, int y, int w, int h)
{
    int r[4];

    r[0] = x;
    r[1] = y;
    r[2] = w;
    r[3] = h;
    show_box(ow, r);
}

void ed_ow_close(ed_ovwin *ow)
{
    if (ow == NULL)
        return;
    XFreePixmap(ow->dpy, ow->pm);
    ed_pen_close(&ow->pen);
    XDestroyWindow(ow->dpy, ow->win);
    XFreeColormap(ow->dpy, ow->cmap);   /* ... and the colors in it */
    ed_free(ow);
}
