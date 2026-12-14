/*
 * toolbar.c - the toolbars (see toolbar.h).
 *
 * Buttons: a push button for a command, a toggle button drawn as a
 * button (no indicator) for a tool or a check, so the active tool stays
 * pressed.  Their pixmaps are made here from the icons: one on the
 * button's background, one on its select color (pressed), and a greyed
 * one (insensitive): its dark pixels engraved, in the bottom shadow color
 * over the top shadow color one pixel down and right; on 1 bit, half of
 * them.  Colors come from the buttons' own colormap; when it
 * is full, or on 1-bit displays and with -mono, a color becomes black if
 * it is dark and the background if it is light (every icon has a black
 * outline).  The buttons never take the keyboard: typing stays in the
 * Measurements box.
 */
#include <string.h>
#include <Xm/Xm.h>
#include <Xm/MainW.h>
#include <Xm/RowColumn.h>
#include <Xm/PushB.h>
#include <Xm/ToggleB.h>
#include <Xm/Separator.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/DrawingA.h>
#include <X11/Shell.h>
#include "port/ed_port.h"
#include "cmd/cmd.h"
#include "cmd/icon.h"
#include "render/xcolor.h"
#include "ui/xmcompat.h"
#include "ui/toolbar.h"

#define MAXB      64        /* buttons, all bars */
#define TIP_MS    600       /* the pointer rests this long: a tooltip */

typedef struct {
    Widget        w;
    const ed_cmd *c;
    int           sens, on;     /* the state shown; -1 unknown */
} tbutton;

static tbutton bt[MAXB];
static int nbt;
static Widget bar[ED_TB_COUNT];
static int shown[ED_TB_COUNT];
static Widget vport;            /* attached to the palette while it shows */
static ed_app *app;

/* ---- pixmaps ---------------------------------------------------------- */

static struct {
    unsigned long rgb;
    Pixel         pix;
} cache[ED_ICON_MAXC * 2];
static int ncache;

static Pixel pixel(Widget w, unsigned long rgb, Pixel bg, int mono)
{
    Screen *scr = XtScreen(w);
    Colormap cmap;
    Pixel fb, p;
    Arg args[1];
    int i;

    fb = ed_icon_luma(rgb) < 128 ? BlackPixelOfScreen(scr) : bg;
    if (mono)
        return fb;
    for (i = 0; i < ncache; i++)
        if (cache[i].rgb == rgb)
            return cache[i].pix;
    XtSetArg(args[0], XmNcolormap, &cmap);
    XtGetValues(w, args, 1);
    p = ed_xc_alloc(XtDisplay(w), cmap, rgb, fb);
    if (ncache < (int)ED_COUNT(cache)) {
        cache[ncache].rgb = rgb;
        cache[ncache].pix = p;
        ncache++;
    }
    return p;
}

/* The icon on bg. */
static Pixmap pixmap(Widget w, const ed_icon *ic, Pixel bg, int mono)
{
    Display *dpy = XtDisplay(w);
    Pixmap pm;
    GC gc;
    XPoint *pt;
    Cardinal depth;
    Arg args[1];
    int i, x, y, n;

    XtSetArg(args[0], XmNdepth, &depth);
    XtGetValues(w, args, 1);
    pm = XCreatePixmap(dpy, RootWindowOfScreen(XtScreen(w)),
                       (unsigned)ic->w, (unsigned)ic->h, depth);
    gc = XCreateGC(dpy, pm, 0, NULL);
    XSetForeground(dpy, gc, bg);
    XFillRectangle(dpy, pm, gc, 0, 0, (unsigned)ic->w, (unsigned)ic->h);
    pt = (XPoint *)ed_malloc((size_t)(ic->w * ic->h) * sizeof *pt);
    for (i = 0; i < ic->ncol; i++) {
        if (ic->none[i])
            continue;
        n = 0;
        for (y = 0; y < ic->h; y++)
            for (x = 0; x < ic->w; x++)
                if (ic->px[y * ic->w + x] == i) {
                    pt[n].x = (short)x;
                    pt[n].y = (short)y;
                    n++;
                }
        if (n == 0)
            continue;
        XSetForeground(dpy, gc, pixel(w, ic->rgb[i], bg, mono));
        XDrawPoints(dpy, pm, gc, pt, n, CoordModeOrigin);
    }
    ed_free(pt);
    XFreeGC(dpy, gc);
    return pm;
}

/* The greyed icon on bg: the dark pixels, engraved (lo over hi, one
   pixel down and right); mono: half of them, black. */
