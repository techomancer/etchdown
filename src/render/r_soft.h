/*
 * r_soft.h - the software rasterizer: a backend that draws into memory.
 * No X: the headless driver (eddrive) uses it as it is; r_xwire.c uses it
 * for Hidden Line and Shaded, with pixels in the display's own format.
 *
 * A pixel is 1, 2 or 4 bytes.  A color is a paint: a 4 x 4 pattern of
 * pixel values (a dither where the display has few colors, 16 times one
 * value where it has the color), so the picture needs no conversion
 * afterwards.  The default is 4 bytes holding 0x00RRGGBB.
 */
#ifndef ED_R_SOFT_H
#define ED_R_SOFT_H

#include "port/ed_port.h"
#include "render/backend.h"

typedef struct {
    ed_u32 p[16];               /* by (y & 3) * 4 + (x & 3) */
} ed_paint;

/* The pixel values for 0xRRGGBB. */
typedef void (*ed_paint_fn)(void *ctx, unsigned long rgb, ed_paint *out);

ed_backend *ed_sw_create(int w, int h);

/* Pixels of bpp bytes (1, 2 or 4) with values from fn (NULL: 0x00RRGGBB,
   bpp 4).  2 and 4 are stored as the host's ed_u16 and ed_u32. */
void ed_sw_format(ed_backend *b, int bpp, ed_paint_fn fn, void *ctx);

/* mono: a white background (1-bit displays dither everything else);
   flat_sky: one sky color, no gradient (displays with few colors). */
void ed_sw_options(ed_backend *b, int mono, int flat_sky);

/* Draw the model layer into mem (rows of stride bytes, the view's
   height of them) instead of the rasterizer's own memory; NULL: its own
   again.  resize() to another size goes back to its own. */
void ed_sw_target(ed_backend *b, unsigned char *mem, int stride);

/* The model layer (no overlays): rows of *stride bytes. */
const unsigned char *ed_sw_data(ed_backend *b, int *stride);

/* What changed in the model layer since the last call: rectangles
   (x, y, w, h), at most max of them (one for everything if they do not
   fit).  Returns how many.  Hidden Line and Shaded draw again only the
   32 x 32 tiles that a face or line touched. */
int ed_sw_damage(ed_backend *b, int *r, int max);

/* The composed image as w * h RGB triples, top row first (the default
   format only). */
const unsigned char *ed_sw_pixels(ed_backend *b, int *w, int *h);

/* Write the composed image as a binary PPM.  0: could not write. */
int ed_sw_write_ppm(ed_backend *b, const char *path);

#endif
