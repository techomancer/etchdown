/*
 * overlay.h - the overlays (guide points, rubber bands, inference
 * glyphs, tooltips): drawing them, and a window in the overlay planes
 * for them.
 *
 * Where a 3D library shows its picture in the viewport window itself
 * (OpenGL, PHIGS, PEX), overlays drawn on it can't be taken away: the
 * picture must be drawn again.  Many 3D boards (SGI, HP, Sun, IBM) have
 * overlay planes, which the X server offers as a visual with a
 * transparent pixel (the root window's SERVER_OVERLAY_VISUALS).  A
 * window in them, a child as big as the viewport, holds the overlays:
 * it does not clip the window under it, and drawing in it never
 * touches the picture.
 */
#ifndef ED_OVERLAY_H
#define ED_OVERLAY_H

#include <X11/Xlib.h>
#include "render/backend.h"

/* ---- drawing ------------------------------------------------------- */

/* A GC, and all it takes to draw overlays with it. */
typedef struct {
    Display             *dpy;
    GC                   gc;
    const unsigned long *pix;   /* by ED_COL_* */
    XFontStruct         *font;  /* tooltips; NULL: none */
    int                  w, h;  /* the view */
    unsigned long        g_pix; /* GC state, to skip repeated requests */
    int                  g_dash, g_width;
} ed_pen;

/* A pen for d's depth.  font stays the caller's. */
void ed_pen_open(ed_pen *p, Display *dpy, Drawable d,
                 const unsigned long *pix, XFontStruct *font);
void ed_pen_close(ed_pen *p);
void ed_pen_set(ed_pen *p, unsigned long pix, int dash, int width);

/* The sizes of an overlay, for all that draw them (X here; OpenGL and
   IRIS GL draw their own where there are no overlay planes: r_ogl.h). */
#define ED_OV_RADIUS 4          /* an inference glyph's, pixels */

/* A tooltip's box in a view w x h, for a text tw pixels wide in a font
   fh high: its corner in bx, by (kept on the screen) and size in bw,
   bh.  The text starts 3 pixels in, its top 2 pixels down. */
void ed_ov_tip(const ed_oitem *o, int tw, int fh, int w, int h, int *bx,
               int *by, int *bw, int *bh);

/* The box around all of o[0 .. n-1], in r (x, y, w, h; w 0 if none). */
void ed_ov_box(const ed_pen *p, const ed_oitem *o, int n, int *r);

/* o[0 .. n-1] into d. */
void ed_ov_draw(ed_pen *p, Drawable d, const ed_oitem *o, int n);

/* ---- the overlay planes -------------------------------------------- */

/* A visual in them (ed_vis_overlay(), ui/visual.h). */
typedef struct {
    Visual       *visual;
    int           depth;
    unsigned long tpix;         /* its transparent pixel */
} ed_ovvis;

typedef struct ed_ovwin ed_ovwin;

/* The window, over all of win (w x h).  NULL: the server can't. */
ed_ovwin *ed_ow_open(Display *dpy, Window win, const ed_ovvis *v,
                     XFontStruct *font, int w, int h);

/* It has a colormap of its own (for WM_COLORMAP_WINDOWS), and gets
   Expose events, for ed_ow_expose(), but no others: the pointer's go to
   win. */
Window ed_ow_window(const ed_ovwin *ow);
void ed_ow_expose(ed_ovwin *ow, int x, int y, int w, int h);

void ed_ow_resize(ed_ovwin *ow, int w, int h);

/* Show o[0 .. n-1] in place of the ones shown. */
void ed_ow_show(ed_ovwin *ow, const ed_oitem *o, int n);

void ed_ow_close(ed_ovwin *ow);

#endif