static Pixmap greyed(Widget w, const ed_icon *ic, Pixel bg, Pixel hi,
                     Pixel lo, int mono)
{
    Display *dpy = XtDisplay(w);
    Pixmap pm;
    GC gc;
    XPoint *pt;
    Cardinal depth;
    Arg args[1];
    int x, y, n = 0, k;

    XtSetArg(args[0], XmNdepth, &depth);
    XtGetValues(w, args, 1);
    pm = XCreatePixmap(dpy, RootWindowOfScreen(XtScreen(w)),
                       (unsigned)ic->w, (unsigned)ic->h, depth);
    gc = XCreateGC(dpy, pm, 0, NULL);
    XSetForeground(dpy, gc, bg);
    XFillRectangle(dpy, pm, gc, 0, 0, (unsigned)ic->w, (unsigned)ic->h);
    pt = (XPoint *)ed_malloc((size_t)(ic->w * ic->h) * sizeof *pt);
    for (y = 0; y < ic->h; y++)
        for (x = 0; x < ic->w; x++) {
            k = ic->px[y * ic->w + x];
            if (ic->none[k] || ed_icon_luma(ic->rgb[k]) >= 128 ||
                (mono && (x + y) % 2 == 0))
                continue;
            pt[n].x = (short)x;
            pt[n].y = (short)y;
            n++;
        }
    if (mono) {
        XSetForeground(dpy, gc, BlackPixelOfScreen(XtScreen(w)));
    } else {
        XSetForeground(dpy, gc, hi);
        for (k = 0; k < n; k++) {
            pt[k].x++;
            pt[k].y++;
        }
        XDrawPoints(dpy, pm, gc, pt, n, CoordModeOrigin);
        for (k = 0; k < n; k++) {
            pt[k].x--;
            pt[k].y--;
        }
        XSetForeground(dpy, gc, lo);
    }
    XDrawPoints(dpy, pm, gc, pt, n, CoordModeOrigin);
    ed_free(pt);
    XFreeGC(dpy, gc);
    return pm;
}

/* ---- tooltips --------------------------------------------------------- */

static Widget tip_shell, tip_label;
static XtIntervalId tip_id;
static const ed_cmd *tip_cmd;
static int tip_x, tip_y;

static void tip_hide(void)
{
    if (tip_id != 0) {
        XtRemoveTimeOut(tip_id);
        tip_id = 0;
    }
    if (tip_shell != NULL)
        XtPopdown(tip_shell);
}

static void tip_show(XtPointer client, XtIntervalId *id)
{
    char text[128];
    XmString s;
    Arg args[3];

    ED_UNUSED(client);
    ED_UNUSED(id);
    tip_id = 0;
    if (tip_cmd == NULL)
        return;
    if (tip_shell == NULL) {
        XtSetArg(args[0], XmNallowShellResize, True);
        tip_shell = XtCreatePopupShell("tip", overrideShellWidgetClass,
                                       app->top, args, 1);
        tip_label = XmCreateLabel(tip_shell, "tipLabel", NULL, 0);
        XtManageChild(tip_label);
    }
    ed_menu_text(tip_cmd, text, sizeof text);
    s = XmStringCreateLocalized(text);
    XtSetArg(args[0], XmNlabelString, s);
    XtSetValues(tip_label, args, 1);
    XmStringFree(s);
    XtSetArg(args[0], XmNx, tip_x + 8);
    XtSetArg(args[1], XmNy, tip_y + 18);
    XtSetValues(tip_shell, args, 2);
    XtPopup(tip_shell, XtGrabNone);
}

static void tip_ev(Widget w, XtPointer client, XEvent *ev, Boolean *cont)
{
    ED_UNUSED(cont);
    tip_hide();
    if (ev->type != EnterNotify)
        return;
    tip_cmd = (const ed_cmd *)client;
    tip_x = ev->xcrossing.x_root;
    tip_y = ev->xcrossing.y_root;
    tip_id = XtAppAddTimeOut(XtWidgetToApplicationContext(w), TIP_MS,
                             tip_show, NULL);
}

/* ---- buttons ---------------------------------------------------------- */

static void run_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(w);
    ED_UNUSED(call);
    tip_hide();
    ed_cmd_run((const ed_cmd *)client);
    ed_menus_refresh(app);      /* also puts a pressed tool back */
}

