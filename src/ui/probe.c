/*
 * probe.c - "etchdown -probe": the display's visuals, fonts and
 * extensions.  Plain Xlib, no toolkit, so it works even if Motif is
 * misconfigured.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include "port/ed_port.h"
#include "ui/visual.h"
#include "ui/probe.h"

#define MAX_OVL 64

static void section(const char *name)
{
    printf("\n== %s\n", name);
}

static void probe_build(void)
{
    struct utsname u;

    section("build");
    printf("etchdown %s, built %s %s\n", ED_VERSION, __DATE__, __TIME__);
#if defined(__clang__)
    printf("compiler: %s\n", __VERSION__);      /* the string names clang */
#elif defined(__GNUC__)
    printf("compiler: gcc %s\n", __VERSION__);
#endif
    printf("sizes: short %d, int %d, long %d, pointer %d, float %d, "
           "double %d\n", (int)sizeof(short), (int)sizeof(int),
           (int)sizeof(long), (int)sizeof(void *), (int)sizeof(float),
           (int)sizeof(double));
    printf("byte order: %s\n",
           ed_host_big_endian() ? "big-endian" : "little-endian");
    if (uname(&u) >= 0)
        printf("uname: %s %s %s %s\n", u.sysname, u.release, u.version,
               u.machine);
}

static void probe_server(Display *dpy, int scr)
{
    XPixmapFormatValues *pf;
    const char *ds = DisplayString(dpy);
    int i, n = 0, bs;

    section("server");
    printf("display: %s (%s)\n", ds,
           (ds[0] == ':' || strncmp(ds, "unix:", 5) == 0 ||
            strncmp(ds, "localhost:", 10) == 0) ? "local" : "remote?");
    printf("vendor: %s, release %d\n", ServerVendor(dpy), VendorRelease(dpy));
    printf("protocol: X%d.%d\n", ProtocolVersion(dpy), ProtocolRevision(dpy));
    printf("screens: %d, default %d\n", ScreenCount(dpy), scr);
    printf("screen %d: %dx%d px, %dx%d mm, root depth %d, %d cells\n", scr,
           DisplayWidth(dpy, scr), DisplayHeight(dpy, scr),
           DisplayWidthMM(dpy, scr), DisplayHeightMM(dpy, scr),
           DefaultDepth(dpy, scr), DisplayCells(dpy, scr));
    printf("default visual: 0x%lx, black %lu, white %lu\n",
           (unsigned long)XVisualIDFromVisual(DefaultVisual(dpy, scr)),
           BlackPixel(dpy, scr), WhitePixel(dpy, scr));
    bs = DoesBackingStore(ScreenOfDisplay(dpy, scr));
    printf("backing store: %s, save unders: %s\n",
           bs == Always ? "always" : bs == WhenMapped ? "when mapped" : "no",
           DoesSaveUnders(ScreenOfDisplay(dpy, scr)) ? "yes" : "no");
    printf("max request: %ld bytes\n", XMaxRequestSize(dpy) * 4L);
    printf("image byte order: %s, bitmap unit %d, bit order %s, pad %d\n",
           ImageByteOrder(dpy) == MSBFirst ? "MSBFirst" : "LSBFirst",
           BitmapUnit(dpy),
           BitmapBitOrder(dpy) == MSBFirst ? "MSBFirst" : "LSBFirst",
           BitmapPad(dpy));
    pf = XListPixmapFormats(dpy, &n);
    printf("pixmap formats (depth/bpp/pad):");
    for (i = 0; i < n; i++)
        printf(" %d/%d/%d", pf[i].depth, pf[i].bits_per_pixel,
               pf[i].scanline_pad);
    printf("\n");
    if (pf != NULL)
        XFree((char *)pf);
}

static void probe_visuals(Display *dpy, int scr)
{
    XVisualInfo tmpl, *vis;
    ed_ovl ovl[MAX_OVL];
    VisualID defid = XVisualIDFromVisual(DefaultVisual(dpy, scr));
    int i, n = 0, novl;

    section("visuals");
    novl = ed_vis_overlays(dpy, scr, ovl, MAX_OVL);
    tmpl.screen = scr;
    vis = XGetVisualInfo(dpy, VisualScreenMask, &tmpl, &n);
    printf("%-6s %-12s %5s %5s %4s %-26s %5s\n", "id", "class", "depth",
           "cmap", "bits", "masks r/g/b", "layer");
    for (i = 0; i < n; i++) {
        printf("0x%-4lx %-12s %5d %5d %4d %08lx/%08lx/%08lx %5d%s\n",
               (unsigned long)vis[i].visualid,
               ed_vis_class_name(vis[i].class), vis[i].depth,
               vis[i].colormap_size, vis[i].bits_per_rgb,
               vis[i].red_mask, vis[i].green_mask, vis[i].blue_mask,
               ed_vis_layer(ovl, novl, vis[i].visualid),
               vis[i].visualid == defid ? "  default" : "");
    }
    if (vis != NULL)
        XFree((char *)vis);

    if (novl == 0) {
        printf("SERVER_OVERLAY_VISUALS: none\n");
    } else {
        printf("SERVER_OVERLAY_VISUALS (id, transparent type, value, "
               "layer):\n");
        for (i = 0; i < novl; i++)
            printf("  0x%lx %ld %ld %ld\n", ovl[i].id, ovl[i].ttype,
                   ovl[i].tvalue, ovl[i].layer);
    }
}

