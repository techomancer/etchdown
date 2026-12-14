/*
 * zip.c - a ZIP writer, store only (PKWARE APPNOTE 4.3.7, 4.3.12,
 * 4.3.16): local header and data per file, then the central directory
 * and the end record.  Little-endian on every host.
 */
#include <string.h>
#include "io/zip.h"

#define DOS_DATE 0x0021         /* 1980-01-01 */
#define DOS_TIME 0x0000
#define VERSION  20             /* 2.0 */

static ed_u32 table[256];
static int have_table;

ed_u32 ed_crc32(const void *p, size_t n)
{
    const ed_u8 *b = (const ed_u8 *)p;
    ed_u32 c;
    int i, k;

    if (!have_table) {
        for (i = 0; i < 256; i++) {
            c = (ed_u32)i;
            for (k = 0; k < 8; k++)
                c = (c & 1) ? 0xEDB88320UL ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        have_table = 1;
    }
    c = 0xFFFFFFFFUL;
    while (n-- > 0)
        c = table[(c ^ *b++) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFUL;
}

static void u16(ed_sbuf *b, unsigned v)
{
    ed_u8 t[2];

    ed_put_u16le(t, (ed_u16)v);
    ed_sb_mem(b, t, 2);
}

static void u32(ed_sbuf *b, ed_u32 v)
{
    ed_u8 t[4];

    ed_put_u32le(t, v);
    ed_sb_mem(b, t, 4);
}

void ed_zip_begin(ed_zip *z, ed_sbuf *out)
{
    z->out = out;
    ed_sb_init(&z->cd);
    z->n = 0;
}

void ed_zip_add(ed_zip *z, const char *name, const void *data, size_t n)
{
    ed_u32 crc = ed_crc32(data, n), at = (ed_u32)z->out->n;
    size_t ln = strlen(name);

    /* local file header */
    u32(z->out, 0x04034B50UL);
    u16(z->out, VERSION);
    u16(z->out, 0);                     /* flags */
    u16(z->out, 0);                     /* stored */
    u16(z->out, DOS_TIME);
    u16(z->out, DOS_DATE);
    u32(z->out, crc);
    u32(z->out, (ed_u32)n);
    u32(z->out, (ed_u32)n);
    u16(z->out, (unsigned)ln);
    u16(z->out, 0);                     /* no extra field */
    ed_sb_mem(z->out, name, ln);
    ed_sb_mem(z->out, data, n);
    /* its central directory entry */
    u32(&z->cd, 0x02014B50UL);
    u16(&z->cd, VERSION);               /* made by: MS-DOS, 2.0 */
    u16(&z->cd, VERSION);
    u16(&z->cd, 0);
    u16(&z->cd, 0);
    u16(&z->cd, DOS_TIME);
    u16(&z->cd, DOS_DATE);
    u32(&z->cd, crc);
    u32(&z->cd, (ed_u32)n);
    u32(&z->cd, (ed_u32)n);
    u16(&z->cd, (unsigned)ln);
    u16(&z->cd, 0);                     /* extra */
    u16(&z->cd, 0);                     /* comment */
    u16(&z->cd, 0);                     /* disk */
    u16(&z->cd, 0);                     /* internal attributes */
    u32(&z->cd, 0);                     /* external attributes */
    u32(&z->cd, at);
    ed_sb_mem(&z->cd, name, ln);
    z->n++;
}

void ed_zip_end(ed_zip *z)
{
    ed_u32 at = (ed_u32)z->out->n;

    ed_sb_mem(z->out, z->cd.s, z->cd.n);
    u32(z->out, 0x06054B50UL);
    u16(z->out, 0);                     /* this disk */
    u16(z->out, 0);                     /* the directory's disk */
    u16(z->out, (unsigned)z->n);
    u16(z->out, (unsigned)z->n);
    u32(z->out, (ed_u32)z->cd.n);
    u32(z->out, at);
    u16(z->out, 0);                     /* no comment */
    ed_sb_free(&z->cd);
}
