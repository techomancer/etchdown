/* camera.c - orbit camera, projection and segment clipping. */
#include <math.h>
#include "port/ed_port.h"
#include "view/camera.h"

#define PITCH_MAX ED_DEG(90.0)

void ed_cam_init(ed_camera *c)
{
    c->target = ed_v3_make(0.0, 0.0, 0.0);
    c->yaw = ED_DEG(-110.0);       /* from the front, a little to the left */
    c->pitch = ED_DEG(10.0);       /* low enough to show the horizon */
    c->dist = 5000.0;
    c->fov = ED_DEG(35.0);         /* SketchUp's default field of view */
    c->ortho = 0;
    ed_cam_update(c, 1, 1);
}

void ed_cam_orbit(ed_camera *c, double dyaw, double dpitch)
{
    c->yaw = fmod(c->yaw + dyaw, 2.0 * ED_PI);
    c->pitch += dpitch;
    if (c->pitch > PITCH_MAX)
        c->pitch = PITCH_MAX;
    if (c->pitch < -PITCH_MAX)
        c->pitch = -PITCH_MAX;
}

void ed_cam_update(ed_camera *c, int w, int h)
{
    double cp = cos(c->pitch), sp = sin(c->pitch);
    double cy = cos(c->yaw), sy = sin(c->yaw);

    if (w < 1)
        w = 1;
    if (h < 1)
        h = 1;
    c->w = w;
    c->h = h;
    if (c->dist < ED_CAM_DIST_MIN)
        c->dist = ED_CAM_DIST_MIN;
    if (c->dist > ED_CAM_DIST_MAX)
        c->dist = ED_CAM_DIST_MAX;

    /* The right vector comes from the yaw alone, so straight up and
       straight down (Top and Bottom views) have no singularity. */
    c->fwd = ed_v3_make(-cp * cy, -cp * sy, -sp);
    c->eye = ed_v3_sub(c->target, ed_v3_scale(c->fwd, c->dist));
    c->right = ed_v3_make(-sy, cy, 0.0);
    c->up = ed_v3_cross(c->right, c->fwd);
    ed_m4_frame(&c->view, c->eye, c->right, c->up, c->fwd);
    c->rf = c->fwd;
    c->rr = c->right;
    c->ru = c->up;

    c->focal = (h * 0.5) / tan(c->fov * 0.5);
    c->scale = c->focal / c->dist;
    c->near_d = c->dist * 0.001;
    if (c->near_d > 1.0)
        c->near_d = 1.0;
    if (c->near_d < 0.001)
        c->near_d = 0.001;
}

int ed_cam_same(const ed_camera *a, const ed_camera *b)
{
    return a->target.x == b->target.x && a->target.y == b->target.y &&
           a->target.z == b->target.z && a->yaw == b->yaw &&
           a->pitch == b->pitch && a->dist == b->dist && a->fov == b->fov &&
           a->ortho == b->ortho && a->w == b->w && a->h == b->h;
}

void ed_cam_to_view(const ed_camera *c, ed_v3 p, double v[3])
{
    ed_v3 r = ed_m4_point(&c->view, p);

    v[0] = r.x;
    v[1] = r.y;
    v[2] = r.z;
}

int ed_cam_project(const ed_camera *c, ed_v3 p, double *sx, double *sy)
{
    double v[3];

    ed_cam_to_view(c, p, v);
    if (c->ortho) {
        *sx = c->w * 0.5 + c->scale * v[0];
        *sy = c->h * 0.5 - c->scale * v[1];
        return 1;
    }
    if (v[2] < c->near_d)
        return 0;
    *sx = c->w * 0.5 + c->focal * v[0] / v[2];
    *sy = c->h * 0.5 - c->focal * v[1] / v[2];
    return 1;
}

/* One Liang-Barsky boundary test. */
static int lb_edge(double p, double q, double *t0, double *t1)
{
    double r;

    if (p == 0.0)
        return q >= 0.0;
    r = q / p;
    if (p < 0.0) {
        if (r > *t1)
            return 0;
        if (r > *t0)
            *t0 = r;
    } else {
        if (r < *t0)
            return 0;
        if (r < *t1)
            *t1 = r;
    }
    return 1;
}

