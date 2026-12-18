/*
 * backend.h - the drawing-backend interface (ARCHITECTURE 7.2) and what
 * the scene builder hands to it.  No X here: a backend's own file (for
 * now only r_xwire.c) holds the X code.
 *
 * One frame:
 *   quick()    (if there is one) a plainer frame, fast: if it says yes
 *   part()     (if there is one) only a rectangle of the last frame
 *              changed: draw that
 *   begin()    clear the model layer to the sky and ground
 *   faces()    the model's faces: nothing in Wireframe; filled in the
 *              background color (Hidden Line) or shaded (Shaded), with a
 *              depth buffer that hides what lies behind them.  A second
 *              call (the scale figure) draws see-through (every other
 *              pixel, no depth written) in the first call's depth range,
 *              with its own colors, and leaves the first call's data for
 *              lines() alone
 *   polys()    fill world-space polygons with a dot stipple (selected
 *              faces, UX_SPEC 4.1), under the lines; only where they
 *              show when faces are drawn
 *   lines()    draw world-space line batches into the model layer; with
 *              interruptible set, returns 0 when poll() says new input
 *              waits (the frame is then abandoned)
 *   compose()  model layer + screen-space overlays = the finished image
 *   present()  show it and wait for the display (never queue frames
 *              faster than the display draws them)
 * Moving overlays only (a rubber band) is compose() + present(): the
 * model layer is not drawn again (ARCHITECTURE 7.4, layered redraw).
 */
#ifndef ED_BACKEND_H
#define ED_BACKEND_H

#include "port/ed_port.h"
#include "view/camera.h"

/* Palette entries (UX_SPEC 4.1); xcolor.c maps them to pixels. */
enum {
    ED_COL_SKY, ED_COL_GROUND, ED_COL_EDGE, ED_COL_RED, ED_COL_GREEN,
    ED_COL_BLUE, ED_COL_SELECT, ED_COL_GUIDE, ED_COL_WHITE, ED_COL_TIP,
    ED_COL_BACKFACE, ED_COL_CYAN, ED_COL_MAGENTA, ED_COL_YELLOW,
    ED_COL_BED, ED_COL_BEDGRID, ED_COL_FIGURE, ED_COL_FIGFILL, ED_NCOL
};

enum { ED_DASH_SOLID, ED_DASH_DOT, ED_DASH_LONG, ED_DASH_SHORT };

/* Face styles (UX_SPEC 4.2): View > Face Style and the toolbar. */
/* the face styles (UX_SPEC 4.2): Monochrome is Shaded without the
   materials */
enum { ED_STYLE_WIRE, ED_STYLE_HIDDEN, ED_STYLE_SHADED, ED_STYLE_MONO,
       ED_NSTYLE };

/* What is known of a face (ed_pbatch.cls, bits).  A face of a closed
   solid whose far side is to the eye can't be seen: the solid hides it
   (ED_FC_CULLB; ED_FC_CULLF where the solid is inside out). */
#define ED_FC_NORMAL 0
#define ED_FC_FADED  1          /* outside the editing context */
#define ED_FC_CULLB  2          /* not drawn when its back is to the eye */
#define ED_FC_CULLF  4          /* not drawn when its front is */
#define ED_FC_SMOOTH 8          /* it has smooth edges: shaded by the
                                   normals at its corners (vn) */

/* World-space lines: ne vertex-index pairs e[] into v[0..nv-1]. */
typedef struct {
    const ed_v3 *v;
    int          nv;
    const int   *e;
    int          ne;
    int          color;     /* ED_COL_* */
    int          dash;      /* ED_DASH_* */
    int          width;     /* pixels; <= 1 is the fast thin line */
    const int   *ef;        /* per edge the two polygons of the frame's
                               faces() batch that meet there (-1: not
                               two), or NULL: an edge between two faces
                               that are not drawn is not drawn */
    unsigned long key;      /* 0, or a number that stays the same while
                               the batch does: a backend may keep what
                               it made of it (an OpenGL list) */
} ed_lbatch;

/* World-space polygons, each one or more loops (outer first, holes
   after): idx[] holds the vertex indices of every loop in order, llen[]
   each loop's length and nloop[] each polygon's loop count. */
