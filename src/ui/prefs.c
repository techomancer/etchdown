/*
 * prefs.c - Edit > Preferences: the 3D mouse's settings, and the file
 * they are kept in, $HOME/.etchdown/settings.  That file holds resource
 * lines (etchdown.ndofMode: fly), merged over the others at start, so
 * every setting there can also be given in an app-defaults file or
 * with -xrm; the file wins.  Labels are resources (app.c).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xresource.h>
#include <Xm/Xm.h>
#include <Xm/Form.h>
#include <Xm/RowColumn.h>
#include <Xm/Label.h>
#include <Xm/PushB.h>
#include <Xm/ToggleB.h>
#include <Xm/Scale.h>
#include <Xm/TextF.h>
#include <Xm/Separator.h>
#include "port/ed_port.h"
#include "io/autosave.h"
#include "ui/app.h"
#include "ui/ndof.h"

static ed_app *app;
static Widget dlg, w_way, w_wayb[ED_NDOF_NWAYS], w_path, w_found;
static Widget w_fly[2], w_ts, w_rs, w_dead, w_zoom[2], w_inv[6];
static Widget w_center[2];
static int way_now;                     /* the option menu's choice */

/* ---- the file ------------------------------------------------------- */

static int file_name(char *buf, size_t n, int make)
{
    const char *h = getenv("HOME");
    char dir[1024];

    if (make) {
        if (!ed_as_dir(dir, sizeof dir))
            return 0;
    } else {
        if (h == NULL || h[0] == '\0')
            return 0;
        ed_snprintf(dir, sizeof dir, "%s/.etchdown", h);
    }
    ed_snprintf(buf, n, "%s/settings", dir);
    return 1;
}

void ed_prefs_load(ed_app *a)
{
    char f[1100];
    XrmDatabase db, xdb;

    if (!file_name(f, sizeof f, 0))
        return;
    db = XrmGetFileDatabase(f);
    if (db == NULL)
        return;
    xdb = XtDatabase(a->dpy);
    XrmMergeDatabases(db, &xdb);        /* db goes into it */
    if (a->verbose)
        fprintf(stderr, "etchdown: settings from %s\n", f);
}

static void axes(char *buf, int bits)
{
    int k = 0;

    if (bits & 1)
        buf[k++] = 'x';
    if (bits & 2)
        buf[k++] = 'y';
    if (bits & 4)
        buf[k++] = 'z';
    buf[k] = '\0';
}

static void save(ed_app *a)
{
    const ed_m3d *m = &a->m3d;
    const char *name = "EtchDown";     /* the class: Xt R4 has no
                                           XtGetApplicationNameAndClass */
    char f[1100], err[256], ip[4], ir[4];
    ed_sbuf b;

    if (!file_name(f, sizeof f, 1)) {
        ed_warn("settings not saved: no $HOME/.etchdown");
        return;
    }
    axes(ip, m->inv & 7);
    axes(ir, m->inv >> 3 & 7);
    ed_sb_init(&b);
    ed_sb_add(&b, "! EtchDown's settings: Edit > Preferences writes this "
              "file.\n");
    ed_sb_printf(&b, "%s.ndofDevice: %s\n", name, ed_ndof_words[m->way]);
    ed_sb_printf(&b, "%s.ndofPath: %s\n", name, m->path);
    ed_sb_printf(&b, "%s.ndofMode: %s\n", name, m->fly ? "fly" : "object");
    ed_sb_printf(&b, "%s.ndofTranslation: %.2f\n", name, m->tsens);
    ed_sb_printf(&b, "%s.ndofRotation: %.2f\n", name, m->rsens);
    ed_sb_printf(&b, "%s.ndofDeadzone: %.2f\n", name, m->dead);
    ed_sb_printf(&b, "%s.ndofZoom: %s\n", name, m->zoom_up ? "up"
                 : "forward");
    ed_sb_printf(&b, "%s.ndofInvertPan: %s\n", name, ip);
    ed_sb_printf(&b, "%s.ndofInvertRotate: %s\n", name, ir);
    ed_sb_printf(&b, "%s.ndofOrbitCenter: %s\n", name,
                 m->center ? "true" : "false");
    if (!ed_file_write(f, b.s, b.n, err, sizeof err))
        ed_warn("settings not saved: %s", err);
    ed_sb_free(&b);
}

/* ---- the dialog ----------------------------------------------------- */

static void show_found(void)
{
    char buf[300];
    XmString s;
    Arg args[1];

    if (app->ndof != NULL)
        ed_snprintf(buf, sizeof buf, "%s", ed_ndof_name(app->ndof));
    else
        ed_snprintf(buf, sizeof buf, "%s", app->res.ndof_hint[ED_NH_NONE] != NULL ?
                    app->res.ndof_hint[ED_NH_NONE] : "-");
    s = XmStringCreateLocalized(buf);
    XtSetArg(args[0], XmNlabelString, s);
    XtSetValues(w_found, args, 1);
    XmStringFree(s);
}

static void set_scale(Widget w, double v)
{
    Arg args[1];

    XtSetArg(args[0], XmNvalue, (int)(v * 100.0 + 0.5));
    XtSetValues(w, args, 1);
}

