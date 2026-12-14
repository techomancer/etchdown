/*
 * outline.c - the Outliner's tree (see outline.h).
 */
#include <string.h>
#include "port/ed_port.h"
#include "doc/outline.h"

static const ed_eset *set_of(const ed_model *m, int k)
{
    return k == 0 ? &m->s : m->sets[k];
}

static void walk(const ed_model *m, int k, ed_orow *at, int depth,
                 ed_orow *rows, int *n)
{
    const ed_eset *s = set_of(m, k);
    int i, d;

    for (i = 1; i < ED_GN(s, ED_GI) && *n < ED_OL_MAX; i++) {
        if (!ed_g_alive(s, ED_GI, (ed_h)i))
            continue;
        d = (int)ED_GIP(s, i)->def;
        if (d <= 0 || d >= m->nsets)
            continue;
        rows[*n] = *at;
        rows[*n].depth = depth + 1;
        rows[*n].path[depth] = (ed_h)i;
        rows[*n].def = d;
        (*n)++;
        if (depth + 1 < ED_MD_DEPTH)
            walk(m, d, &rows[*n - 1], depth + 1, rows, n);
    }
}

int ed_ol_build(const ed_model *m, ed_orow **rows)
{
    int n = 0;

    *rows = (ed_orow *)ed_calloc(ED_OL_MAX + 1, sizeof(ed_orow));
    (*rows)[0].depth = 0;
    (*rows)[0].def = 0;
    n = 1;
    walk(m, 0, &(*rows)[0], 0, *rows, &n);
    return n;
}

void ed_ol_text(const ed_model *m, const ed_orow *r, const char *model,
                const char *group, ed_sbuf *b)
{
    const ed_eset *s = &m->s;
    const ed_ginst *in = NULL;
    int i;

    ed_sb_clear(b);
    if (r->depth == 0) {
        ed_sb_add(b, model);
        return;
    }
    for (i = 0; i < r->depth; i++) {
        ed_sb_add(b, "  ");
        in = ED_GIP(s, r->path[i]);
        if (i + 1 < r->depth)
            s = set_of(m, (int)in->def);
    }
    if (ed_md_is_comp(m, r->def))
        ed_sb_printf(b, "<%s>", ed_md_def_name(m, r->def));
    else
        ed_sb_add(b, group);
    if (in != NULL && (in->fl & ED_I_HIDDEN))
        ed_sb_add(b, " (hidden)");
    if (in != NULL && (in->fl & ED_I_LOCKED))
        ed_sb_add(b, " (locked)");
}

void ed_ol_pick(ed_model *m, const ed_orow *r, int open)
{
    int i, last = open ? r->depth : r->depth - 1;

    ed_md_ctx_root(m);
    for (i = 0; i < last; i++)
        if (!ed_md_enter(m, r->path[i]))
            break;
    ed_md_sel_clear(m);
    if (!open && r->depth > 0 && i == last &&
        ed_g_alive(m->as, ED_GI, r->path[r->depth - 1]))
        ed_md_sel_set(m, ED_SK_INST, r->path[r->depth - 1], ED_SEL_SET);
    ed_md_changed(m, ED_MD_SEL | ED_MD_CTX);
}

static int same_path(const ed_model *m, const ed_orow *r, int len)
{
    int i;

    for (i = 0; i < len; i++)
        if (r->path[i] != m->path[i])
            return 0;
    return 1;
}

int ed_ol_current(const ed_model *m, const ed_orow *rows, int n)
{
    ed_h one = 0;
    int i, k = 0;

    for (i = 1; i < ED_GN(m->as, ED_GI) && i < m->selcap[ED_SK_INST]; i++)
        if (ed_md_sel(m, ED_SK_INST, (ed_h)i)) {
            one = (ed_h)i;
            k++;
        }
    for (i = 0; i < n; i++) {
        if (k == 1 && m->nsel == 1 && rows[i].depth == m->npath + 1 &&
            same_path(m, &rows[i], m->npath) &&
            rows[i].path[m->npath] == one)
            return i;
    }
    for (i = 0; i < n; i++)
        if (rows[i].depth == m->npath && same_path(m, &rows[i], m->npath))
            return i;
    return -1;
}
