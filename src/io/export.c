/*
 * export.c - STL, OBJ and 3MF (see export.h).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "io/export.h"
#include "io/etd.h"
#include "io/zip.h"

#define MAXDEEP 256

static int *grow_i(int *a, int *cap, int need)
{
    if (need <= *cap)
        return a;
    *cap = *cap ? *cap : 256;
    while (*cap < need)
        *cap *= 2;
    return (int *)ed_realloc(a, (size_t)*cap * sizeof(int));
}

static void push_i(int **a, int *n, int *cap, int v)
{
    *a = grow_i(*a, cap, *n + 1);
    (*a)[(*n)++] = v;
}

static void add_tri(ed_xmesh *x, int a, int b, int c, int col)
{
    if (3 * (x->nt + 1) > x->capt) {
        x->capt = x->capt ? x->capt * 2 : 768;
        x->t = (int *)ed_realloc(x->t, (size_t)x->capt * sizeof(int));
        x->tc = (int *)ed_realloc(x->tc, (size_t)x->capt / 3 *
                                  sizeof(int));
    }
    x->t[3 * x->nt] = a;
    x->t[3 * x->nt + 1] = b;
    x->t[3 * x->nt + 2] = c;
    x->tc[x->nt] = col;
    x->nt++;
}

/* material h of m as an index in x->mc (added when new); -1 none */
static int mat_index(ed_xmesh *x, const ed_model *m, ed_u32 h)
{
    int i;

    if (!ed_g_matok(&m->s, h))
        return -1;
    for (i = 0; i < x->nmc; i++)
        if (strcmp(x->mn[i], ED_GMP(&m->s, h)->name) == 0)
            return i;
    if (x->nmc == x->capmc) {
        x->capmc = x->capmc ? 2 * x->capmc : 8;
        x->mc = (unsigned long *)ed_realloc(x->mc, (size_t)x->capmc *
                                            sizeof(unsigned long));
        x->mn = (char (*)[ED_DEF_NAME])ed_realloc(x->mn,
                                                  (size_t)x->capmc *
                                                  ED_DEF_NAME);
    }
    x->mc[x->nmc] = ED_GMP(&m->s, h)->rgb & 0xFFFFFFUL;
    ed_strlcpy(x->mn[x->nmc], ED_GMP(&m->s, h)->name, ED_DEF_NAME);
    return x->nmc++;
}

static int add_point(ed_xmesh *x, ed_v3 p)
{
    if (x->np + 1 > x->capp) {
        x->capp = x->capp ? x->capp * 2 : 256;
        x->p = (double *)ed_realloc(x->p, (size_t)x->capp * 3 *
                                    sizeof(double));
    }
    x->p[3 * x->np] = p.x;
    x->p[3 * x->np + 1] = p.y;
    x->p[3 * x->np + 2] = p.z;
    return x->np++;
}

static double det3(const ed_m4 *M)
{
    double a[3][3];

    ed_m4_lin3(M, a);
    return a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) -
           a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
           a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
}

static void add_object(ed_xmesh *x, int id)
{
    if (x->nob == x->capob) {
        x->capob = x->capob ? x->capob * 2 : 16;
        x->op = (int *)ed_realloc(x->op, (size_t)x->capob * sizeof(int));
        x->opol = (int *)ed_realloc(x->opol, (size_t)x->capob * sizeof(int));
        x->oid = (int *)ed_realloc(x->oid, (size_t)x->capob * sizeof(int));
        x->ot = (int *)ed_realloc(x->ot, (size_t)x->capob * sizeof(int));
    }
    x->op[x->nob] = x->np;
    x->ot[x->nob] = x->nt;
    x->opol[x->nob] = x->npn;
    x->oid[x->nob] = id;
    x->nob++;
}

/* set k by M; sel: only the selected faces and groups (k is the active
   set) */
