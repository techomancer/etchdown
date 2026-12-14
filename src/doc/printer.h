/*
 * printer.h - printer profiles: a name and the bed's size (UX_SPEC 9.7).
 * The list comes from EtchDown*printers, "Name: W x D x H" entries
 * split by ";"; the model keeps the one chosen (ed_model.bed, .bedname)
 * and its file names it.
 */
#ifndef ED_PRINTER_H
#define ED_PRINTER_H

#include "math/vec.h"

#define ED_PR_NAME 48
#define ED_PR_MAX  32

typedef struct {
    char  name[ED_PR_NAME];
    ed_v3 bed;                  /* mm, each > 0 */
} ed_printer;

/* Parse list into out (at most max).  Returns the number read; an entry
   that is not "Name: W x D x H" with sizes over 0 and at most 10 m is
   skipped and counted in *bad (may be NULL). */
int ed_pr_parse(const char *list, ed_printer *out, int max, int *bad);

/* the entry of p (n of them) with this name and size, or -1 */
int ed_pr_find(const ed_printer *p, int n, const char *name, ed_v3 bed);

#endif
