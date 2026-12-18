/*
 * visual.h - choose the viewport's X visual.
 *
 * On many HP boards the default 8-bit visual lives in the overlay planes
 * (listed in the root window's SERVER_OVERLAY_VISUALS property).  The
 * viewport must use an image-plane visual (HPUX9.md section 4).
 */
#ifndef ED_VISUAL_H
#define ED_VISUAL_H

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include "render/overlay.h"

typedef struct {
    Visual  *visual;
    VisualID id;
    int      depth;
    int      cls;           /* PseudoColor, TrueColor, ... */
    int      cmap_size;
    int      is_default;
    char     why[64];       /* how it was chosen, for -v and -probe */
} ed_visinfo;

/* One SERVER_OVERLAY_VISUALS entry. */
typedef struct {
    unsigned long id;
    long ttype;             /* 0 none, 1 transparent pixel, 2 mask */
    long tvalue;
    long layer;             /* 0 = image planes, >0 overlay, <0 underlay */
} ed_ovl;

/* Read SERVER_OVERLAY_VISUALS; returns the number of entries (<= max). */
int ed_vis_overlays(Display *dpy, int scr, ed_ovl *out, int max);

/* Layer of a visual: 0 if it is not listed. */
int ed_vis_layer(const ed_ovl *ovl, int n, VisualID id);

/* request: NULL or "" = automatic, "default", or a visual id
   ("0x23", "35").  Always fills out with something usable. */
void ed_vis_choose(Display *dpy, int scr, const char *request,
                   ed_visinfo *out);

const char *ed_vis_class_name(int cls);

/* A visual for a window of overlays (render/overlay.h) over one of
   visual under (0: in the image planes): PseudoColor or GrayScale, 4
   planes or more, with a transparent pixel, in the next layer up, the
   deepest there.  0: none, or ETCHDOWN_NOOVL is set (a test). */
int ed_vis_overlay(Display *dpy, int scr, VisualID under, ed_ovvis *out);

#endif