int ed_cam_seg_view(const ed_camera *c, const double va_in[3],
                    const double vb_in[3], double out[4])
{
    double va[3], vb[3], t, x0, y0, x1, y1, dx, dy, t0, t1;
    double xmin, ymin, xmax, ymax;
    int i;

    for (i = 0; i < 3; i++) {
        va[i] = va_in[i];
        vb[i] = vb_in[i];
    }

    if (c->ortho) {
        x0 = c->w * 0.5 + c->scale * va[0];
        y0 = c->h * 0.5 - c->scale * va[1];
        x1 = c->w * 0.5 + c->scale * vb[0];
        y1 = c->h * 0.5 - c->scale * vb[1];
    } else {
        /* near plane */
        if (va[2] < c->near_d && vb[2] < c->near_d)
            return 0;
        if (va[2] < c->near_d) {
            t = (c->near_d - va[2]) / (vb[2] - va[2]);
            va[0] += t * (vb[0] - va[0]);
            va[1] += t * (vb[1] - va[1]);
            va[2] = c->near_d;
        } else if (vb[2] < c->near_d) {
            t = (c->near_d - vb[2]) / (va[2] - vb[2]);
            vb[0] += t * (va[0] - vb[0]);
            vb[1] += t * (va[1] - vb[1]);
            vb[2] = c->near_d;
        }
        x0 = c->w * 0.5 + c->focal * va[0] / va[2];
        y0 = c->h * 0.5 - c->focal * va[1] / va[2];
        x1 = c->w * 0.5 + c->focal * vb[0] / vb[2];
        y1 = c->h * 0.5 - c->focal * vb[1] / vb[2];
    }

    /* viewport plus guard band */
    xmin = -ED_CAM_GUARD;
    ymin = -ED_CAM_GUARD;
    xmax = c->w + ED_CAM_GUARD;
    ymax = c->h + ED_CAM_GUARD;
    dx = x1 - x0;
    dy = y1 - y0;
    t0 = 0.0;
    t1 = 1.0;
    if (!lb_edge(-dx, x0 - xmin, &t0, &t1) ||
        !lb_edge(dx, xmax - x0, &t0, &t1) ||
        !lb_edge(-dy, y0 - ymin, &t0, &t1) ||
        !lb_edge(dy, ymax - y0, &t0, &t1))
        return 0;

    out[0] = x0 + t0 * dx;
    out[1] = y0 + t0 * dy;
    out[2] = x0 + t1 * dx;
    out[3] = y0 + t1 * dy;
    return 1;
}

int ed_cam_segment(const ed_camera *c, ed_v3 a, ed_v3 b, double out[4])
{
    double va[3], vb[3];

    ed_cam_to_view(c, a, va);
    ed_cam_to_view(c, b, vb);
    return ed_cam_seg_view(c, va, vb, out);
}

void ed_cam_ray(const ed_camera *c, double sx, double sy,
                ed_v3 *org, ed_v3 *dir)
{
    double u = sx - c->w * 0.5, v = c->h * 0.5 - sy;

    if (c->ortho) {
        *org = ed_v3_add(c->eye,
                         ed_v3_add(ed_v3_scale(c->rr, u / c->scale),
                                   ed_v3_scale(c->ru, v / c->scale)));
        *dir = c->fwd;
        return;
    }
    *org = c->eye;
    *dir = ed_v3_norm(ed_v3_add(c->rf,
                                ed_v3_add(ed_v3_scale(c->rr, u / c->focal),
                                          ed_v3_scale(c->ru, v / c->focal))));
}

ed_v3 ed_cam_at_depth(const ed_camera *c, double sx, double sy)
{
    double u = (sx - c->w * 0.5) / c->scale, v = (c->h * 0.5 - sy) / c->scale;

    /* at the target's depth, a pixel is 1/scale mm in both projections */
    return ed_v3_add(c->target, ed_v3_add(ed_v3_scale(c->rr, u),
                                          ed_v3_scale(c->ru, v)));
}

void ed_cam_local(ed_camera *c, const ed_m4 *M)
{
    ed_m4 I, V;

    if (!ed_m4_inv_affine(&I, M))
        return;
    ed_m4_mul(&V, &c->view, M);
    c->view = V;
    c->eye = ed_m4_point(&I, c->eye);
    c->target = ed_m4_point(&I, c->target);
    c->rf = ed_m4_dir(&I, c->rf);
    c->rr = ed_m4_dir(&I, c->rr);
    c->ru = ed_m4_dir(&I, c->ru);
    c->fwd = ed_v3_norm(c->rf);
    c->right = ed_v3_norm(c->rr);
    c->up = ed_v3_norm(c->ru);
}

double ed_cam_horizon(const ed_camera *c)
{
    if (c->pitch > ED_DEG(89.0))
        return -1.0;
    if (c->pitch < ED_DEG(-89.0))
        return c->h + 1.0;
    return c->h * 0.5 - c->focal * tan(c->pitch);
}
