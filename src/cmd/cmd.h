/*
 * cmd.h - the command registry (ARCHITECTURE 8.1).  Every user action is
 * a command: menus, keyboard shortcuts and (later) toolbars and context
 * menus are all made from one table.  Labels and accelerators are X
 * resources keyed by the command's name; the table holds the behavior.
 * No X here: the table itself lives in ui/ with its exec functions.
 */
#ifndef ED_CMD_H
#define ED_CMD_H

enum { ED_CMD_PUSH, ED_CMD_TOGGLE, ED_CMD_RADIO };

typedef struct ed_cmd {
    const char *name;           /* widget and resource name */
    int         kind;           /* ED_CMD_* */
    int         key;            /* a plain key (tool shortcut), or 0 */
    int         arg;
    void      (*exec)(void *ctx, int arg);
    int       (*enabled)(void *ctx, int arg);   /* NULL: always */
    int       (*checked)(void *ctx, int arg);   /* toggles and radios */
} ed_cmd;

/* The table must stay alive; registering again replaces it. */
void          ed_cmd_register(const ed_cmd *table, int n, void *ctx);
const ed_cmd *ed_cmd_find(const char *name);
const ed_cmd *ed_cmd_key(int key);          /* case-insensitive */
int           ed_cmd_count(void);
const ed_cmd *ed_cmd_at(int i);

/* Run a command if it is enabled; returns 1 if it ran. */
int           ed_cmd_run(const ed_cmd *c);
int           ed_cmd_enabled(const ed_cmd *c);
int           ed_cmd_checked(const ed_cmd *c);

#endif