typedef struct {
    const ed_v3 *v;
    int          nv;
    const int   *idx;
    const int   *llen;
    const int   *nloop;
    int          np;
    int          color;
    const unsigned char *cls;   /* per polygon ED_FC_*, or NULL */
    const double *pl;           /* per polygon its plane, 4 numbers (the
                                   unit normal out of its front, then d:
                                   n.p = d), or NULL */
    const unsigned long *rgb;   /* per polygon a flat 0xRRGGBB for a
                                   second faces() call, or NULL */
    const double *vn;           /* per idx entry its corner's normal
                                   (x y z, world), for ED_FC_SMOOTH
                                   polygons; or NULL */
    const unsigned long *mrgb;  /* per polygon its front's and back's
                                   material colors (two each, lit in
                                   Shaded), or NULL: the defaults */
    const ed_v3 *xv;            /* more points for the depth range only */
    int          nxv;
    unsigned long key;          /* as ed_lbatch.key (xv may change) */
} ed_pbatch;

/* Background: rows above horizon are sky, the rest ground. */
typedef struct {
    double horizon;     /* screen row (ed_cam_horizon) */
    int    ground;      /* 0: sky everywhere */
} ed_bg;

/* Screen-space overlay items.  A glyph is centered on (x0, y0); a text
   (a tooltip: dark text in a pale box) starts at (x0, y0). */
enum { ED_OV_LINE, ED_OV_RECT, ED_OV_GLYPH, ED_OV_TEXT };
enum { ED_GL_CIRCLE, ED_GL_SQUARE, ED_GL_DIAMOND, ED_GL_CROSS };

typedef struct {
    int         kind;
    int         x0, y0, x1, y1;
    int         color, dash;
    int         width;          /* lines: pixels, 0 or 1 thin */
    int         shape;          /* glyphs: ED_GL_* */
    const char *text;           /* texts; must live until compose() */
} ed_oitem;

typedef struct ed_backend ed_backend;

struct ed_backend {
    const char *name;

    /* set by the viewport */
    int  (*poll)(void *arg);    /* 1 = new input waits */
    void  *poll_arg;
    int    interruptible;
    int    style;               /* ED_STYLE_*, read by begin() */
    int    xray;                /* faces see-through, every edge shows */
    int    backedges;           /* hidden edges show dashed */
    int    lod;                 /* navigation detail: > 0 may draw faces
                                   at half resolution */
    int    standin;             /* Wireframe in place of faces, while the
                                   view moves or an edit goes on: edges
                                   behind closed solids may be left out */
    /* set by expose(): what it showed there may be wrong (OpenGL draws
       nothing under other windows); the viewport draws a frame again
       and clears it */
    int    stale;
    /* set by compose(): it can't take away the overlays it drew last
       (there is no picture without them) and drew nothing; the
       viewport draws a whole frame now and clears it */
    int    redo;

    void (*resize)(ed_backend *b, int w, int h);
    /* The next frame shows the last one's camera and style, and differs
       from it only in r (x0 y0 x1 y1, the last two outside it); pb is its
       faces() batch (after ed_scn_depth).  1: begin() .. lines() will
       draw there alone; 0: they draw it all; -1: they always will, with
       this style.  NULL: no backend can. */
    int  (*part)(ed_backend *b, const ed_camera *c, const ed_pbatch *pb,
                 const int *r);
    /* Show the last picture again, s times as large, its first pixel at
       (ox, oy) of the view, without overlays, and sky and ground around
       it: quick, while the view moves.  The next thing to draw is a
       whole frame.  0: it can't.  NULL: no backend can. */
    int  (*again)(ed_backend *b, double s, double ox, double oy);
    /* The next frame is wanted fast, while the view moves: may it look a
       little plainer (one color a face)?  c is its camera, pb its only
       faces() batch.  1: begin() .. compose() will draw that; pb stays
       as it is until then.  0: it can't, or not this one; -1: not yet,
       it gets ready a little more at each call.  NULL: no backend
       can. */
    int  (*quick)(ed_backend *b, const ed_camera *c, const ed_pbatch *pb);
    /* Get ready for quick() with these faces, a little at each call, while
       nothing else goes on.  1: call again.  NULL: nothing to do. */
    int  (*prep)(ed_backend *b, const ed_pbatch *pb);
    void (*begin)(ed_backend *b, const ed_camera *c, const ed_bg *bg);
    void (*faces)(ed_backend *b, const ed_pbatch *pb);
    void (*polys)(ed_backend *b, const ed_pbatch *pb);
    int  (*lines)(ed_backend *b, const ed_lbatch *lb);
    void (*compose)(ed_backend *b, const ed_oitem *o, int n);
    void (*present)(ed_backend *b);
    void (*expose)(ed_backend *b, int x, int y, int w, int h);
    void (*close)(ed_backend *b);
};

#endif
