/*
 * material.c - materials and paint (see material.h).
 */
#include <string.h>
#include "port/ed_port.h"
#include "doc/material.h"

static void clean(const char *name, char *nm, size_t sz)
{
    int i;

    while (*name == ' ' || *name == '\t')
        name++;
    ed_strlcpy(nm, name, sz);
    for (i = 0; nm[i] != '\0'; i++)
        if ((unsigned char)nm[i] < ' ')
            nm[i] = ' ';
    while (i > 0 && nm[i - 1] == ' ')
        nm[--i] = '\0';
}

ed_h ed_md_mat_find(const ed_model *m, const char *name)
{
    const ed_eset *s = &m->s;
    int i;

    for (i = 1; i < ED_GN(s, ED_GM); i++)
        if (ed_g_alive(s, ED_GM, (ed_h)i) &&
            strcmp(ED_GMP(s, i)->name, name) == 0)
            return (ed_h)i;
    return 0;
}

const char *ed_md_mat_name(const ed_model *m, ed_u32 h)
{
    return ed_g_matok(&m->s, h) ? ED_GMP(&m->s, h)->name : "";
}

unsigned long ed_md_mat_rgb(const ed_model *m, ed_u32 h, int back)
{
    if (ed_g_matok(&m->s, h))
        return (unsigned long)ED_GMP(&m->s, h)->rgb;
    return back ? ED_MAT_BACK : ED_MAT_FRONT;
}

int ed_md_mat_count(const ed_model *m)
{
    return ed_g_count(&m->s, ED_GM);
}

int ed_md_mat_uses(const ed_model *m, ed_u32 h)
{
    const ed_eset *s;
    ed_u32 fm;
    int k, i, n = 0;

    if (h == 0)
        return 0;
    for (k = 0; k < m->nsets; k++) {
        s = m->sets[k];
        for (i = 1; i < ED_GN(s, ED_GF); i++)
            if (ed_g_alive(s, ED_GF, (ed_h)i)) {
                fm = ED_GFP(s, i)->mat;
                n += (ED_FM_FRONT(fm) == h) + (ED_FM_BACK(fm) == h);
            }
        for (i = 1; i < ED_GN(s, ED_GI); i++)
            if (ed_g_alive(s, ED_GI, (ed_h)i) && ED_GIP(s, i)->mat == h)
                n++;
    }
    return n;
}

/* a free name like "Material3" */
static void free_name(const ed_model *m, char *nm, size_t sz)
{
    int n = 1;

    do
        ed_snprintf(nm, sz, "Material%d", n++);
    while (ed_md_mat_find(m, nm) != 0);
}

ed_h ed_md_mat_new(ed_model *m, const char *name, unsigned long rgb)
{
    char nm[ED_DEF_NAME];
    ed_h h;

    nm[0] = '\0';
    if (name != NULL)
        clean(name, nm, sizeof nm);
    if (nm[0] == '\0' || ed_md_mat_find(m, nm) != 0)
        free_name(m, nm, sizeof nm);
    if (ed_g_count(&m->s, ED_GM) >= ED_MAT_MAX) {
        ed_strlcpy(m->err, "too many materials", sizeof m->err);
        return 0;
    }
    ed_md_begin(m, "New Material");
    h = ed_g_mkmat(&m->s, nm, (ed_u32)rgb);
    return ed_md_commit(m) ? h : 0;
}

