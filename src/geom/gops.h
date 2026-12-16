/*
 * gops.h - the sticky operations (ARCHITECTURE 4.6), validation and the
 * canonical dump.  Each operation is built only from the low-level
 * operators in brep.h, so it is journaled and undoable.  Call them
 * inside a journal; if one returns ED_G_FAIL, undo the journal: the
 * set would otherwise break an invariant.
 */
#ifndef ED_GOPS_H
#define ED_GOPS_H

#include "port/ed_port.h"
#include "geom/brep.h"
#include "math/mat.h"

enum { ED_G_OK, ED_G_SHORT, ED_G_FAIL };

/* Why the last operation returned ED_G_FAIL (a static string). */
extern const char *ed_g_why;

typedef struct {
    ed_v3 eye;          /* a new lone face turns its front to this point */
    int   has_eye;
} ed_gopt;

typedef struct {
    ed_h v0, v1;        /* the end vertices; 0 if the segment collapsed */
    int  edges;         /* edges along the segment, new or existing */
    int  faces;         /* faces made */
} ed_gres;

/* Draw a segment: weld its ends to vertices and edges, split it where it
   meets vertices or crosses edges, then find faces (UX_SPEC 9.1).
   Returns ED_G_OK, ED_G_SHORT (shorter than the tolerance: no change)
   or ED_G_FAIL. */
int  ed_g_line(ed_eset *s, ed_v3 a, ed_v3 b, const ed_gopt *o,
               ed_gres *r);
/* The same; the edges along the segment are added to out (may be NULL). */
int  ed_g_line2(ed_eset *s, ed_v3 a, ed_v3 b, const ed_gopt *o,
                ed_gres *r, ed_hvec *out);

/* Draw a polyline (closed: back to pts[0]) as one stroke.  With a curve
   (may be NULL), its edges become that curve's segments.  Returns
   ED_G_OK or ED_G_FAIL; *faces (may be NULL) gets the faces made. */
int  ed_g_poly(ed_eset *s, const ed_v3 *pts, int n, int closed,
               const ed_gcurve *cu, const ed_gopt *o, int *faces);

/* Push/Pull face f by dist along its front normal (ARCHITECTURE 4.6):
   side faces whose planes hold the direction stretch; otherwise new
   side faces; landing on an opposite face makes a hole.  newface (Ctrl)
   keeps the starting face.  *top (may be NULL) gets the moved face. */
int  ed_g_pushpull(ed_eset *s, ed_h f, double dist, int newface,
                   const ed_gopt *o, ed_h *top);
/* The face stops where it first meets other geometry of its set (it
   lands there: push through).  The last ed_g_pushpull was cut short:
   ed_g_cut 1, and ed_g_cutdist the distance it went (0: it could not
   move; then it returned ED_G_SHORT).  ed_g_pushlimit: how far face f
   can go toward dist (signed, |result| <= |dist|). */
extern int    ed_g_cut;
extern double ed_g_cutdist;
double ed_g_pushlimit(ed_eset *s, ed_h f, double dist, int newface);
/* Edges on two faces that run them the same way: there the faces look
   opposite ways (one is inside out).  Push/Pull and the Solid
   Check's fixes refuse to make more of them. */
int    ed_g_twisted(ed_eset *s);

/* Follow Me (follow.c): sweep face f along the path (np points; closed:
   back to path[0]).  smooth (may be NULL): per point, 1 where the path
   is a curve, so the edges across the sweep there are soft.  Open: the
   face stays as the start cap.  Closed: the face goes.  Returns ED_G_OK
   or ED_G_FAIL (ed_g_why). */
int  ed_g_follow(ed_eset *s, ed_h f, const ed_v3 *path, int np, int closed,
                 const ed_u8 *smooth);

/* Face finding for the given edges (new, or redrawn to heal a face).
   Returns the number of faces made. */
int  ed_g_faces(ed_eset *s, const ed_h *edges, int n, const ed_gopt *o);

/* Erase edges: their faces go, except that an edge between two coplanar
   faces merges them; collinear 2-valent vertices left over heal. */
int  ed_g_erase(ed_eset *s, const ed_h *edges, int n, const ed_gopt *o);

/* Auto-fold (fold.c), for ed_g_transform: before moving the vertices
   marked in mk by M, fold lines (vertex pairs added to dv) cut the faces
   that would bend; after the move, ed_g_unfold erases those that ended
   between coplanar pieces. */
int  ed_g_fold(ed_eset *s, const ed_u8 *mk, const ed_m4 *M, ed_hvec *dv);
int  ed_g_unfold(ed_eset *s, const ed_hvec *dv);

/* Delete faces only; their edges stay. */
void ed_g_kfaces(ed_eset *s, const ed_h *faces, int n);

/* Build a face directly from a polygon (test scenes, importers): weld the
   points, reuse or make the edges, no face finding.  The face's front
   points along normal.  Returns the face, or 0 if degenerate. */
ed_h ed_g_addface(ed_eset *s, const ed_v3 *pts, int n, ed_v3 normal);

