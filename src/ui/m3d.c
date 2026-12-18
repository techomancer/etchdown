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
 * ndofButtons gives any of them a command instead, by Blender's names:
 * "1:ndofFly rotate:previous".
 */
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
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

static void run(ed_app *a, const char *name)
{
    const ed_cmd *c = ed_cmd_find(name);

    if (c == NULL) {
        ed_warn("3D mouse: no command \"%s\"", name);
        return;
    }
    ed_cmd_run(c);
    ed_menus_refresh(a);
}

/* Blender's names for the buttons (ED_NB_*), as ndofButtons has them;
   numbered ones are 1 to 12 */
static const char *const nb_names[ED_NB_COUNT] = {
    "", "menu", "fit", "top", "left", "right", "front", "bottom", "back",
    "rollcw", "rollccw", "iso1", "iso2",
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12",
    "esc", "alt", "shift", "ctrl", "rotate", "panzoom", "dominant",
    "plus", "minus"
};

static int same_word(const char *s, const char *w, size_t k)
{
    size_t i;

    for (i = 0; i < k; i++)
        if (tolower((unsigned char)s[i]) != w[i])
            return 0;
    return 1;
}

/* ndofButtons "1:top rotate:ndofFly": the command for button nb, if
   one is named */
static const char *assigned(ed_app *a, int nb, char *buf, size_t n)
{
    const char *s = a->res.ndof_buttons, *name = nb_names[nb];
    size_t l, k = strlen(name);

    while (k > 0 && s != NULL && *s != '\0') {
        while (*s == ' ' || *s == '\t' || *s == ',')
            s++;
        for (l = 0; s[l] != '\0' && s[l] != ':' && s[l] != ' ' &&
                    s[l] != ','; l++)
            ;
        if (s[l] == ':' && l == k && same_word(s, name, k)) {
            s += l + 1;
            for (l = 0; s[l] != '\0' && s[l] != ' ' && s[l] != ',' &&
                        s[l] != '\t'; l++)
                ;
            if (l == 0 || l >= n)
                return NULL;
            memcpy(buf, s, l);
            buf[l] = '\0';
            return buf;
        }
        while (*s != '\0' && *s != ' ' && *s != ',' && *s != '\t')
            s++;
    }
    return NULL;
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

static void button_cb(void *ctx, int nb, int raw, int press)
{
    ed_app *a = (ed_app *)ctx;
    ed_m3d *m = &a->m3d;
    const char *cmd = NULL;
    char buf[64], text[256];
    double f;

    ED_UNUSED(raw);
    if (nb > ED_NB_NONE && nb < ED_NB_COUNT &&
        (cmd = assigned(a, nb, buf, sizeof buf)) != NULL) {
        if (press && a->vp != NULL && ed_m3d_focused(a))
            run(a, cmd);                /* ndofButtons wins */
        return;
    }
    if (nb == ED_NB_SHIFT) {
        m->shift = press;
        return;
    }
    if (nb == ED_NB_CTRL) {
        m->ctrl = press;
        return;
    }
    if (!press || a->vp == NULL || !ed_m3d_focused(a))
        return;
    switch (nb) {
    case ED_NB_MENU:     ed_prefs_show(a); return;
    case ED_NB_FIT:      cmd = "zoomExtents"; break;
    case ED_NB_TOP:      cmd = "top"; break;
    case ED_NB_FRONT:    cmd = "front"; break;
    case ED_NB_RIGHT:    cmd = "right"; break;
    case ED_NB_BACK:     cmd = "back"; break;
    case ED_NB_LEFT:     cmd = "left"; break;
    case ED_NB_BOTTOM:   cmd = "bottom"; break;
    case ED_NB_ISO1:
    case ED_NB_ISO2:     cmd = "iso"; break;
    case ED_NB_ESC:
        ed_vp_escape(a->vp);
        ed_menus_refresh(a);
        return;
    case ED_NB_ROTATE:
        m->lock_rot = !m->lock_rot;
        note(a, m->lock_rot ? ED_NH_ROT_OFF : ED_NH_ROT_ON);
        return;
    case ED_NB_PANZOOM:
        m->lock_pan = !m->lock_pan;
        note(a, m->lock_pan ? ED_NH_PAN_OFF : ED_NH_PAN_ON);
        return;
    case ED_NB_DOMINANT:
        m->dominant = !m->dominant;
        note(a, m->dominant ? ED_NH_DOM_ON : ED_NH_DOM_OFF);
        return;
    case ED_NB_PLUS:
    case ED_NB_MINUS:
        /* Blender: the pan speed by 1.1; here both, as the buttons say
           "faster" */
        f = nb == ED_NB_PLUS ? 1.1 : 1.0 / 1.1;
        m->tsens = ED_MIN(ED_MAX(m->tsens * f, 0.01), 50.0);
        m->rsens = ED_MIN(ED_MAX(m->rsens * f, 0.01), 50.0);
        if (a->res.ndof_hint[ED_NH_SPEED] != NULL) {
            ed_snprintf(text, sizeof text, a->res.ndof_hint[ED_NH_SPEED],
                        m->tsens, m->rsens);
            ed_app_hint(a, text);
        }
        return;
    default:
        break;
    }
    if (cmd != NULL)
        run(a, cmd);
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