static void button(Widget parent, const char *name)
{
    const ed_cmd *c = ed_cmd_find(name);
    const char *const *xpm = ed_icon_data(name);
    ed_icon ic;
    Widget w;
    Pixel bg, sel, hi, lo;
    Colormap cmap;
    XtWidgetGeometry pref;
    Dimension side;
    Arg args[8];
    int n = 0, mono;

    if (c == NULL || xpm == NULL || nbt == MAXB ||
        !ed_icon_parse(xpm, &ic)) {
        ed_warn("toolbar button \"%s\": no command or icon", name);
        return;
    }
    XtSetArg(args[n], XmNlabelType, XmPIXMAP); n++;
    XtSetArg(args[n], XmNtraversalOn, False); n++;
    XtSetArg(args[n], XmNhighlightThickness, 0); n++;
    XtSetArg(args[n], XmNmarginWidth, 1); n++;
    XtSetArg(args[n], XmNmarginHeight, 1); n++;
    if (c->kind == ED_CMD_PUSH) {
        w = XmCreatePushButton(parent, (char *)name, args, n);
        XtAddCallback(w, XmNactivateCallback, run_cb, (XtPointer)c);
    } else {
        XtSetArg(args[n], XmNindicatorOn, False); n++;
        XtSetArg(args[n], XmNshadowThickness, 2); n++;
        w = XmCreateToggleButton(parent, (char *)name, args, n);
        XtAddCallback(w, XmNvalueChangedCallback, run_cb, (XtPointer)c);
    }
    mono = app->mono || DefaultDepthOfScreen(XtScreen(w)) == 1;
    n = 0;
    XtSetArg(args[n], XmNbackground, &bg); n++;
    XtSetArg(args[n], XmNtopShadowColor, &hi); n++;
    XtSetArg(args[n], XmNbottomShadowColor, &lo); n++;
    XtSetArg(args[n], XmNselectColor, &sel); n++;
    XtGetValues(w, args, c->kind == ED_CMD_PUSH ? 3 : 4);
    n = 0;
    if (c->kind == ED_CMD_PUSH)
        sel = bg;
    else if (!mono) {
        /* a pressed tool: a darker background, as Motif makes it.  The
           IRIX schemes give toggles a red select color. */
        XtSetArg(args[0], XmNcolormap, &cmap);
        XtGetValues(w, args, 1);
        XmGetColors(XtScreen(w), cmap, bg, NULL, NULL, NULL, &sel);
        XtSetArg(args[n], XmNselectColor, sel); n++;
    }
    XtSetArg(args[n], XmNlabelPixmap, pixmap(w, &ic, bg, mono)); n++;
    XtSetArg(args[n], XmNlabelInsensitivePixmap,
             greyed(w, &ic, bg, hi, lo, mono)); n++;
    if (c->kind != ED_CMD_PUSH) {
        XtSetArg(args[n], XmNselectPixmap, pixmap(w, &ic, sel, mono));
        n++;
        XtSetArg(args[n], XmNselectInsensitivePixmap,
                 greyed(w, &ic, sel, hi, lo, mono)); n++;
    }
    XtSetValues(w, args, n);
    /* square, at the size the picture wants: Motif 1.2 keeps the height
       it gave the button before the picture.  (A horizontal row column
       with adjustMargin, the default, also gives every button the top
       and bottom margins of its tallest text: 4 + 4 more on VUE.) */
    if (XtQueryGeometry(w, NULL, &pref) != XtGeometryNo &&
        (pref.request_mode & (CWWidth | CWHeight)) == (CWWidth | CWHeight)) {
        side = pref.width > pref.height ? pref.width : pref.height;
        XtSetArg(args[0], XmNwidth, side);
        XtSetArg(args[1], XmNheight, side);
        XtSetArg(args[2], XmNrecomputeSize, False);
        XtSetValues(w, args, 3);
    }
    ed_icon_free(&ic);
    XtAddEventHandler(w, EnterWindowMask | LeaveWindowMask |
                      ButtonPressMask, False, tip_ev, (XtPointer)c);
    XtManageChild(w);
    bt[nbt].w = w;
    bt[nbt].c = c;
    bt[nbt].sens = bt[nbt].on = -1;
    nbt++;
}

/* Give a bar the size its buttons need now: Motif 1.2 keeps the first
   one (16 x 16 for the palette, 40 high for the top bar while the
   buttons were still 38) and stretches or covers the buttons. */
static void fit(Widget rc)
{
    XtWidgetGeometry pref;
    Arg args[2];

    if (XtQueryGeometry(rc, NULL, &pref) != XtGeometryNo &&
        (pref.request_mode & (CWWidth | CWHeight)) == (CWWidth | CWHeight)
        && pref.width > 16 && pref.height > 16) {
        XtSetArg(args[0], XmNwidth, pref.width);
        XtSetArg(args[1], XmNheight, pref.height);
        XtSetValues(rc, args, 2);
    }
}

