/*
 * icon.h - command icons (ARCHITECTURE 8.1, 11): original 24 x 24 art in
 * XPM text form (src/ui/icons/, made by tools/mkicons.py), and a small
 * XPM reader, so no libXpm is needed.  No X here: ui/toolbar.c turns an
 * ed_icon into a pixmap.
 */
#ifndef ED_ICON_H
#define ED_ICON_H

#define ED_ICON_MAXC 32         /* colors in one icon */

typedef struct {
    int            w, h, ncol;
    unsigned long  rgb[ED_ICON_MAXC];   /* 0xRRGGBB */
    unsigned char  none[ED_ICON_MAXC];  /* 1: transparent */
    unsigned char *px;                  /* w * h color indices, by rows */
} ed_icon;

/* The XPM text of command name's icon, or NULL if it has none. */
const char *const *ed_icon_data(const char *name);
int         ed_icon_count(void);
const char *ed_icon_name(int i);

/* Read XPM text (the array of a .xpm file: values, colors, pixels).
   Colors may be None, #RGB, #RRGGBB, #RRRRGGGGBBBB, black or white, with
   the c key (else m).  1 on success; free with ed_icon_free. */
int  ed_icon_parse(const char *const *xpm, ed_icon *ic);
void ed_icon_free(ed_icon *ic);

/* Luminance of 0xRRGGBB, 0..255 (a 1-bit display keeps < 128 dark). */
int  ed_icon_luma(unsigned long rgb);

#endif
