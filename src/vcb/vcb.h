/*
 * vcb.h - the Measurements box ("value control box") parser and length
 * formatter (ARCHITECTURE 8.4, UX_SPEC 7).  Pure: no X, no document.
 * The parser returns typed values; the active tool decides what they
 * mean.
 *
 *   input  := list | '[' len ',' len ',' len ']' | '<' len ',' len ',' len '>'
 *   list   := [value] { ',' [value] }          ("40," and ",20" leave gaps)
 *   value  := len | n 's' | len 'r' | n 'x' | 'x' n | n '*' | '*' n
 *           | '/' n | n '/' | n 'deg' | n ':' n
 *   len    := number [unit] | feet-inches       (5'6"  1' 6"  3/8"  1 1/2")
 *   unit   := mm | cm | m | in | " | ft | '
 */
#ifndef ED_VCB_H
#define ED_VCB_H

enum {
    ED_VV_NONE,         /* an empty field */
    ED_VV_LEN,          /* a length: mm; bare numbers use the model units */
    ED_VV_SEGS,         /* 24s: segments or sides */
    ED_VV_RADIUS,       /* 12r */
    ED_VV_MULT,         /* 5x, x5, 5*, *5: copies */
    ED_VV_DIV,          /* /5, 5/: divide */
    ED_VV_ANGLE,        /* 35deg: degrees */
    ED_VV_RATIO         /* 1:2: rise over run */
};

enum { ED_VCB_LIST, ED_VCB_ABS, ED_VCB_REL };

#define ED_VCB_MAX 4

typedef struct {
    int    kind;        /* ED_VV_* */
    double v;           /* mm, a count, degrees or a ratio */
    double raw;         /* the number as typed (a factor, an angle...) */
    int    unit;        /* 1 if a unit was typed */
} ed_vval;

typedef struct {
    int     kind;       /* ED_VCB_* */
    int     n;          /* values */
    ed_vval v[ED_VCB_MAX];
} ed_vcb;

/* units: ED_UNIT_* (doc/model.h): what a bare number means.
   Returns 1, or 0 for a syntax error. */
int    ed_vcb_parse(const char *s, int units, ed_vcb *out);

double ed_unit_mm(int units);               /* mm per unit */
const char *ed_unit_name(int units);        /* "mm", "\"", ... */

/* A length in mm for display: "25.4mm", "1' 6\"", with prec decimals.
   A leading "~ " marks a rounded value, as in SketchUp. */
void   ed_vcb_fmt(double mm, int units, int prec, char *buf, int n);

#endif