static void walk(ed_xmesh *x, ed_model *m, int k, const ed_m4 *M,
                 int deep, int *copies, int sel, ed_u32 imat)
{
    ed_eset *s = k == 0 ? &m->s : m->sets[k];
    int *vm, *t = NULL, tcap = 0, i, j, q, nt, flip, a, b, c, d, col;
    ed_gloops L;
    ed_gface *f;
    ed_ginst *in;
    ed_m4 A, B;

    if (deep > MAXDEEP)
        return;
    add_object(x, k == 0 ? 0 : ++*copies);
    flip = det3(M) < 0.0;
    vm = (int *)ed_calloc((size_t)ED_GN(s, ED_GV) + 1, sizeof(int));
    for (i = 1; i < ED_GN(s, ED_GF); i++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)i) ||
            (sel && !ed_md_sel(m, ED_SK_FACE, (ed_h)i)))
            continue;
        f = ED_GFP(s, i);
        col = mat_index(x, m, ED_FM_FRONT(f->mat) ? ED_FM_FRONT(f->mat) :
                        imat);
        ed_g_floops(s, (ed_h)i, &L);
        for (j = 0; j < L.np; j++)
            if (vm[L.v[j]] == 0)
                vm[L.v[j]] = add_point(x, ed_m4_point(M, L.p[j])) + 1;
        t = grow_i(t, &tcap, 3 * (L.np + 2 * L.nl));
        nt = ed_g_tri(L.p, L.len, L.nl, f->pl.n, t);
        for (j = 0; j < nt; j++) {
            a = vm[L.v[t[3 * j]]] - 1;
            b = vm[L.v[t[3 * j + 1]]] - 1;
            c = vm[L.v[t[3 * j + 2]]] - 1;
            if (flip) {
                d = b;
                b = c;
                c = d;
            }
            add_tri(x, a, b, c, col);
            if (L.nl > 1) {     /* OBJ has no holes: the triangles */
                push_i(&x->pv, &x->npv, &x->cappv, a);
                push_i(&x->pv, &x->npv, &x->cappv, b);
                push_i(&x->pv, &x->npv, &x->cappv, c);
                push_i(&x->pn, &x->npn, &x->cappn, 3);
            }
        }
        if (L.nl == 1) {
            for (j = 0; j < L.len[0]; j++) {
                q = flip ? (L.len[0] - j) % L.len[0] : j;
                push_i(&x->pv, &x->npv, &x->cappv, vm[L.v[q]] - 1);
            }
            push_i(&x->pn, &x->npn, &x->cappn, L.len[0]);
        }
        ed_g_lfree(&L);
    }
    ed_free(vm);
    ed_free(t);
    if (x->opol[x->nob - 1] == x->npn)
        x->nob--;               /* no faces: no object */
    for (i = 1; i < ED_GN(s, ED_GI); i++) {
        if (!ed_g_alive(s, ED_GI, (ed_h)i) ||
            (sel && !ed_md_sel(m, ED_SK_INST, (ed_h)i)))
            continue;
        in = ED_GIP(s, i);
        if (ed_g_ihidden(&m->s, in) || (int)in->def <= 0 ||
            (int)in->def >= m->nsets)
            continue;
        ed_g_instm(s, (ed_h)i, &A);
        ed_m4_mul(&B, M, &A);
        walk(x, m, (int)in->def, &B, deep + 1, copies, 0,
             ed_g_matok(&m->s, in->mat) ? in->mat : imat);
    }
}

void ed_xm_build(ed_xmesh *x, ed_model *m)
{
    ed_m4 I;
    int copies = 0;

    memset(x, 0, sizeof *x);
    ed_m4_ident(&I);
    walk(x, m, 0, &I, 0, &copies, 0, 0);
}

void ed_xm_build_sel(ed_xmesh *x, ed_model *m)
{
    ed_eset *s = &m->s;
    ed_u32 imat = 0;
    int copies = 0, d;

    memset(x, 0, sizeof *x);
    ed_md_sel_prune(m);
    /* the paint of the groups open around the context */
    for (d = 0; d < m->npath && ed_g_alive(s, ED_GI, m->path[d]); d++) {
        if (ed_g_matok(&m->s, ED_GIP(s, m->path[d])->mat))
            imat = ED_GIP(s, m->path[d])->mat;
        if ((int)ED_GIP(s, m->path[d])->def >= m->nsets)
            break;
        s = m->sets[ED_GIP(s, m->path[d])->def];
    }
    walk(x, m, m->asid, &m->axf, 0, &copies, 1, imat);
}