/* How many cells are still free in the default colormap (HPUX9.md 4)? */
static void probe_cells(Display *dpy, int scr)
{
    unsigned long pix[256];
    Visual *v = DefaultVisual(dpy, scr);
    Colormap cm = DefaultColormap(dpy, scr);
    int n = 0;

    section("default colormap");
    if (v->class != PseudoColor && v->class != GrayScale &&
        v->class != DirectColor) {
        printf("read-only visual class (%s): no free-cell count\n",
               ed_vis_class_name(v->class));
        return;
    }
    while (n < 256 && XAllocColorCells(dpy, cm, False, NULL, 0,
                                       &pix[n], 1))
        n++;
    if (n > 0)
        XFreeColors(dpy, cm, pix, n, 0);
    printf("free cells: %s%d of %d\n", n == 256 ? ">=" : "", n,
           DisplayCells(dpy, scr));
}

static void probe_extensions(Display *dpy)
{
    static const char *watch[] = {
        "MIT-SHM", "Multi-Buffering", "DOUBLE-BUFFER", "X3D-PEX", "GLX",
        "SHAPE", "XInputExtension", "SGI-GLX", "XpExtension"
    };
    char **ext;
    int i, n = 0, op, ev, err;

    section("extensions");
    ext = XListExtensions(dpy, &n);
    for (i = 0; i < n; i++)
        printf("%s%s", i ? ", " : "", ext[i]);
    printf("%s(%d)\n", n ? " " : "", n);
    if (ext != NULL)
        XFreeExtensionList(ext);
    for (i = 0; i < (int)ED_COUNT(watch); i++)
        printf("  %-16s %s\n", watch[i],
               XQueryExtension(dpy, (char *)watch[i], &op, &ev, &err) ?
               "yes" : "no");
}

static const char *keysym_name(Display *dpy, KeyCode kc, char *buf, int len)
{
    KeySym *ks, s = NoSymbol;
    int per = 0;
    char *name;

    ks = XGetKeyboardMapping(dpy, kc, 1, &per);
    if (ks != NULL) {
        if (per > 0)
            s = ks[0];
        XFree((char *)ks);
    }
    name = s != NoSymbol ? XKeysymToString(s) : NULL;
    if (name != NULL)
        return name;
    ed_snprintf(buf, (size_t)len, "kc%d", (int)kc);
    return buf;
}

static void probe_input(Display *dpy)
{
    static const char *mods[8] = {
        "Shift", "Lock", "Control", "Mod1", "Mod2", "Mod3", "Mod4", "Mod5"
    };
    unsigned char map[32];
    XModifierKeymap *mm;
    char buf[16];
    int i, j, nb, any;
    KeyCode kc;

    section("input");
    nb = XGetPointerMapping(dpy, map, (int)sizeof map);
    printf("pointer buttons: %d (map:", nb);
    for (i = 0; i < nb && i < 32; i++)
        printf(" %d", map[i]);
    printf(")\n");

    mm = XGetModifierMapping(dpy);
    if (mm == NULL)
        return;
    for (i = 0; i < 8; i++) {
        printf("  %-8s", mods[i]);
        any = 0;
        for (j = 0; j < mm->max_keypermod; j++) {
            kc = mm->modifiermap[i * mm->max_keypermod + j];
            if (kc == 0)
                continue;
            printf(" %s", keysym_name(dpy, kc, buf, (int)sizeof buf));
            any = 1;
        }
        printf("%s\n", any ? "" : " -");
    }
    XFreeModifiermap(mm);
}

static void probe_fonts(Display *dpy)
{
    static const char *pat[] = {
        "*",
        "-adobe-helvetica-*",
        "-adobe-times-*",
        "-adobe-courier-*",
        "-b&h-lucida-*",
        "-*-helvetica-medium-r-normal--12-*",
        "-*-helvetica-bold-r-normal--12-*",
        "-misc-fixed-*",
        "fixed"
    };
    char **names;
    int i, n;

    section("fonts (pattern: count)");
    for (i = 0; i < (int)ED_COUNT(pat); i++) {
        n = 0;
        names = XListFonts(dpy, (char *)pat[i], 30000, &n);
        printf("  %-40s %d\n", pat[i], n);
        if (names != NULL)
            XFreeFontNames(names);
    }
}

int ed_probe(const char *display_name, const char *visual_req)
{
    Display *dpy;
    ed_visinfo vi;
    int scr;

    probe_build();
    dpy = XOpenDisplay(display_name);
    if (dpy == NULL) {
        const char *d = display_name ? display_name : getenv("DISPLAY");
        printf("\ncannot open display \"%s\"\n", d ? d : "");
        return 1;
    }
    scr = DefaultScreen(dpy);
    probe_server(dpy, scr);
    probe_visuals(dpy, scr);
    probe_cells(dpy, scr);
    probe_extensions(dpy);
    probe_input(dpy);
    probe_fonts(dpy);

    section("etchdown would use");
    ed_vis_choose(dpy, scr, visual_req, &vi);
    printf("viewport visual: 0x%lx %s %d-bit, %s\n", (unsigned long)vi.id,
           ed_vis_class_name(vi.cls), vi.depth, vi.why);

    XCloseDisplay(dpy);
    return 0;
}
