/*
 * r_ogl.h - the model layer drawn by OpenGL (ARCHITECTURE 7.3).
 *
 * Hidden Line, Shaded and Monochrome on a display with GLX: OpenGL
 * draws the sky, the faces, the hatching of selected faces, the scale
 * figure and the lines, with the board's depth buffer, into the back
 * buffer of the viewport window.  end() reads the picture into
 * r_xwire.c's image of the view, where the CPU path draws its frames;
 * overlays are added as always.  Where reading back is slow (250 ms on
 * HP's VISUALIZE-FXE), end() shows the back buffer instead, and
 * r_xwire.c draws the overlays on the window.  The colors come from
 * r_soft.c, so both look the same.
 *
 * The viewport needs a TrueColor visual that OpenGL draws in, with a
 * back buffer and a depth buffer: ed_og_visual() finds one.  Boards
 * of 24 planes (SGI's XZ, Extreme, IMPACT) double-buffer only 12-bit
 * color (4 bits each, dithered): that is used where it is all there
 * is.  OpenGL draws nothing where another window covers the viewport,
 * so a frame drawn then is wrong there when it is uncovered: draw it
 * again.  Built only with ED_HAVE_OGL, or with ED_HAVE_IGL for IRIS GL
 * (r_igl.c); without them every call says no.
 */
#ifndef ED_R_OGL_H
#define ED_R_OGL_H

#include <stddef.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include "render/backend.h"

typedef struct ed_ogl ed_ogl;

/* A visual on screen scr for an OpenGL viewport (TrueColor, a back
   buffer and a depth buffer, the deepest); 0: none (no GLX, or with
   hard 1, OpenGL draws on the CPU there; with hard 2, all of it on
   the CPU: see ed_og_soft). */
VisualID ed_og_visual(Display *dpy, int scr, int hard);

/* OpenGL for window win (of visual vis); NULL if it can't draw there,
   and why says why. */
ed_ogl *ed_og_open(Display *dpy, Window win, Visual *vis, char *why,
                   size_t n);

/* "OpenGL 1.1 (renderer)": for Help > About. */
const char *ed_og_name(const ed_ogl *g);

/* Not 0: OpenGL draws on the CPU here, no faster than r_soft.c when
   the picture is read back.  1: all of it (Mesa's software renderers,
   the Indy's XL8); 2: all but the spans, on the Indy's XL24, which
   r_sgi.c takes. */
int ed_og_soft(const ed_ogl *g);

/* 1: end() shows the frames in the window (the buffers swap), as
   reading them back is slow here; 0: it reads them into an image.  It
   changes only in end(). */
int ed_og_shows(const ed_ogl *g);

/* Show the frames from now on, as where reading back is slow (r_sgi.c:
   the overlays are in the overlay planes), dithered on visuals of fewer
   than 8 bits a color.  Built with ED_HAVE_OGL only. */
void ed_og_show(ed_ogl *g);

/* One frame: begin(), the sky and ground in bands of rows y0 .. y1 - 1
   (0xRRGGBB), the batches, end().  A frame that stops early (new input)
   needs no end(). */
void ed_og_begin(ed_ogl *g, const ed_camera *c, int style);
void ed_og_band(ed_ogl *g, int y0, int y1, unsigned long rgb);
void ed_og_faces(ed_ogl *g, const ed_pbatch *pb);
void ed_og_polys(ed_ogl *g, const ed_pbatch *pb);
/* returns 0 when poll(arg) says new input waits */
int  ed_og_lines(ed_ogl *g, const ed_lbatch *lb, int (*poll)(void *),
                 void *arg);
/* the picture into img (as big as the view, the window's format); with
   ed_og_shows(), img is NULL, and drawing on the window then draws on
   the picture */
void ed_og_end(ed_ogl *g, XImage *img);

void ed_og_close(ed_ogl *g);

#endif
