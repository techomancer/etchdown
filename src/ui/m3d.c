/*
 * m3d.c - the 3D mouse in the app: its settings (resources, or
 * Edit > Preferences), the device (ndof.c) and what its buttons do.
 * Motion moves the view (viewport.c, ed_vp_ndof).  The buttons do what
 * Blender's keymap has them do (blender_default.py), so a hand used to
 * Blender finds the same things here:
 *
 *   Menu      Edit > Preferences (Blender: its 3D mouse settings)
 *   Fit       Zoom Extents (Blender: View Selected)
 *   Top, Front, Right, Back, Left, Bottom: those views; ISO: Iso
 *   Esc       Esc; Shift, Ctrl: the view moves as with those keys held
 *   + and -   faster, slower
 *   Rotate, Pan/Zoom, Dom: rotation off, pan and zoom off, the dominant
 *             axis alone (3Dconnexion's names for them)
 *   1 to 12   nothing
 *
 * Those are the key map's (cmd/bind.c) bindings in every preset, so
 * Edit > Preferences > Keys gives any button any action; Shift and Ctrl
 * hold their keys only while no action has them.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <Xm/Xm.h>
#include "port/ed_port.h"
#include "cmd/cmd.h"
#include "ui/app.h"
#include "ui/viewport.h"
#include "ui/ndof.h"

static void note(ed_app *a, int which);

static double num(const char *s, double def, double lo, double hi)
{
    double v;

    if (s == NULL || s[0] == '\0')
        return def;
    v = atof(s);
    return v < lo ? lo : v > hi ? hi : v;
}

/* "xz": bits 0 and 2 */
static int axes(const char *s)
{
    int b = 0;

    for (; s != NULL && *s != '\0'; s++) {
        if (*s == 'x' || *s == 'X')
            b |= 1;
        else if (*s == 'y' || *s == 'Y')
            b |= 2;
        else if (*s == 'z' || *s == 'Z')
            b |= 4;
    }
    return b;
}

void ed_m3d_init(ed_app *a)
{
    ed_m3d *m = &a->m3d;
    const ed_res *r = &a->res;

    if (ed_bind_nndof != ED_NB_COUNT)
        ed_warn("3D mouse: cmd/bind.c names %d buttons, ndof.h %d",
                ed_bind_nndof, ED_NB_COUNT);

    memset(m, 0, sizeof *m);
    m->way = ed_ndof_way(r->ndof_device);
    ed_strlcpy(m->path, r->ndof_path != NULL ? r->ndof_path : "",
               sizeof m->path);
    m->fly = r->ndof_mode != NULL && strcmp(r->ndof_mode, "fly") == 0;
    m->tsens = num(r->ndof_tsens, 4.0, 0.01, 50.0);
    m->rsens = num(r->ndof_rsens, 4.0, 0.01, 50.0);
    m->dead = num(r->ndof_dead, 0.0, 0.0, 0.9);
    m->zoom_up = r->ndof_zoom != NULL && strcmp(r->ndof_zoom, "up") == 0;
    m->inv = axes(r->ndof_inv_pan) | axes(r->ndof_inv_rot) << 3;
    m->center = r->ndof_center != 0;
}

/* One of our windows has the keyboard focus: it, or a window of the
   window manager's around one of ours. */
int ed_m3d_focused(ed_app *a)
{
    Window f, w, root, parent, *kids;
    unsigned int nk;
    int rev, i;

    XGetInputFocus(a->dpy, &f, &rev);
    if (f == PointerRoot)
        return 1;
    if (f == None)
        return 0;
    for (w = f, i = 0; i < 32; i++) {           /* ours, or in ours */
        if (XtWindowToWidget(a->dpy, w) != NULL ||
            (a->vp != NULL && ed_vp_owns(a->vp, w)))
            return 1;
        if (!XQueryTree(a->dpy, w, &root, &parent, &kids, &nk))
            return 0;
        if (kids != NULL)
            XFree((char *)kids);
        if (parent == root || parent == None)
            break;
        w = parent;
    }
    for (w = XtWindow(a->top), i = 0; i < 32; i++) {   /* around ours */
        if (!XQueryTree(a->dpy, w, &root, &parent, &kids, &nk))
            return 0;
        if (kids != NULL)
            XFree((char *)kids);
        if (parent == root || parent == None)
            return 0;
        if (parent == f)
            return 1;
        w = parent;
    }
    return 0;
}

