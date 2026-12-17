/*
 * r_sgi.h - the SGI backend: OpenGL shows its own picture, overlays in
 * the overlay planes (IRIX 6, ED_HAVE_OGL).
 *
 * The model (sky, faces, edges) is drawn by OpenGL (r_ogl.c) into the
 * back buffer of the viewport window and swapped to the front: nothing
 * is read back.  Overlays (rubber bands, inference glyphs, tooltips)
 * are drawn by X in a child window in an overlay visual with a
 * transparent pixel, so a moving overlay never touches the model: no
 * redraw, no swap, no copy of it.  X-ray and Back Edges stay r_soft's,
 * through r_xwire.c, which draws them into the window as before.
 *
 * Every SGI board from the Indy's XL24 to VPro and the O2's CRM has an
 * overlay visual in layer 1 with a transparent pixel (8 planes; 4 on
 * Express), found by ed_vis_sgi().  Without one, or elsewhere, r_xwire.c
 * alone draws the view.  The speed test (ui/speed.c) times this backend
 * where it would draw, against r_soft.c.
 */
#ifndef ED_R_SGI_H
#define ED_R_SGI_H

#include <stddef.h>
#include <X11/Xlib.h>
#include "render/backend.h"
#include "render/xcolor.h"

/* An overlay visual for ed_sg_create(). */
typedef struct {
    Visual       *visual;
    int           depth;
    unsigned long tpix;         /* its transparent pixel */
} ed_sgovl;

/* The backend for window win (pal and font as for ed_xw_create()),
   with overlays in ov.  hard: not where OpenGL draws on the CPU.
   NULL if it can't draw here, and why says why. */
ed_backend *ed_sg_create(Display *dpy, Window win, int depth, ed_xpal *pal,
                         int w, int h, const char *font, const ed_sgovl *ov,
                         int hard, char *why, size_t n);

/* The overlay window (for WM_COLORMAP_WINDOWS). */
Window ed_sg_overlay(ed_backend *b);

/* The r_xwire.c backend inside (for ed_xw_shm() and the like). */
ed_backend *ed_sg_xwire(ed_backend *b);

/* "OpenGL 1.2 (SGI VPRO/B/32), overlay planes": for Help > About. */
const char *ed_sg_name(ed_backend *b);

#endif
