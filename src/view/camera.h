/*
 * camera.h - orbit camera with gravity (blue/Z axis stays vertical on
 * screen, as in SketchUp), in perspective or parallel projection.
 * No X here: the unit tests use it.  Moves are in nav.h.
 */
#ifndef ED_CAMERA_H
#define ED_CAMERA_H

#include "math/vec.h"
#include "math/mat.h"

typedef struct {
    /* the camera's state */
    ed_v3  target;      /* orbit center, model mm */
    double yaw;         /* radians around blue (Z), 0 = looking from +red */
    double pitch;       /* radians above the red-green plane, +-90 deg */
    double dist;        /* eye-to-target distance, mm */
    double fov;         /* vertical field of view, radians */
    int    ortho;       /* 1 = parallel projection */

    /* derived by ed_cam_update() */
    int    w, h;        /* viewport size in pixels */
    ed_v3  eye, right, up, fwd;
    double focal;       /* perspective: focal length in pixels */
    double scale;       /* pixels per mm at the target's depth */
    double near_d;      /* near clip distance, mm (perspective only) */
    ed_m4  view;        /* world -> view: x right, y up, z depth */

    /* rays: fwd, right and up as they map (not unit after a stretch) */
    ed_v3  rf, rr, ru;
} ed_camera;

/* Guard band around the viewport for clipped 2D coordinates (pixels).
   Results always fit an X11 XSegment (16-bit) for windows < 32000 px. */
#define ED_CAM_GUARD 64.0

#define ED_CAM_DIST_MIN 1.0
#define ED_CAM_DIST_MAX 1.0e8

void ed_cam_init(ed_camera *c);
void ed_cam_orbit(ed_camera *c, double dyaw, double dpitch);
void ed_cam_update(ed_camera *c, int w, int h);
/* 1: both show the same view */
int  ed_cam_same(const ed_camera *a, const ed_camera *b);

/* Project a point; returns 0 if it is behind the near plane. */
int  ed_cam_project(const ed_camera *c, ed_v3 p, double *sx, double *sy);

/* Clip segment a-b to the near plane and to the viewport plus guard band.
   On success returns 1 and out = { x0, y0, x1, y1 } in pixels. */
int  ed_cam_segment(const ed_camera *c, ed_v3 a, ed_v3 b, double out[4]);

/* The same in two steps, for many edges that share vertices: transform
   each vertex once with ed_cam_to_view(), then clip edges. */
void ed_cam_to_view(const ed_camera *c, ed_v3 p, double v[3]);
int  ed_cam_seg_view(const ed_camera *c, const double va[3],
                     const double vb[3], double out[4]);

/* The eye ray through pixel (sx, sy); dir is a unit vector. */
void ed_cam_ray(const ed_camera *c, double sx, double sy,
                ed_v3 *org, ed_v3 *dir);

/* The point at the target's depth under pixel (sx, sy). */
ed_v3 ed_cam_at_depth(const ed_camera *c, double sx, double sy);

/* The camera as seen from a local space (a group's) that M maps to the
   world: projections take local points, rays come out in local space,
   eye, target and the directions are local.  c must be updated. */
void ed_cam_local(ed_camera *c, const ed_m4 *M);

/* Screen row of the horizon (perspective).  Below 0: all ground;
   at or beyond h: all sky. */
double ed_cam_horizon(const ed_camera *c);

#endif
