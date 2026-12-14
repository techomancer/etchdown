/* cmd.c - the command registry. */
#include <ctype.h>
#include <string.h>
#include "cmd/cmd.h"

static const ed_cmd *tab;
static int ntab;
static void *tctx;

void ed_cmd_register(const ed_cmd *table, int n, void *ctx)
{
    tab = table;
    ntab = n;
    tctx = ctx;
}

const ed_cmd *ed_cmd_find(const char *name)
{
    int i;

    for (i = 0; i < ntab; i++)
        if (strcmp(tab[i].name, name) == 0)
            return &tab[i];
    return NULL;
}

const ed_cmd *ed_cmd_key(int key)
{
    int i;

    if (key == 0)
        return NULL;
    key = tolower(key);
    for (i = 0; i < ntab; i++)
        if (tab[i].key != 0 && tolower(tab[i].key) == key)
            return &tab[i];
    return NULL;
}

int ed_cmd_count(void)
{
    return ntab;
}

const ed_cmd *ed_cmd_at(int i)
{
    return i >= 0 && i < ntab ? &tab[i] : NULL;
}

int ed_cmd_enabled(const ed_cmd *c)
{
    return c != NULL && (c->enabled == NULL || c->enabled(tctx, c->arg));
}

int ed_cmd_checked(const ed_cmd *c)
{
    return c != NULL && c->checked != NULL && c->checked(tctx, c->arg);
}

int ed_cmd_run(const ed_cmd *c)
{
    if (!ed_cmd_enabled(c) || c->exec == NULL)
        return 0;
    c->exec(tctx, c->arg);
    return 1;
}