/* Move vertices by M (xform.c).  Faces through them get new planes;
   one that would bend is refused (ED_G_FAIL). */
int  ed_g_transform(ed_eset *s, const ed_h *verts, int nv, const ed_m4 *M);
/* Copy edges and faces (their outlines come along) to M of them. */
int  ed_g_copy(ed_eset *s, const ed_h *edges, int ne, const ed_h *faces,
               int nf, const ed_m4 *M, const ed_gopt *o);
int  ed_g_similar(const ed_m4 *M, double *k);  /* keeps shapes; k: scale */
/* The same from another set src into s (Explode). */
int  ed_g_paste(ed_eset *s, ed_eset *src, const ed_h *edges, int ne,
                const ed_h *faces, int nf, const ed_m4 *M, const ed_gopt *o);
/* Exact copy of src's geometry (edges == NULL: everything) into dst,
   placed by M: low-level, no welding (clone.c).  Instances come along
   (insts, or all of them with edges == NULL). */
int  ed_g_clone(ed_eset *dst, ed_eset *src, const ed_h *edges, int ne,
                const ed_h *faces, int nf, const ed_h *insts, int ni,
                const ed_m4 *M);

/* ---- a push that goes on (pushpull.c) ------------------------------- */

/* A push's corners, curves and faces at the new place, to move them on
   without doing the push again.  Make it 0 (memset) first. */
typedef struct {
    int     ok;
    double  d, lo, hi;      /* how far it is now; |d| may be lo .. hi */
    ed_v3   n;              /* the pushed face's normal before */
    ed_hvec v, cu, f;       /* vertices, curves, faces */
    ed_v3  *p, *c;          /* where v and cu's centers are for d 0 */
    double *fd;             /* ... and the faces' planes */
} ed_ggrip;

/* After ed_g_pushpull(s, f, dist, newface) went all the way: was is the
   set as it was before (ed_g_freeze), j what the push changed.  1: g is
   made, and any distance of the same sign with |d| in lo .. hi has the
   same shape; 0: it can't be told (do each push in full). */
int  ed_g_grip(ed_eset *was, ed_eset *s, ed_h f, double dist, int newface,
               const ed_jrnl *j, ed_ggrip *g);
/* The push at another distance.  0: not in g's range, nothing done. */
int  ed_g_slide(ed_eset *s, ed_ggrip *g, double dist);
void ed_g_gripfree(ed_ggrip *g);

/* ---- face queries (fquery.c) ---------------------------------------- */

typedef struct {        /* a face's loops as plain lists, outer first */
    ed_v3 *p;           /* points, every loop in order */
    ed_h  *v;           /* their vertices */
    ed_h  *e;           /* the edge from each point to the next */
    int   *len;         /* points per loop */
    int    np, nl;
} ed_gloops;

int    ed_g_floops(ed_eset *s, ed_h f, ed_gloops *L);  /* returns nl */
void   ed_g_lfree(ed_gloops *L);
int    ed_g_dom(ed_v3 n);       /* the axis a projection drops */
int    ed_g_pin(const ed_v3 *pts, int n, int ax, ed_v3 q);
/* A point well inside the polygon (loops as in ed_gloops) on plane pl. */
int    ed_g_psample(const ed_v3 *pts, const int *len, int nl,
                    const ed_plane *pl, ed_v3 *out);
int    ed_g_fsample(ed_eset *s, ed_h f, ed_v3 *out);
int    ed_g_fhas(ed_eset *s, ed_h f, ed_v3 q);         /* q on its plane */
double ed_g_farea(ed_eset *s, ed_h f);

/* A face as triangles (tri.c): the loops as in ed_gloops (pts, len,
   nl), n the face's normal.  Into t, 3 point indices a triangle, each
   counterclockwise about n; t needs room for 3 * (np + 2 * nl) ints.
   Only the given points are used.  Returns the number of triangles. */
int    ed_g_tri(const ed_v3 *pts, const int *len, int nl, ed_v3 n, int *t);

/* Tests: 1 makes the checks below look at every vertex and edge, not
   only at those a grid finds near. */
extern int ed_g_nogrid;

/* Check every invariant of ARCHITECTURE 4.3.  Returns 0 if all hold,
   else 1 with the first problem in msg. */
int  ed_g_validate(ed_eset *s, char *msg, int msz);

/* The same, but the geometric checks only for the entities j touched:
   cheap enough to run after every interactive operation. */
int  ed_g_check(ed_eset *s, const ed_jrnl *j, char *msg, int msz);

/* A canonical text dump: independent of handles and of the order the
   model was built in.  For tests and debugging only. */
void ed_g_dump(ed_eset *s, ed_sbuf *b);

/* geom-internal: face finding in one plane.  seeds are new edges
   (insert); or ff[0..nff-1] are faces to merge across the edge xe,
   which is left out (erase). */
int  ed_g_reface(ed_eset *s, const ed_plane *pl, const ed_h *seeds,
                 int ns, const ed_h *ff, int nff, ed_h xe,
                 const ed_gopt *o);

#endif