void ed_xm_free(ed_xmesh *x)
{
    ed_free(x->p);
    ed_free(x->t);
    ed_free(x->pv);
    ed_free(x->pn);
    ed_free(x->op);
    ed_free(x->opol);
    ed_free(x->oid);
    ed_free(x->ot);
    ed_free(x->tc);
    ed_free(x->mc);
    ed_free(x->mn);
    memset(x, 0, sizeof *x);
}

/* ---- closed? ------------------------------------------------------------ */

static int ecmp(const void *pa, const void *pb)
{
    const int *a = (const int *)pa, *b = (const int *)pb;

    if (a[0] != b[0])
        return a[0] < b[0] ? -1 : 1;
    return a[1] < b[1] ? -1 : a[1] > b[1];
}

/* how many times directed edge (a, b) is in the sorted list */
static int count(const int *e, int n, int a, int b)
{
    int lo = 0, hi = n, mid, k = 0, key[2];

    key[0] = a;
    key[1] = b;
    while (lo < hi) {
        mid = (lo + hi) / 2;
        if (ecmp(e + 2 * mid, key) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    while (lo < n && e[2 * lo] == a && e[2 * lo + 1] == b) {
        k++;
        lo++;
    }
    return k;
}

int ed_xm_open_edges(const ed_xmesh *x)
{
    int n = 3 * x->nt, *e, k, j, bad = 0;

    if (n == 0)
        return 0;
    e = (int *)ed_malloc((size_t)n * 2 * sizeof(int));
    for (k = 0; k < x->nt; k++)
        for (j = 0; j < 3; j++) {
            e[2 * (3 * k + j)] = x->t[3 * k + j];
            e[2 * (3 * k + j) + 1] = x->t[3 * k + (j + 1) % 3];
        }
    qsort(e, (size_t)n, 2 * sizeof(int), ecmp);
    for (k = 0; k < n; k++)
        if (count(e, n, e[2 * k], e[2 * k + 1]) != 1 ||
            count(e, n, e[2 * k + 1], e[2 * k]) != 1)
            bad++;
    ed_free(e);
    return bad;
}

/* ---- STL --------------------------------------------------------------- */

static ed_v3 pt(const ed_xmesh *x, int i)
{
    return ed_v3_make(x->p[3 * i], x->p[3 * i + 1], x->p[3 * i + 2]);
}

static ed_v3 tri_normal(const ed_xmesh *x, int k)
{
    ed_v3 a = pt(x, x->t[3 * k]), b = pt(x, x->t[3 * k + 1]);
    ed_v3 c = pt(x, x->t[3 * k + 2]), n;
    double l;

    n = ed_v3_cross(ed_v3_sub(b, a), ed_v3_sub(c, a));
    l = ed_v3_len(n);
    return l > 0.0 ? ed_v3_scale(n, 1.0 / l) : ed_v3_make(0.0, 0.0, 0.0);
}

static void put_v(ed_u8 *p, ed_v3 v)
{
    ed_put_f32le(p, (ed_f32)v.x);
    ed_put_f32le(p + 4, (ed_f32)v.y);
    ed_put_f32le(p + 8, (ed_f32)v.z);
}

static void text_v(ed_sbuf *b, const char *what, ed_v3 v)
{
    char n[3][40];

    ed_etd_num(v.x, n[0]);
    ed_etd_num(v.y, n[1]);
    ed_etd_num(v.z, n[2]);
    ed_sb_printf(b, "%s %s %s %s\n", what, n[0], n[1], n[2]);
}

void ed_xm_stl(const ed_xmesh *x, int ascii, ed_sbuf *b)
{
    ed_u8 rec[50], head[84];
    int k, j;

    if (ascii) {
        ed_sb_add(b, "solid EtchDown\n");
        for (k = 0; k < x->nt; k++) {
            text_v(b, "  facet normal", tri_normal(x, k));
            ed_sb_add(b, "    outer loop\n");
            for (j = 0; j < 3; j++)
                text_v(b, "      vertex", pt(x, x->t[3 * k + j]));
            ed_sb_add(b, "    endloop\n  endfacet\n");
        }
        ed_sb_add(b, "endsolid EtchDown\n");
        return;
    }
    /* binary: 80 bytes that must not start "solid", the count, then 50
       bytes a triangle, little-endian */
    memset(head, ' ', 80);
    memcpy(head, "EtchDown binary STL, mm", 21);
    ed_put_u32le(head + 80, (ed_u32)x->nt);
    ed_sb_mem(b, head, 84);
    for (k = 0; k < x->nt; k++) {
        put_v(rec, tri_normal(x, k));
        for (j = 0; j < 3; j++)
            put_v(rec + 12 + 12 * j, pt(x, x->t[3 * k + j]));
        ed_put_u16le(rec + 48, 0);
        ed_sb_mem(b, rec, 50);
    }
}

/* ---- OBJ --------------------------------------------------------------- */

void ed_xm_obj(const ed_xmesh *x, double mm, int yup, const char *unit,
               ed_sbuf *b)
{
    int k, i, j, p0, p1, q0, q1, v;
    ed_v3 p;

    ed_sb_printf(b, "# EtchDown %s OBJ: 1 unit = 1 %s, %s up\n", ED_VERSION,
                 unit, yup ? "Y" : "Z");
    for (k = 0; k < x->nob; k++) {
        if (x->oid[k] == 0)
            ed_sb_add(b, "o Model\n");
        else
            ed_sb_printf(b, "o Group%d\n", x->oid[k]);
        ed_sb_add(b, "s off\n");
        p0 = x->op[k];
        p1 = k + 1 < x->nob ? x->op[k + 1] : x->np;
        for (i = p0; i < p1; i++) {
            p = pt(x, i);
            p = ed_v3_make(p.x / mm, p.y / mm, p.z / mm);
            if (yup)
                p = ed_v3_make(p.x, p.z, -p.y);
            text_v(b, "v", p);
        }
        q0 = x->opol[k];
        q1 = k + 1 < x->nob ? x->opol[k + 1] : x->npn;
        for (v = 0, i = 0; i < q0; i++)
            v += x->pn[i];
        for (i = q0; i < q1; i++) {
            ed_sb_add(b, "f");
            for (j = 0; j < x->pn[i]; j++)
                ed_sb_printf(b, " %d", x->pv[v + j] + 1);
            ed_sb_add(b, "\n");
            v += x->pn[i];
        }
    }
}

/* ---- 3MF --------------------------------------------------------------- */

/* a number with at most 6 decimals (a nanometer), no trailing zeros */
static void num6(double v, char *t)
{
    char *e;

    sprintf(t, "%.6f", v);
    e = t + strlen(t) - 1;
    while (*e == '0')
        *e-- = '\0';
    if (*e == '.')
        *e = '\0';
    if (strcmp(t, "-0") == 0)
        strcpy(t, "0");
}

static const char ct_xml[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/"
    "content-types\">\n"
    " <Default Extension=\"rels\" ContentType=\"application/"
    "vnd.openxmlformats-package.relationships+xml\"/>\n"
    " <Default Extension=\"model\" ContentType=\"application/"
    "vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>\n"
    "</Types>\n";

static const char rels_xml[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/"
    "2006/relationships\">\n"
    " <Relationship Target=\"/3D/3dmodel.model\" Id=\"rel0\" "
    "Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/"
    "3dmodel\"/>\n"
    "</Relationships>\n";

/* s as XML attribute text */
static void xml_text(ed_sbuf *b, const char *s)
{
    for (; *s != '\0'; s++)
        switch (*s) {
        case '&':  ed_sb_add(b, "&amp;"); break;
        case '<':  ed_sb_add(b, "&lt;"); break;
        case '>':  ed_sb_add(b, "&gt;"); break;
        case '"':  ed_sb_add(b, "&quot;"); break;
        default:   ed_sb_printf(b, "%c", *s); break;
        }
}

void ed_xm_3mf(const ed_xmesh *x, ed_sbuf *b)
{
    ed_sbuf m;
    ed_zip z;
    char n[3][40];
    ed_v3 p;
    int k, i, p0, p1, t0, t1, bm = x->nob + 1, any;

    ed_sb_init(&m);
    ed_sb_printf(&m, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                 "<model unit=\"millimeter\" xml:lang=\"en-US\" "
                 "xmlns=\"http://schemas.microsoft.com/3dmanufacturing/"
                 "core/2015/02\">\n"
                 " <metadata name=\"Application\">EtchDown %s</metadata>\n"
                 " <resources>\n", ED_VERSION);
    /* the materials: 0 the default, white; then those used */
    if (x->nmc > 0) {
        ed_sb_printf(&m, "  <basematerials id=\"%d\">\n", bm);
        ed_sb_add(&m, "   <base name=\"Default\" "
                  "displaycolor=\"#FFFFFFFF\"/>\n");
        for (i = 0; i < x->nmc; i++) {
            ed_sb_add(&m, "   <base name=\"");
            xml_text(&m, x->mn[i]);
            ed_sb_printf(&m, "\" displaycolor=\"#%06lXFF\"/>\n", x->mc[i]);
        }
        ed_sb_add(&m, "  </basematerials>\n");
    }
    for (k = 0; k < x->nob; k++) {
        p0 = x->op[k];
        p1 = k + 1 < x->nob ? x->op[k + 1] : x->np;
        t0 = x->ot[k];
        t1 = k + 1 < x->nob ? x->ot[k + 1] : x->nt;
        for (any = 0, i = t0; i < t1 && !any && x->tc != NULL; i++)
            any = x->tc[i] >= 0;
        if (x->oid[k] == 0)
            ed_sb_printf(&m, "  <object id=\"%d\" type=\"model\" "
                         "name=\"Model\"", k + 1);
        else
            ed_sb_printf(&m, "  <object id=\"%d\" type=\"model\" "
                         "name=\"Group %d\"", k + 1, x->oid[k]);
        if (any)
            ed_sb_printf(&m, " pid=\"%d\" pindex=\"0\"", bm);
        ed_sb_add(&m, ">\n");
        ed_sb_add(&m, "   <mesh>\n    <vertices>\n");
        for (i = p0; i < p1; i++) {
            p = pt(x, i);
            num6(p.x, n[0]);
            num6(p.y, n[1]);
            num6(p.z, n[2]);
            ed_sb_printf(&m, "     <vertex x=\"%s\" y=\"%s\" z=\"%s\"/>\n",
                         n[0], n[1], n[2]);
        }
        ed_sb_add(&m, "    </vertices>\n    <triangles>\n");
        for (i = t0; i < t1; i++) {
            ed_sb_printf(&m, "     <triangle v1=\"%d\" v2=\"%d\" "
                         "v3=\"%d\"", x->t[3 * i] - p0,
                         x->t[3 * i + 1] - p0, x->t[3 * i + 2] - p0);
            if (any && x->tc[i] >= 0)
                ed_sb_printf(&m, " pid=\"%d\" p1=\"%d\"", bm,
                             x->tc[i] + 1);
            ed_sb_add(&m, "/>\n");
        }
        ed_sb_add(&m, "    </triangles>\n   </mesh>\n  </object>\n");
    }
    ed_sb_add(&m, " </resources>\n <build>\n");
    for (k = 0; k < x->nob; k++)
        ed_sb_printf(&m, "  <item objectid=\"%d\"/>\n", k + 1);
    ed_sb_add(&m, " </build>\n</model>\n");

    ed_zip_begin(&z, b);
    ed_zip_add(&z, "[Content_Types].xml", ct_xml, sizeof ct_xml - 1);
    ed_zip_add(&z, "_rels/.rels", rels_xml, sizeof rels_xml - 1);
    ed_zip_add(&z, "3D/3dmodel.model", m.s, m.n);
    ed_zip_end(&z);
    ed_sb_free(&m);
}
