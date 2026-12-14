/* undo.c - the undo stack on top of the geometry journals. */
#include <string.h>
#include "port/ed_port.h"
#include "doc/undo.h"

void ed_un_init(ed_undo *u)
{
    memset(u, 0, sizeof *u);
    u->maxops = 100;
    u->maxbytes = 8UL * 1024UL * 1024UL;
}

static void js_free(ed_jset *js)
{
    int i;

    for (i = 0; i < js->cap; i++)
        ed_g_jfree(&js->j[i]);
    ed_free(js->j);
    memset(js, 0, sizeof *js);
}

static void js_grow(ed_jset *js, int n)
{
    int cap = js->cap ? js->cap : 4;

    if (n <= js->cap)
        return;
    while (cap < n)
        cap *= 2;
    js->j = (ed_jrnl *)ed_realloc(js->j, (size_t)cap * sizeof(ed_jrnl));
    memset(js->j + js->cap, 0, (size_t)(cap - js->cap) * sizeof(ed_jrnl));
    js->cap = cap;
}

static size_t js_bytes(const ed_jset *js)
{
    size_t b = 0;
    int i;

    for (i = 0; i < js->cap; i++)
        b += ed_g_jbytes(&js->j[i]);
    return b;
}

void ed_un_clear(ed_undo *u)
{
    int i;

    for (i = 0; i < u->n; i++)
        js_free(&u->op[i].js);
    u->n = u->pos = 0;
    u->dropped = 0;
    u->base = ++u->serial;          /* a new model: a new state */
}

void ed_un_free(ed_undo *u)
{
    ed_un_clear(u);
    ed_free(u->op);
    js_free(&u->cur);
    ed_un_init(u);
}

void ed_un_begin(ed_undo *u, ed_eset **sets, int n, const char *name)
{
    int i;

    if (u->open)
        ed_die("undo: operation \"%s\" opened inside \"%s\"", name,
               u->curname);
    ed_strlcpy(u->curname, name, sizeof u->curname);
    js_grow(&u->cur, n);
    u->cur.nj = n;
    for (i = 0; i < n; i++)
        ed_g_jopen(sets[i], &u->cur.j[i]);
    u->open = 1;
}

void ed_un_addset(ed_undo *u, ed_eset **sets, int n)
{
    int k;

    if (!u->open)
        return;
    js_grow(&u->cur, n);
    /* the journals may have moved: the open sets follow them */
    for (k = 0; k < n - 1 && k < u->cur.nj; k++)
        if (sets[k]->jr != NULL)
            sets[k]->jr = &u->cur.j[k];
    u->cur.nj = n;
    ed_g_jopen(sets[n - 1], &u->cur.j[n - 1]);
}

static void close_all(ed_undo *u, ed_eset **sets, int n)
{
    int i;

    for (i = 0; i < u->cur.nj && i < n; i++)
        ed_g_jclose(sets[i]);
    u->open = 0;
}

int ed_un_commit(ed_undo *u, ed_eset **sets, int n)
{
    int i, any = 0;

    if (!u->open)
        return 0;
    close_all(u, sets, n);
    for (i = 0; i < u->cur.nj; i++)
        any |= u->cur.j[i].n > 0;
    if (!any)
        return 0;
    for (i = u->pos; i < u->n; i++)         /* a new op ends redo */
        js_free(&u->op[i].js);
    u->n = u->pos;
    if (u->n == u->cap) {
        u->cap = u->cap ? 2 * u->cap : 32;
        u->op = (ed_uop *)ed_realloc(u->op, (size_t)u->cap * sizeof(ed_uop));
    }
    memcpy(u->op[u->n].name, u->curname, ED_UN_NAME);
    u->op[u->n].js = u->cur;                /* the stack owns it now */
    u->op[u->n].id = ++u->serial;
    memset(&u->cur, 0, sizeof u->cur);
    u->pos = ++u->n;
    while (u->n > 1) {
        size_t b = 0;

        for (i = 0; i < u->n; i++)
            b += js_bytes(&u->op[i].js);
        if (u->n <= u->maxops && b <= u->maxbytes)
            break;
        js_free(&u->op[0].js);
        u->base = u->op[0].id;              /* now the oldest state */
        memmove(u->op, u->op + 1, (size_t)(u->n - 1) * sizeof(ed_uop));
        u->n--;
        u->pos--;
        u->dropped++;
    }
    return 1;
}

void ed_un_abort(ed_undo *u, ed_eset **sets, int n)
{
    int i;

    if (!u->open)
        return;
    close_all(u, sets, n);
    for (i = u->cur.nj - 1; i >= 0; i--)
        if (i < n) {
            ed_g_jundo(sets[i], &u->cur.j[i]);
            u->cur.j[i].n = 0;
            u->cur.j[i].nb = 0;
        }
}

int ed_un_undo(ed_undo *u, ed_eset **sets, int n)
{
    ed_jset *js;
    int i;

    if (u->open || u->pos == 0)
        return 0;
    u->pos--;
    js = &u->op[u->pos].js;
    for (i = js->nj - 1; i >= 0; i--)
        if (i < n && js->j[i].n > 0)
            ed_g_jundo(sets[i], &js->j[i]);
    return 1;
}

int ed_un_redo(ed_undo *u, ed_eset **sets, int n)
{
    ed_jset *js;
    int i;

    if (u->open || u->pos == u->n)
        return 0;
    js = &u->op[u->pos].js;
    for (i = 0; i < js->nj; i++)
        if (i < n && js->j[i].n > 0)
            ed_g_jredo(sets[i], &js->j[i]);
    u->pos++;
    return 1;
}

const char *ed_un_name(const ed_undo *u, int redo)
{
    if (redo)
        return u->pos < u->n ? u->op[u->pos].name : NULL;
    return u->pos > 0 ? u->op[u->pos - 1].name : NULL;
}

const ed_jrnl *ed_un_curj(const ed_undo *u, int i)
{
    return u->open && i < u->cur.nj ? &u->cur.j[i] : NULL;
}

long ed_un_state(const ed_undo *u)
{
    return u->pos > 0 ? u->op[u->pos - 1].id : u->base;
}
