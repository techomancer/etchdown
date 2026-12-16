/*
 * tiles.h - which 32 x 32 tiles of a view changed, a byte each by rows
 * (tw a row, th rows), and the rectangles that cover them.  No X here.
 */
#ifndef ED_TILES_H
#define ED_TILES_H

#define ED_TSHIFT 5
#define ED_TSIZE  (1 << ED_TSHIFT)
#define ED_TILES(n) (((n) + ED_TSIZE - 1) >> ED_TSHIFT)

/* The marked tiles of a w x h view as rectangles (x, y, w, h), at most
   max of them: some clean tiles may be in them, when there are too many
   one for all.  Returns how many. */
int  ed_tile_rects(const unsigned char *t, int w, int h, int *r, int max);

/* Mark the tiles that the line from (x0, y0) to (x1, y1) touches, and
   what lies up to pad pixels from it.  It may go outside the view. */
void ed_tile_line(unsigned char *t, int w, int h, int x0, int y0, int x1,
                  int y1, int pad);

/* ... and those a box touches (its last row and column too) */
void ed_tile_box(unsigned char *t, int w, int h, int x0, int y0, int x1,
                 int y1);

#endif
