/*
 * r_xwire.h - Xlib wireframe backend (ARCHITECTURE 7.3).
 *
 * CPU transform and clip, XDrawSegments into a model-layer Pixmap, and
 * XCopyArea to the window.  Works on every display depth and over the
 * network.  Faces are drawn by r_soft.c, or by OpenGL (r_ogl.h),
 * PHIGS (r_phigs.h) or PEX (r_pex.h) where it is turned on.  Used
 * through the ed_backend interface (backend.h).
 */
#ifndef ED_R_XWIRE_H
#define ED_R_XWIRE_H

#include <stddef.h>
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

/* Let PEX draw Hidden Line, Shaded and Monochrome (r_pex.h).  0: it
   can't, and why says why. */
int ed_xw_use_pex(ed_backend *b, char *why, size_t n);

/* "PEX 5.1 (vendor)" while PEX draws; NULL if it does not. */
const char *ed_xw_pex(ed_backend *b);

/* Let OpenGL draw Hidden Line, Shaded and Monochrome (r_ogl.h); hard:
   only where it has hardware.  0: it can't, and why says why. */
int ed_xw_use_ogl(ed_backend *b, int hard, char *why, size_t n);

/* "OpenGL 1.1 (vendor renderer)" while OpenGL draws; NULL if not. */
const char *ed_xw_ogl(ed_backend *b);

/* Let PHIGS draw Hidden Line, Shaded and Monochrome (r_phigs.h).  0:
   it can't, and why says why. */
int ed_xw_use_phigs(ed_backend *b, char *why, size_t n);

/* "HP-PHIGS" while PHIGS draws; NULL if it does not. */
const char *ed_xw_phigs(ed_backend *b);

#endif
