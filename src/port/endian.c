/*
 * endian.c - explicit byte order for all binary I/O.
 * Assumes IEEE-754 single precision floats, true on every target.
 */
#include "port/ed_port.h"

typedef union {
    ed_f32 f;
    ed_u32 u;
} f32_bits;

void ed_put_u16le(ed_u8 *p, ed_u16 v)
{
    p[0] = (ed_u8)(v & 0xFF);
    p[1] = (ed_u8)((v >> 8) & 0xFF);
}

void ed_put_u32le(ed_u8 *p, ed_u32 v)
{
    p[0] = (ed_u8)(v & 0xFF);
    p[1] = (ed_u8)((v >> 8) & 0xFF);
    p[2] = (ed_u8)((v >> 16) & 0xFF);
    p[3] = (ed_u8)((v >> 24) & 0xFF);
}

void ed_put_u32be(ed_u8 *p, ed_u32 v)
{
    p[0] = (ed_u8)((v >> 24) & 0xFF);
    p[1] = (ed_u8)((v >> 16) & 0xFF);
    p[2] = (ed_u8)((v >> 8) & 0xFF);
    p[3] = (ed_u8)(v & 0xFF);
}

void ed_put_f32le(ed_u8 *p, ed_f32 v)
{
    f32_bits b;

    b.f = v;
    ed_put_u32le(p, b.u);
}

ed_u16 ed_get_u16le(const ed_u8 *p)
{
    return (ed_u16)(p[0] | (p[1] << 8));
}

ed_u32 ed_get_u32le(const ed_u8 *p)
{
    return (ed_u32)p[0] | ((ed_u32)p[1] << 8) |
           ((ed_u32)p[2] << 16) | ((ed_u32)p[3] << 24);
}

ed_u32 ed_get_u32be(const ed_u8 *p)
{
    return ((ed_u32)p[0] << 24) | ((ed_u32)p[1] << 16) |
           ((ed_u32)p[2] << 8) | (ed_u32)p[3];
}

ed_f32 ed_get_f32le(const ed_u8 *p)
{
    f32_bits b;

    b.u = ed_get_u32le(p);
    return b.f;
}

int ed_host_big_endian(void)
{
    union {
        ed_u32 u;
        ed_u8  b[4];
    } t;

    t.u = 1;
    return t.b[0] == 0;
}
