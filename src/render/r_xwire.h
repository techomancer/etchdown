/*
 * r_xwire.h - Xlib wireframe backend (ARCHITECTURE 7.3).
 *
 * CPU transform and clip, XDrawSegments into a model-layer Pixmap, and
 * XCopyArea to the window.  Works on every display depth and over the
 * network.  Used through the ed_backend interface (backend.h).
 */
#ifndef ED_R_XWIRE_H
#define ED_R_XWIRE_H

#include <X11/Xlib.h>
#include "render/backend.h"
#include "render/xcolor.h"

/* pal must stay valid while the backend lives (Hidden Line and Shaded
   add shade cells to it, and read its visual).  font is the XLFD for
   tooltips ("fixed" if it can't be loaded). */
ed_backend *ed_xw_create(Display *dpy, Window win, int depth,
                         ed_xpal *pal, int w, int h, const char *font);

/* 1 if shaded images go to the server in shared memory (MIT-SHM), or
   will, before the first one; 0 if XPutImage sends them. */
int ed_xw_shm(ed_backend *b);

#endif