void ed_m3d_fly(ed_app *a, int fly)
{
    double z[3];

    z[0] = z[1] = z[2] = 0.0;
    if (a->vp != NULL)
        ed_vp_ndof(a->vp, z, z);        /* a move starts again */
    a->m3d.fly = fly != 0;
    note(a, a->m3d.fly ? ED_NH_FLY : ED_NH_MODEL);
    ed_menus_refresh(a);
}

static void note(ed_app *a, int which)
{
    if (a->res.ndof_hint[which] != NULL)
        ed_app_hint(a, a->res.ndof_hint[which]);
}

static void motion_cb(void *ctx, const double t[3], const double r[3])
{
    ed_app *a = (ed_app *)ctx;

    if (a->vp != NULL)
        ed_vp_ndof(a->vp, t, r);
}

/* its buttons' own actions (commands in cmdtab.c) */
void ed_m3d_do(ed_app *a, int what)
{
    ed_m3d *m = &a->m3d;
    char text[256];
    double f;

    switch (what) {
    case ED_M3_ROTATE:
        m->lock_rot = !m->lock_rot;
        note(a, m->lock_rot ? ED_NH_ROT_OFF : ED_NH_ROT_ON);
        return;
    case ED_M3_PANZOOM:
        m->lock_pan = !m->lock_pan;
        note(a, m->lock_pan ? ED_NH_PAN_OFF : ED_NH_PAN_ON);
        return;
    case ED_M3_DOMINANT:
        m->dominant = !m->dominant;
        note(a, m->dominant ? ED_NH_DOM_ON : ED_NH_DOM_OFF);
        return;
    default:
        /* Blender: the pan speed by 1.1; here both, as the buttons say
           "faster" */
        f = what == ED_M3_FASTER ? 1.1 : 1.0 / 1.1;
        m->tsens = ED_MIN(ED_MAX(m->tsens * f, 0.01), 50.0);
        m->rsens = ED_MIN(ED_MAX(m->rsens * f, 0.01), 50.0);
        if (a->res.ndof_hint[ED_NH_SPEED] != NULL) {
            ed_snprintf(text, sizeof text, a->res.ndof_hint[ED_NH_SPEED],
                        m->tsens, m->rsens);
            ed_app_hint(a, text);
        }
    }
}

static int bound(ed_app *a, int nb)
{
    ed_combo c;

    c.src = ED_BS_NDOF;
    c.mods = 0;
    c.code = (unsigned long)nb;
    return ed_keys_find(a, &c) >= 0;
}

static void button_cb(void *ctx, int nb, int raw, int press)
{
    ed_app *a = (ed_app *)ctx;
    ed_m3d *m = &a->m3d;

    ED_UNUSED(raw);
    if (press && nb > ED_NB_NONE && ed_keys_capture_take(a, nb))
        return;                         /* Preferences > Keys: Capture */
    if (nb == ED_NB_SHIFT && !bound(a, nb)) {
        m->shift = press;
        return;
    }
    if (nb == ED_NB_CTRL && !bound(a, nb)) {
        m->ctrl = press;
        return;
    }
    if (press && nb > ED_NB_NONE && a->vp != NULL && ed_m3d_focused(a))
        ed_keys_ndof(a, nb);
}

void ed_m3d_close(ed_app *a)
{
    double z[3];

    if (a->ndof == NULL)
        return;
    ed_ndof_close(a->ndof);
    a->ndof = NULL;
    z[0] = z[1] = z[2] = 0.0;
    if (a->vp != NULL)
        ed_vp_ndof(a->vp, z, z);        /* the view stops */
}

void ed_m3d_open(ed_app *a)
{
    ed_m3d_close(a);
    if (a->vp == NULL)
        return;
    a->m3d.shift = a->m3d.ctrl = 0;
    a->ndof = ed_ndof_open(a->ctx, a->dpy, XtWindow(a->top),
                           ed_vp_window(a->vp), a->m3d.way, a->m3d.path,
                           motion_cb, button_cb, (void *)a, a->verbose);
}
