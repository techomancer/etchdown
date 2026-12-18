/* visual.c - viewport visual selection that skips overlay planes. */
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#include "ui/visual.h"

#define MAX_OVL 64

int ed_vis_overlays(Display *dpy, int scr, ed_ovl *out, int max)
{
    Atom prop, type;
    int fmt = 0, cnt = 0;
    unsigned long n = 0, after = 0, i;
    unsigned char *data = NULL;
    long *v;

    prop = XInternAtom(dpy, "SERVER_OVERLAY_VISUALS", True);
    if (prop == None)
        return 0;
    if (XGetWindowProperty(dpy, RootWindow(dpy, scr), prop, 0L, 1024L,
                           False, AnyPropertyType, &type, &fmt, &n, &after,
                           &data) != Success)
        return 0;
    if (data != NULL && fmt == 32) {
        /* Format-32 data arrives as long[], even where long is 64-bit.
           Each entry: visual id, transparent type, value, layer. */
        v = (long *)data;
        for (i = 0; i + 3 < n && cnt < max; i += 4) {
            out[cnt].id = (unsigned long)v[i] & 0xFFFFFFFFUL;
            out[cnt].ttype = v[i + 1];
            out[cnt].tvalue = v[i + 2];
            /* the layer is a signed 32-bit value (underlays are < 0) */
            out[cnt].layer = (long)(ed_i32)((unsigned long)v[i + 3] &
                                            0xFFFFFFFFUL);
            cnt++;
        }
    }
    if (data != NULL)
        XFree((char *)data);
    return cnt;
}

int ed_vis_layer(const ed_ovl *ovl, int n, VisualID id)
{
    int i;

    for (i = 0; i < n; i++)
        if (ovl[i].id == (unsigned long)id)
            return (int)ovl[i].layer;
    return 0;
}

/* Preference among image-plane visuals when the default is unusable. */
static int rank(const XVisualInfo *v)
{
    switch (v->class) {
    case TrueColor:     /* 24 before 30: our colors have 8 bits each */
        return v->depth == 24 ? 100 : v->depth > 24 ? 95 :
               (v->depth >= 12 ? 90 : 50);
    case PseudoColor:
        return v->depth == 8 ? 80 : 60;
    case DirectColor:
        return v->depth >= 24 ? 70 : 45;
    case StaticColor:
        return 40;
    case GrayScale:
        return 30;
    default:            /* StaticGray */
        return 20 + v->depth;
    }
}

void ed_vis_choose(Display *dpy, int scr, const char *req, ed_visinfo *out)
{
    XVisualInfo tmpl, *vis;
    ed_ovl ovl[MAX_OVL];
    int nvis = 0, novl, i, pick = -1, best = -1, defidx = -1;
    Visual *defv = DefaultVisual(dpy, scr);
    VisualID defid = XVisualIDFromVisual(defv);
    unsigned long id;
    const char *why = "";

    novl = ed_vis_overlays(dpy, scr, ovl, MAX_OVL);
    tmpl.screen = scr;
    vis = XGetVisualInfo(dpy, VisualScreenMask, &tmpl, &nvis);
    if (vis == NULL)
        nvis = 0;
    for (i = 0; i < nvis; i++)
        if (vis[i].visualid == defid)
            defidx = i;

    if (req != NULL && strcmp(req, "default") == 0) {
        pick = defidx;
        why = "default visual (-visual default)";
    } else if (req != NULL && req[0] != '\0') {
        id = strtoul(req, NULL, 0);
        for (i = 0; i < nvis; i++)
            if (vis[i].visualid == id)
                pick = i;
        if (pick < 0)
            ed_warn("visual %s is not on this screen; choosing one", req);
        else
            why = "requested with -visual";
    }

    if (pick < 0 && defidx >= 0 && ed_vis_layer(ovl, novl, defid) == 0) {
        pick = defidx;
        why = novl > 0 ? "default visual, image planes" : "default visual";
    }
    if (pick < 0) {
        for (i = 0; i < nvis; i++) {
            if (ed_vis_layer(ovl, novl, vis[i].visualid) != 0)
                continue;
            if (rank(&vis[i]) > best) {
                best = rank(&vis[i]);
                pick = i;
            }
        }
        if (pick >= 0)
            why = "image planes (default is an overlay)";
    }
    if (pick < 0) {
        pick = defidx;
        why = "default visual (no image-plane visual)";
    }

    memset(out, 0, sizeof *out);
    if (pick >= 0) {
        out->visual = vis[pick].visual;
        out->id = vis[pick].visualid;
        out->depth = vis[pick].depth;
        out->cls = vis[pick].class;
        out->cmap_size = vis[pick].colormap_size;
    } else {
        out->visual = defv;
        out->id = defid;
        out->depth = DefaultDepth(dpy, scr);
        out->cls = defv->class;
        out->cmap_size = DisplayCells(dpy, scr);
        why = "screen default (no visual list)";
    }
    out->is_default = (out->id == defid);
    ed_strlcpy(out->why, why, sizeof out->why);
    if (vis != NULL)
        XFree((char *)vis);
}

const char *ed_vis_class_name(int cls)
{
    switch (cls) {
    case StaticGray:  return "StaticGray";
    case GrayScale:   return "GrayScale";
    case StaticColor: return "StaticColor";
    case PseudoColor: return "PseudoColor";
    case TrueColor:   return "TrueColor";
    case DirectColor: return "DirectColor";
    }
    return "?";
}

int ed_vis_overlay(Display *dpy, int scr, VisualID under, ed_ovvis *out)
{
    ed_ovl ovl[MAX_OVL];
    XVisualInfo tmpl, *vi;
    int novl, i, nv, base;
    long layer = 0;

    memset(out, 0, sizeof *out);
    if (getenv("ETCHDOWN_NOOVL") != NULL)
        return 0;
    novl = ed_vis_overlays(dpy, scr, ovl, MAX_OVL);
    base = ed_vis_layer(ovl, novl, under);
    for (i = 0; i < novl; i++) {
        if (ovl[i].layer <= base || ovl[i].ttype != 1 ||
            (out->visual != NULL && ovl[i].layer > layer))
            continue;
        tmpl.visualid = (VisualID)ovl[i].id;
        tmpl.screen = scr;
        nv = 0;
        vi = XGetVisualInfo(dpy, VisualIDMask | VisualScreenMask, &tmpl,
                            &nv);
        if (vi == NULL)
            continue;
        if (nv > 0 && vi->depth >= 4 &&
            (vi->class == PseudoColor || vi->class == GrayScale) &&
            (out->visual == NULL || ovl[i].layer < layer ||
             vi->depth > out->depth)) {
            out->visual = vi->visual;
            out->depth = vi->depth;
            out->tpix = (unsigned long)ovl[i].tvalue;
            layer = ovl[i].layer;
        }
        XFree((char *)vi);
    }
    return out->visual != NULL;
}
