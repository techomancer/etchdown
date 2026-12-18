/* t_port.c - tests for the portability layer. */
#include "ed_test.h"
#include "port/ed_port.h"

static void t_types(void)
{
    ED_CHECK(sizeof(ed_u8) == 1);
    ED_CHECK(sizeof(ed_u16) == 2);
    ED_CHECK(sizeof(ed_u32) == 4);
    ED_CHECK(sizeof(ed_f32) == 4);
    ED_CHECK(sizeof(ed_f64) == 8);
}

static void t_snprintf(void)
{
    char b[64], small[5];
    int n;

    ed_snprintf(b, sizeof b, "%d", 42);
    ED_CHECK_STR(b, "42");
    ed_snprintf(b, sizeof b, "[%5d|%-5d|%05d]", 42, 42, 42);
    ED_CHECK_STR(b, "[   42|42   |00042]");
    ed_snprintf(b, sizeof b, "%*d|%-*d", 4, 7, 3, 7);
    ED_CHECK_STR(b, "   7|7  ");
    ed_snprintf(b, sizeof b, "%ld %lu %lx", -123456789L, 4000000000UL,
                0xdeadbeefUL);
    ED_CHECK_STR(b, "-123456789 4000000000 deadbeef");
    ed_snprintf(b, sizeof b, "%x %X %o %u", 255, 255, 8, 7u);
    ED_CHECK_STR(b, "ff FF 10 7");
    ed_snprintf(b, sizeof b, "%.3f %08.3f %g %e", 3.14159, 3.14159, 0.1,
                1500.0);
    ED_CHECK_STR(b, "3.142 0003.142 0.1 1.500000e+03");
    ed_snprintf(b, sizeof b, "[%s|%6s|%-6s|%.2s]", "ab", "ab", "ab", "abc");
    ED_CHECK_STR(b, "[ab|    ab|ab    |ab]");
    ed_snprintf(b, sizeof b, "%c%c%% %s", 'o', 'k', (char *)NULL);
    ED_CHECK_STR(b, "ok% (null)");

    /* truncation: always terminated, returns the full length */
    n = ed_snprintf(small, sizeof small, "abcdefg");
    ED_CHECK(n == 7);
    ED_CHECK_STR(small, "abcd");
    n = ed_snprintf(small, sizeof small, "%d", 123456);
    ED_CHECK(n == 6);
    ED_CHECK_STR(small, "1234");
    n = ed_snprintf(NULL, 0, "%s-%d", "xyz", 10);
    ED_CHECK(n == 6);
}

static void t_endian(void)
{
    ed_u8 b[4];

    ed_put_u32le(b, 0x11223344UL);
    ED_CHECK(b[0] == 0x44 && b[1] == 0x33 && b[2] == 0x22 && b[3] == 0x11);
    ED_CHECK(ed_get_u32le(b) == 0x11223344UL);
    ed_put_u32be(b, 0x11223344UL);
    ED_CHECK(b[0] == 0x11 && b[1] == 0x22 && b[2] == 0x33 && b[3] == 0x44);
    ED_CHECK(ed_get_u32be(b) == 0x11223344UL);
    ed_put_u16le(b, 0xA1B2);
    ED_CHECK(b[0] == 0xB2 && b[1] == 0xA1);
    ED_CHECK(ed_get_u16le(b) == 0xA1B2);

    /* 1.0f is 0x3F800000: STL and glTF depend on this layout */
    ed_put_f32le(b, 1.0f);
    ED_CHECK(b[0] == 0x00 && b[1] == 0x00 && b[2] == 0x80 && b[3] == 0x3F);
    ED_CHECK(ed_get_f32le(b) == 1.0f);
    ed_put_f32le(b, -2.5f);
    ED_CHECK(ed_get_f32le(b) == -2.5f);
}

static void t_strings(void)
{
    char *d, b[4];

    ED_CHECK(ed_strcasecmp("Hello", "hELLO") == 0);
    ED_CHECK(ed_strcasecmp("abc", "abd") < 0);
    ED_CHECK(ed_strcasecmp("b", "A") > 0);
    ED_CHECK(ed_strcasecmp("ab", "abc") < 0);

    d = ed_strdup("etchdown");
    ED_CHECK_STR(d, "etchdown");
    ed_free(d);

    ED_CHECK(ed_strlcpy(b, "abcdef", sizeof b) == 6);
    ED_CHECK_STR(b, "abc");
    ED_CHECK(ed_strlcpy(b, "ab", sizeof b) == 2);
    ED_CHECK_STR(b, "ab");
}

static void t_time(void)
{
    double a = ed_time_ms(), b = ed_time_ms();

    ED_CHECK(a > 0.0);
    ED_CHECK(b >= a);
}

/* words wrapped into lines (Debug > Graphics Info's lists) */
static void t_words(void)
{
    ed_sbuf b;

    ed_sb_init(&b);
    ed_sb_words(&b, "aa bbb  c dddd", "  ", 8);
    ED_CHECK(strcmp(b.s, "  aa bbb\n  c dddd\n") == 0);
    ed_sb_clear(&b);
    ed_sb_words(&b, "one", "", 2);          /* longer than a line */
    ED_CHECK(strcmp(b.s, "one\n") == 0);
    ed_sb_clear(&b);
    ed_sb_words(&b, "  ", "> ", 20);
    ED_CHECK(strcmp(b.s, "> (none)\n") == 0);
    ed_sb_clear(&b);
    ed_sb_words(&b, NULL, "", 20);
    ED_CHECK(strcmp(b.s, "(none)\n") == 0);
    ed_sb_free(&b);
}

void t_port(void)
{
    t_types();
    t_snprintf();
    t_endian();
    t_strings();
    t_time();
    t_words();
}