int ed_md_mat_edit(ed_model *m, ed_u32 h, const char *name,
                   unsigned long rgb)
{
    char nm[ED_DEF_NAME];
    ed_gmat *g;
    ed_h o;

    if (!ed_g_matok(&m->s, h))
        return ED_G_SHORT;
    g = ED_GMP(&m->s, h);
    clean(name != NULL ? name : g->name, nm, sizeof nm);
    if (nm[0] == '\0')
        ed_strlcpy(nm, g->name, sizeof nm);
    if (strcmp(nm, g->name) == 0 && g->rgb == (rgb & 0xFFFFFFUL))
        return ED_G_SHORT;
    if ((o = ed_md_mat_find(m, nm)) != 0 && o != h) {
        ed_strlcpy(m->err, "a material of that name is there",
                   sizeof m->err);
        return ED_G_FAIL;
    }
    ed_md_begin(m, "Edit Material");
    ed_g_touch(&m->s, ED_GM, (ed_h)h);
    g = ED_GMP(&m->s, h);
    memset(g->name, 0, sizeof g->name);
    ed_strlcpy(g->name, nm, sizeof g->name);
    g->rgb = (ed_u32)(rgb & 0xFFFFFFUL);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

int ed_md_mat_delete(ed_model *m, ed_u32 h)
{
    ed_eset *s;
    ed_u32 fm, f, b;
    int k, i;

    if (!ed_g_matok(&m->s, h))
        return ED_G_SHORT;
    ed_md_begin(m, "Delete Material");
    for (k = 0; k < m->nsets; k++) {
        s = m->sets[k];
        for (i = 1; i < ED_GN(s, ED_GF); i++) {
            if (!ed_g_alive(s, ED_GF, (ed_h)i))
                continue;
            fm = ED_GFP(s, i)->mat;
            f = ED_FM_FRONT(fm) == h ? 0 : ED_FM_FRONT(fm);
            b = ED_FM_BACK(fm) == h ? 0 : ED_FM_BACK(fm);
            if (ED_FM_MAKE(f, b) != fm) {
                ed_g_touch(s, ED_GF, (ed_h)i);
                ED_GFP(s, i)->mat = ED_FM_MAKE(f, b);
            }
        }
        for (i = 1; i < ED_GN(s, ED_GI); i++)
            if (ed_g_alive(s, ED_GI, (ed_h)i) && ED_GIP(s, i)->mat == h) {
                ed_g_touch(s, ED_GI, (ed_h)i);
                ED_GIP(s, i)->mat = 0;
            }
    }
    ed_g_kmat(&m->s, (ed_h)h);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

ed_u32 ed_md_mat_use(ed_model *m, const char *name, unsigned long rgb)
{
    char nm[ED_DEF_NAME];
    ed_h h;

    if (name == NULL)
        return 0;
    clean(name, nm, sizeof nm);
    if (nm[0] == '\0')
        return 0;
    if ((h = ed_md_mat_find(m, nm)) != 0)
        return h;
    if (ed_g_count(&m->s, ED_GM) >= ED_MAT_MAX)
        return 0;
    return ed_g_mkmat(&m->s, nm, (ed_u32)rgb);
}

ed_u32 ed_md_mat_at(const ed_model *m, ed_h f, int back)
{
    ed_u32 fm;

    if (!ed_g_alive(m->as, ED_GF, f))
        return 0;
    fm = ED_GFP(m->as, f)->mat;
    return back ? ED_FM_BACK(fm) : ED_FM_FRONT(fm);
}

/* face f's side gets h; 1 if it changed */
static int put(ed_eset *s, ed_h f, int back, ed_u32 h)
{
    ed_u32 fm = ED_GFP(s, f)->mat, nm;

    nm = back ? ED_FM_MAKE(ED_FM_FRONT(fm), h) :
         ED_FM_MAKE(h, ED_FM_BACK(fm));
    if (nm == fm)
        return 0;
    ed_g_touch(s, ED_GF, f);
    ED_GFP(s, f)->mat = nm;
    return 1;
}

static ed_u32 side(const ed_eset *s, ed_h f, int back)
{
    ed_u32 fm = ED_GFP(s, f)->mat;

    return back ? ED_FM_BACK(fm) : ED_FM_FRONT(fm);
}

/* the faces joined to f whose side has material was (surf: through
   soft edges, whatever their material: f's surface); *n of them in the
   returned list, to free */
static ed_h *connected(ed_eset *s, ed_h f, int back, ed_u32 was, int surf,
                       int *n)
{
    int nf = ED_GN(s, ED_GF), top = 0, cnt = 0;
    ed_h *st = (ed_h *)ed_malloc((size_t)nf * sizeof(ed_h));
    ed_h *out = (ed_h *)ed_malloc((size_t)nf * sizeof(ed_h));
    ed_u8 *seen = (ed_u8 *)ed_calloc((size_t)nf, 1);
    ed_h g, l, c0, c, r, h;

    seen[f] = 1;
    st[top++] = f;
    while (top > 0) {
        g = st[--top];
        out[cnt++] = g;
        for (l = ED_GFP(s, g)->l; l != 0; l = ED_GLP(s, l)->n) {
            c0 = c = ED_GLP(s, l)->c;
            do {
                for (r = ED_GCP(s, c)->rn; r != c; r = ED_GCP(s, r)->rn) {
                    h = ED_GLP(s, ED_GCP(s, r)->l)->f;
                    if (!seen[h] &&
                        (surf ? (ED_GEP(s, ED_GCP(s, c)->e)->fl &
                                 ED_E_SOFT) != 0 :
                         side(s, h, back) == was)) {
                        seen[h] = 1;
                        st[top++] = h;
                    }
                }
                c = ED_GCP(s, c)->n;
            } while (c != c0);
        }
    }
    ed_free(st);
    ed_free(seen);
    *n = cnt;
    return out;
}

int ed_md_paint(ed_model *m, ed_h f, int back, const char *name,
                unsigned long rgb, int how)
{
    ed_eset *s = m->as;
    ed_h *list;
    ed_u32 h, was;
    int i, n = 0, ch = 0, sel, nm0 = ed_g_count(&m->s, ED_GM);

    if (!ed_g_alive(s, ED_GF, f))
        return ED_G_SHORT;
    ed_md_sel_prune(m);
    ed_md_begin(m, "Paint");
    h = ed_md_mat_use(m, name, rgb);
    was = side(s, f, back);
    sel = how == ED_PAINT_ONE && ed_md_sel(m, ED_SK_FACE, f);
    if (how == ED_PAINT_CONNECTED || (how == ED_PAINT_ONE && !sel)) {
        list = connected(s, f, back, was, how == ED_PAINT_ONE, &n);
        for (i = 0; i < n; i++)
            ch += put(s, list[i], back, h);
        ed_free(list);
    } else if (how == ED_PAINT_ALL || sel) {
        for (i = 1; i < ED_GN(s, ED_GF); i++)
            if (ed_g_alive(s, ED_GF, (ed_h)i) &&
                (sel ? ed_md_sel(m, ED_SK_FACE, (ed_h)i) :
                 side(s, (ed_h)i, back) == was))
                ch += put(s, (ed_h)i, back, h);
    }
    if (ch == 0 && ed_g_count(&m->s, ED_GM) == nm0) {
        ed_md_abort(m);
        return ED_G_SHORT;
    }
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

int ed_md_paint_inst(ed_model *m, ed_h i, const char *name,
                     unsigned long rgb)
{
    ed_eset *s = m->as;
    ed_u32 h;
    int k, ch = 0, sel;

    if (!ed_g_alive(s, ED_GI, i))
        return ED_G_SHORT;
    ed_md_sel_prune(m);
    ed_md_begin(m, "Paint");
    h = ed_md_mat_use(m, name, rgb);
    sel = ed_md_sel(m, ED_SK_INST, i);
    for (k = 1; k < ED_GN(s, ED_GI); k++)
        if (ed_g_alive(s, ED_GI, (ed_h)k) &&
            ((ed_h)k == i || (sel && ed_md_sel(m, ED_SK_INST, (ed_h)k))) &&
            ED_GIP(s, k)->mat != h) {
            ed_g_touch(s, ED_GI, (ed_h)k);
            ED_GIP(s, k)->mat = h;
            ch++;
        }
    if (ch == 0) {
        ed_md_abort(m);
        return ED_G_SHORT;
    }
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

/* ---- between models -------------------------------------------------- */

ed_u32 ed_md_mat_in(ed_model *dst, const ed_model *src, ed_u32 h)
{
    ed_h o;

    if (!ed_g_matok(&src->s, h))
        return 0;
    if (dst == src)
        return h;
    if ((o = ed_md_mat_find(dst, ED_GMP(&src->s, h)->name)) != 0)
        return o;
    if (ed_g_count(&dst->s, ED_GM) >= ED_MAT_MAX)
        return 0;
    return ed_g_mkmat(&dst->s, ED_GMP(&src->s, h)->name,
                      ED_GMP(&src->s, h)->rgb);
}

ed_u32 ed_md_fmat_in(ed_model *dst, const ed_model *src, ed_u32 fm)
{
    return ED_FM_MAKE(ed_md_mat_in(dst, src, ED_FM_FRONT(fm)),
                      ed_md_mat_in(dst, src, ED_FM_BACK(fm)));
}

void ed_md_mats_in(ed_model *dst, const ed_model *src, ed_eset *d)
{
    int i;

    if (dst == src)
        return;
    for (i = 1; i < ED_GN(d, ED_GF); i++)
        if (ed_g_alive(d, ED_GF, (ed_h)i) && ED_GFP(d, i)->mat != 0)
            ED_GFP(d, i)->mat = ed_md_fmat_in(dst, src, ED_GFP(d, i)->mat);
    for (i = 1; i < ED_GN(d, ED_GI); i++)
        if (ed_g_alive(d, ED_GI, (ed_h)i) && ED_GIP(d, i)->mat != 0)
            ED_GIP(d, i)->mat = ed_md_mat_in(dst, src, ED_GIP(d, i)->mat);
}