Widget ed_toolbar_top(ed_app *a, Widget mainw)
{
    const char *const *p;
    Widget rc, sep;
    Arg args[6];
    int n = 0;

    app = a;
    XtSetArg(args[n], XmNorientation, XmHORIZONTAL); n++;
    XtSetArg(args[n], XmNpacking, XmPACK_TIGHT); n++;
    XtSetArg(args[n], XmNadjustMargin, False); n++;
    XtSetArg(args[n], XmNspacing, 0); n++;
    XtSetArg(args[n], XmNmarginHeight, 1); n++;
    XtSetArg(args[n], XmNmarginWidth, 2); n++;
    rc = XmCreateRowColumn(mainw, "toolbar", args, n);
    for (p = ed_tb_layout; *p != NULL; p++) {
        if (strcmp(*p, "-") == 0) {
            /* shorter than a button: a row is as high as its highest
               child, and Motif 1.2 makes a separator a font line high */
            XtSetArg(args[0], XmNorientation, XmVERTICAL);
            XtSetArg(args[1], XmNwidth, 8);
            XtSetArg(args[2], XmNheight, 24);
            sep = XmCreateSeparator(rc, "sep", args, 3);
            XtManageChild(sep);
        } else {
            button(rc, *p);
        }
    }
    fit(rc);
    bar[ED_TB_TOP] = rc;
    shown[ED_TB_TOP] = 1;
    XtManageChild(rc);
    return rc;
}

Widget ed_toolbar_palette(ed_app *a, Widget work, Widget viewport)
{
    const char *const *p;
    Widget rc, blank;
    Arg args[8];
    int n = 0, k;

    app = a;
    vport = viewport;
    for (k = 0, p = ed_palette_layout; *p != NULL; p++)
        k++;
    /* XmPACK_COLUMN with a horizontal orientation fills row by row, and
       its "columns" are then the rows: two buttons to a row */
    XtSetArg(args[n], XmNorientation, XmHORIZONTAL); n++;
    XtSetArg(args[n], XmNpacking, XmPACK_COLUMN); n++;
    XtSetArg(args[n], XmNadjustMargin, False); n++;
    XtSetArg(args[n], XmNnumColumns, (k + 1) / 2); n++;
    XtSetArg(args[n], XmNspacing, 0); n++;
    XtSetArg(args[n], XmNtopAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
    rc = XmCreateRowColumn(work, "palette", args, n);
    for (p = ed_palette_layout; *p != NULL; p++) {
        if ((*p)[0] == '\0') {
            /* an empty drawing area, 1 x 1: the column packing makes
               every cell as big as the biggest, and an empty label
               would be a font line high */
            XtSetArg(args[0], XmNwidth, 1);
            XtSetArg(args[1], XmNheight, 1);
            XtSetArg(args[2], XmNmarginWidth, 0);
            XtSetArg(args[3], XmNmarginHeight, 0);
            XtSetArg(args[4], XmNtraversalOn, False);
            blank = XmCreateDrawingArea(rc, "blank", args, 5);
            XtManageChild(blank);
        } else {
            button(rc, *p);
        }
    }
    fit(rc);
    bar[ED_TB_PALETTE] = rc;
    shown[ED_TB_PALETTE] = 0;
    return rc;
}

void ed_toolbar_show(ed_app *a, int which, int on)
{
    Arg args[2];

    ED_UNUSED(a);
    if (which < 0 || which >= ED_TB_COUNT || bar[which] == NULL ||
        shown[which] == (on != 0))
        return;
    shown[which] = on != 0;
    if (which == ED_TB_PALETTE && vport != NULL) {
        if (on) {
            XtManageChild(bar[which]);
            XtSetArg(args[0], XmNleftAttachment, XmATTACH_WIDGET);
            XtSetArg(args[1], XmNleftWidget, bar[which]);
            XtSetValues(vport, args, 2);
        } else {
            XtSetArg(args[0], XmNleftAttachment, XmATTACH_FORM);
            XtSetValues(vport, args, 1);
            XtUnmanageChild(bar[which]);
        }
        return;
    }
    if (on)
        XtManageChild(bar[which]);
    else
        XtUnmanageChild(bar[which]);
}

int ed_toolbar_shown(ed_app *a, int which)
{
    ED_UNUSED(a);
    return which >= 0 && which < ED_TB_COUNT && shown[which];
}

void ed_toolbars_refresh(ed_app *a)
{
    tbutton *b;
    int i, s, on;

    ED_UNUSED(a);
    for (i = 0; i < nbt; i++) {
        b = &bt[i];
        s = ed_cmd_enabled(b->c) ? 1 : 0;
        if (s != b->sens) {
            XtSetSensitive(b->w, s ? True : False);
            b->sens = s;
        }
        if (b->c->kind == ED_CMD_PUSH)
            continue;
        on = ed_cmd_checked(b->c) ? 1 : 0;
        if (on != b->on || (XmToggleButtonGetState(b->w) ? 1 : 0) != on) {
            XmToggleButtonSetState(b->w, on ? True : False, False);
            b->on = on;
            /* HP-UX 9 Motif 1.2 wipes the raised box of a button it
               turns off: redraw the whole button */
            if (XtIsRealized(b->w))
                XClearArea(XtDisplay(b->w), XtWindow(b->w), 0, 0, 0, 0,
                           True);
        }
    }
}
