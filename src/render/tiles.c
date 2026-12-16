/*
 * tiles.c - the tiles of a view that changed (see tiles.h).
 */
#include <string.h>
#include "port/ed_port.h"
#include "render/tiles.h"

/* On each tile row the runs of marked tiles (runs with up to gap clean
   ones between count as one); a row with one run like the row above
   makes that rectangle taller.  -1: more than max. */
static int runs_of(const unsigned char *t, int tw, int th, int gap, int *r,
                   int max)
{
    const unsigned char *row;
    int tx, ty, n = 0, runs, x0, x1, k, last = -1, cur = -1;

    for (ty = 0; ty < th; ty++) {
        row = t + (long)ty * tw;
        runs = 0;
        for (tx = 0; tx < tw; tx++) {
            if (!row[tx])
                continue;
            x0 = x1 = tx;
            for (k = tx + 1; k < tw && k - x1 <= gap + 1; k++)
                if (row[k])
                    x1 = k;
            tx = x1;
            if (runs == 0 && last >= 0 && r[4 * last] == x0 << ED_TSHIFT &&
                r[4 * last + 2] == (x1 - x0 + 1) << ED_TSHIFT) {
                cur = last;
                r[4 * cur + 3] += ED_TSIZE;
            } else {
                if (n >= max)
                    return -1;
                cur = n++;
                r[4 * cur] = x0 << ED_TSHIFT;
                r[4 * cur + 1] = ty << ED_TSHIFT;
                r[4 * cur + 2] = (x1 - x0 + 1) << ED_TSHIFT;
                r[4 * cur + 3] = ED_TSIZE;
            }
            runs++;
        }
        last = runs == 1 ? cur : -1;
    }
    return n;
}

int ed_tile_rects(const unsigned char *t, int w, int h, int *r, int max)
{
    int tw = ED_TILES(w), th = ED_TILES(h), n, k;

    if (max < 1)
        return 0;
    n = runs_of(t, tw, th, 1, r, max);
    if (n < 0)
        n = runs_of(t, tw, th, tw, r, max);     /* one a row */
    if (n < 0) {
        r[0] = r[1] = 0;
        r[2] = w;
        r[3] = h;
        return 1;
    }
    for (k = 0; k < n; k++) {           /* the last tiles are cut off */
        if (r[4 * k] + r[4 * k + 2] > w)
            r[4 * k + 2] = w - r[4 * k];
        if (r[4 * k + 1] + r[4 * k + 3] > h)
            r[4 * k + 3] = h - r[4 * k + 1];
    }
    return n;
}

void ed_tile_box(unsigned char *t, int w, int h, int x0, int y0, int x1,
                 int y1)
{
    int tw = ED_TILES(w), ty;

    x0 = x0 < 0 ? 0 : x0;
    y0 = y0 < 0 ? 0 : y0;
    x1 = x1 >= w ? w - 1 : x1;
    y1 = y1 >= h ? h - 1 : y1;
    if (x0 > x1 || y0 > y1)
        return;
    x0 >>= ED_TSHIFT;
    x1 >>= ED_TSHIFT;
    for (ty = y0 >> ED_TSHIFT; ty <= y1 >> ED_TSHIFT; ty++)
        memset(t + (long)ty * tw + x0, 1, (size_t)(x1 - x0 + 1));
}

void ed_tile_line(unsigned char *t, int w, int h, int x0, int y0, int x1,
                  int y1, int pad)
{
    int lx = x0 < x1 ? x0 : x1, hx = x0 < x1 ? x1 : x0;
    int ly = y0 < y1 ? y0 : y1, hy = y0 < y1 ? y1 : y0;
    int ty, a, b, ya, yb;
    double k;

    /* most lines are short */
    if (hx - lx < ED_TSIZE || hy - ly < ED_TSIZE) {
        ed_tile_box(t, w, h, lx - pad, ly - pad, hx + pad, hy + pad);
        return;
    }
    k = (double)(x1 - x0) / (double)(y1 - y0);
    ly = ly - pad < 0 ? 0 : ly - pad;
    hy = hy + pad >= h ? h - 1 : hy + pad;
    for (ty = ly >> ED_TSHIFT; ty <= hy >> ED_TSHIFT; ty++) {
        /* where it enters and leaves the rows of these tiles */
        ya = (ty << ED_TSHIFT) - pad - 1;
        yb = ya + ED_TSIZE + 2 * pad + 2;
        a = (int)(x0 + (ya - y0) * k);
        b = (int)(x0 + (yb - y0) * k);
        if (a > b) {
            ya = a;
            a = b;
            b = ya;
        }
        a = a < lx ? lx : a;
        b = b > hx ? hx : b;
        ya = ty << ED_TSHIFT;
        ed_tile_box(t, w, h, a - pad - 1, ya, b + pad + 1, ya);
    }
}
