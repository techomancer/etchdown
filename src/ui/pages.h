/*
 * pages.h - a settings dialog in pages, as the ttr programs have it: the
 * pages' names in a list on the left, the chosen page on the right, the
 * buttons along the bottom.  A page is a column of titled frames, a
 * frame rows that start with a label; the labels of all rows get one
 * width, so the pages line up.  Every text is a resource: a page's name
 * is <dialog>.<page>.title, a frame's title and a row's label are the
 * labelString of the widget named.
 */
#ifndef ED_PAGES_H
#define ED_PAGES_H

#include <X11/Intrinsic.h>

#define ED_PG_MAX   12          /* pages */
#define ED_PG_ROWS  96          /* labelled rows, all pages */

enum { ED_PG_OK, ED_PG_APPLY, ED_PG_CANCEL };

typedef void (*ed_pg_pressed)(int which, void *data);   /* ED_PG_* */

typedef struct ed_pages {
    Widget dlg, list, content;
    Widget page[ED_PG_MAX];
    int n, shown;
    Widget lab[ED_PG_ROWS];
    int nlab;
    ed_pg_pressed pressed;
    void *data;
} ed_pages;

/* The dialog (unmanaged) and an empty page for each name. */
Widget ed_pg_create(ed_pages *p, Widget parent, const char *name,
                    const char *const *pages, int n);
/* A titled frame at the end of a page; returns the column for rows. */
Widget ed_pg_frame(ed_pages *p, Widget page, const char *name);
/* A row in a frame, led by the label named; returns the row. */
Widget ed_pg_row(ed_pages *p, Widget rows, const char *label);
/* With the pages filled: one label width, the page area as big as the
 * biggest page, then OK, Apply and Cancel. */
void ed_pg_finish(ed_pages *p, ed_pg_pressed pressed, void *data);
void ed_pg_show(ed_pages *p, int i);

#endif
