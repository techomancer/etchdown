/*
 * toolbar.h - the toolbars (UX_SPEC 2, ARCHITECTURE 11): "Getting
 * Started" across the top and the "Large Tool Set", two columns down
 * the left.  Made from the command registry and the layouts in
 * cmdtab.c; each button shows the command's icon (cmd/icon.h), the
 * active tool stays pressed, and a pointer that rests on a button shows
 * the menu label and key as a tooltip.
 */
#ifndef ED_TOOLBAR_H
#define ED_TOOLBAR_H

#include "ui/app.h"

enum { ED_TB_TOP, ED_TB_PALETTE, ED_TB_COUNT };

/* cmdtab.c: command names; "-" a gap (top bar), "" an empty cell (the
   palette, filled row by row, two to a row); NULL ends */
extern const char *const ed_tb_layout[];
extern const char *const ed_palette_layout[];

/* Make the bars.  The top bar goes into the main window's command area;
   the palette into the work form, left of the viewport (which is then
   attached to it while it shows). */
Widget ed_toolbar_top(ed_app *a, Widget mainw);
Widget ed_toolbar_palette(ed_app *a, Widget work, Widget viewport);
void   ed_toolbars_refresh(ed_app *a);     /* pressed and greyed states */
void   ed_toolbar_show(ed_app *a, int which, int on);
int    ed_toolbar_shown(ed_app *a, int which);

#endif