static double get_scale(Widget w)
{
    int v = 0;
    Arg args[1];

    XtSetArg(args[0], XmNvalue, &v);
    XtGetValues(w, args, 1);
    return v / 100.0;
}

/* the settings into the widgets */
static void fill(void)
{
    const ed_m3d *m = &app->m3d;
    Arg args[1];
    int i;

    way_now = m->way;
    if (w_wayb[m->way] != NULL) {
        XtSetArg(args[0], XmNmenuHistory, w_wayb[m->way]);
        XtSetValues(w_way, args, 1);
    }
    XmTextFieldSetString(w_path, (char *)m->path);
    XmToggleButtonSetState(w_fly[0], !m->fly, False);
    XmToggleButtonSetState(w_fly[1], m->fly, False);
    set_scale(w_ts, m->tsens);
    set_scale(w_rs, m->rsens);
    set_scale(w_dead, m->dead);
    XmToggleButtonSetState(w_zoom[0], !m->zoom_up, False);
    XmToggleButtonSetState(w_zoom[1], m->zoom_up, False);
    for (i = 0; i < 6; i++)
        XmToggleButtonSetState(w_inv[i], (m->inv >> i) & 1, False);
    XmToggleButtonSetState(w_center[0], m->center, False);
    XmToggleButtonSetState(w_center[1], !m->center, False);
    show_found();
}

/* the widgets into the settings; the device again */
static void apply(void)
{
    ed_m3d *m = &app->m3d;
    char *p;
    int i;

    m->way = way_now;
    p = XmTextFieldGetString(w_path);
    ed_strlcpy(m->path, p != NULL ? p : "", sizeof m->path);
    if (p != NULL)
        XtFree(p);
    m->fly = XmToggleButtonGetState(w_fly[1]) ? 1 : 0;
    m->tsens = ED_MAX(get_scale(w_ts), 0.01);
    m->rsens = ED_MAX(get_scale(w_rs), 0.01);
    m->dead = get_scale(w_dead);
    m->zoom_up = XmToggleButtonGetState(w_zoom[1]) ? 1 : 0;
    m->inv = 0;
    for (i = 0; i < 6; i++)
        if (XmToggleButtonGetState(w_inv[i]))
            m->inv |= 1 << i;
    m->center = XmToggleButtonGetState(w_center[0]) ? 1 : 0;
    ed_m3d_open(app);
    show_found();
    save(app);
}

static void way_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(w);
    ED_UNUSED(call);
    way_now = (int)(long)client;
}

/* 0 OK, 1 Apply, 2 Cancel */
static void button_cb(Widget w, XtPointer client, XtPointer call)
{
    int what = (int)(long)client;

    ED_UNUSED(w);
    ED_UNUSED(call);
    if (what != 2)
        apply();
    if (what != 1)
        XtUnmanageChild(dlg);
}

static Widget label(Widget parent, const char *name)
{
    Widget w = XmCreateLabel(parent, (char *)name, NULL, 0);

    XtManageChild(w);
    return w;
}

/* a row of toggles; radio: one of them */
static Widget toggles(Widget parent, const char *name, int radio,
                      const char *const *names, int n, Widget *out)
{
    Widget rc;
    Arg args[4];
    int i, k = 0;

    XtSetArg(args[k], XmNorientation, XmHORIZONTAL); k++;
    XtSetArg(args[k], XmNpacking, XmPACK_TIGHT); k++;
    if (radio) {
        rc = XmCreateRadioBox(parent, (char *)name, args, k);
    } else {
        rc = XmCreateRowColumn(parent, (char *)name, args, k);
    }
    for (i = 0; i < n; i++) {
        out[i] = XmCreateToggleButton(rc, (char *)names[i], NULL, 0);
        XtManageChild(out[i]);
    }
    XtManageChild(rc);
    return rc;
}

static Widget scale(Widget parent, const char *name, int lo, int hi)
{
    Widget w;
    Arg args[6];
    int k = 0;

    XtSetArg(args[k], XmNorientation, XmHORIZONTAL); k++;
    XtSetArg(args[k], XmNminimum, lo); k++;
    XtSetArg(args[k], XmNmaximum, hi); k++;
    XtSetArg(args[k], XmNdecimalPoints, 2); k++;
    XtSetArg(args[k], XmNshowValue, True); k++;
    w = XmCreateScale(parent, (char *)name, args, k);
    XtManageChild(w);
    return w;
}

static void build(ed_app *a)
{
    static const char *const fly[] = { "modeObject", "modeFly" };
    static const char *const zoom[] = { "zoomForward", "zoomUp" };
    static const char *const inv[] = { "x", "y", "z" };
    static const char *const ctr[] = { "centerAuto", "centerTarget" };
    Widget grid, pull, sep, rc, b, title;
    Arg args[8];
    char nm[32];
    int k, i;

    k = 0;
    XtSetArg(args[k], XmNautoUnmanage, False); k++;
    dlg = XmCreateFormDialog(a->top, "prefs", args, k);

    title = XmCreateLabel(dlg, "m3dTitle", NULL, 0);
    k = 0;
    XtSetArg(args[k], XmNtopAttachment, XmATTACH_FORM); k++;
    XtSetArg(args[k], XmNleftAttachment, XmATTACH_FORM); k++;
    XtSetArg(args[k], XmNtopOffset, 8); k++;
    XtSetArg(args[k], XmNleftOffset, 8); k++;
    XtSetValues(title, args, k);
    XtManageChild(title);

    /* label | control, a row each */
    k = 0;
    XtSetArg(args[k], XmNorientation, XmHORIZONTAL); k++;
    XtSetArg(args[k], XmNpacking, XmPACK_COLUMN); k++;
    XtSetArg(args[k], XmNnumColumns, 11); k++;
    XtSetArg(args[k], XmNtopAttachment, XmATTACH_WIDGET); k++;
    XtSetArg(args[k], XmNtopWidget, title); k++;
    XtSetArg(args[k], XmNleftAttachment, XmATTACH_FORM); k++;
    XtSetArg(args[k], XmNrightAttachment, XmATTACH_FORM); k++;
    XtSetArg(args[k], XmNleftOffset, 8); k++;
    grid = XmCreateRowColumn(dlg, "grid", args, k);

    label(grid, "deviceLabel");
    pull = XmCreatePulldownMenu(grid, "devicePulldown", NULL, 0);
    for (i = 0; i < ED_NDOF_NWAYS; i++) {
        w_wayb[i] = NULL;
        if (!ed_ndof_built(i))
            continue;
        ed_snprintf(nm, sizeof nm, "dev_%s", ed_ndof_words[i]);
        b = XmCreatePushButton(pull, nm, NULL, 0);
        XtAddCallback(b, XmNactivateCallback, way_cb, (XtPointer)(long)i);
        XtManageChild(b);
        w_wayb[i] = b;
    }
    k = 0;
    XtSetArg(args[k], XmNsubMenuId, pull); k++;
    w_way = XmCreateOptionMenu(grid, "device", args, k);
    XtManageChild(w_way);

    label(grid, "pathLabel");
    w_path = XmCreateTextField(grid, "path", NULL, 0);
    XtManageChild(w_path);

    label(grid, "foundLabel");
    w_found = label(grid, "found");

    label(grid, "modeLabel");
    toggles(grid, "mode", 1, fly, 2, w_fly);
    label(grid, "tsensLabel");
    w_ts = scale(grid, "tsens", 10, 2000);
    label(grid, "rsensLabel");
    w_rs = scale(grid, "rsens", 10, 2000);
    label(grid, "deadLabel");
    w_dead = scale(grid, "dead", 0, 50);
    label(grid, "zoomLabel");
    toggles(grid, "zoom", 1, zoom, 2, w_zoom);
    label(grid, "invPanLabel");
    toggles(grid, "invPan", 0, inv, 3, w_inv);
    label(grid, "invRotLabel");
    toggles(grid, "invRot", 0, inv, 3, w_inv + 3);
    label(grid, "centerLabel");
    toggles(grid, "center", 1, ctr, 2, w_center);
    XtManageChild(grid);

    k = 0;
    XtSetArg(args[k], XmNtopAttachment, XmATTACH_WIDGET); k++;
    XtSetArg(args[k], XmNtopWidget, grid); k++;
    XtSetArg(args[k], XmNleftAttachment, XmATTACH_FORM); k++;
    XtSetArg(args[k], XmNrightAttachment, XmATTACH_FORM); k++;
    XtSetArg(args[k], XmNtopOffset, 6); k++;
    sep = XmCreateSeparator(dlg, "sep", args, k);
    XtManageChild(sep);

    k = 0;
    XtSetArg(args[k], XmNorientation, XmHORIZONTAL); k++;
    XtSetArg(args[k], XmNpacking, XmPACK_COLUMN); k++;
    XtSetArg(args[k], XmNtopAttachment, XmATTACH_WIDGET); k++;
    XtSetArg(args[k], XmNtopWidget, sep); k++;
    XtSetArg(args[k], XmNbottomAttachment, XmATTACH_FORM); k++;
    XtSetArg(args[k], XmNrightAttachment, XmATTACH_FORM); k++;
    XtSetArg(args[k], XmNbottomOffset, 6); k++;
    XtSetArg(args[k], XmNrightOffset, 8); k++;
    rc = XmCreateRowColumn(dlg, "buttons", args, k);
    for (i = 0; i < 3; i++) {
        static const char *const bn[] = { "ok", "apply", "cancel" };
        b = XmCreatePushButton(rc, (char *)bn[i], NULL, 0);
        XtAddCallback(b, XmNactivateCallback, button_cb, (XtPointer)(long)i);
        XtManageChild(b);
        if (i == 0) {
            XtSetArg(args[0], XmNdefaultButton, b);
            XtSetValues(dlg, args, 1);
        }
    }
    XtManageChild(rc);
}

void ed_prefs_show(ed_app *a)
{
    app = a;
    if (dlg == NULL)
        build(a);
    fill();
    XtManageChild(dlg);
}
