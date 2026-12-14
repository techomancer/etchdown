/* t_icon.c - the XPM reader and the command icons. */
#include <string.h>
#include "ed_test.h"
#include "cmd/icon.h"

static const char *const two[] = {
    "3 2 3 2",
    "   c None",
    "aa c #F00 m black",
    "bb m white",
    "aabb  ",
    "  aabb"
};

static const char *const bad_px[] = {
    "2 1 1 1",
    "x c #000000",
    "xy"
};

static const char *const short_row[] = {
    "3 2 1 1",
    "x c #000000",
    "xxx",
    "xx"
};

static const char *const bad_color[] = {
    "1 1 1 1",
    "x c #12345",
    "x"
};

static const char *const wide[] = {
    "1 1 1 1",
    "x c #123456789ABC",
    "x"
};

void t_icon(void)
{
    ed_icon ic;
    int i, k, dark, clear, n;

    /* the reader */
    ED_CHECK(ed_icon_parse(two, &ic));
    ED_CHECK(ic.w == 3 && ic.h == 2 && ic.ncol == 3);
    ED_CHECK(ic.none[0] && !ic.none[1] && !ic.none[2]);
    ED_CHECK(ic.rgb[1] == 0xFF0000UL);      /* c wins over m */
    ED_CHECK(ic.rgb[2] == 0xFFFFFFUL);      /* only m */
    ED_CHECK(ic.px[0] == 1 && ic.px[1] == 2 && ic.px[2] == 0);
    ED_CHECK(ic.px[3] == 0 && ic.px[4] == 1 && ic.px[5] == 2);
    ed_icon_free(&ic);
    ED_CHECK(ic.px == NULL);
    ED_CHECK(!ed_icon_parse(bad_px, &ic) && ic.px == NULL);
    ED_CHECK(!ed_icon_parse(short_row, &ic) && ic.px == NULL);
    ED_CHECK(!ed_icon_parse(bad_color, &ic));
    ED_CHECK(ed_icon_parse(wide, &ic) && ic.rgb[0] == 0x12569AUL);
    ed_icon_free(&ic);
    ED_CHECK(ed_icon_luma(0x000000UL) == 0);
    ED_CHECK(ed_icon_luma(0xFFFFFFUL) == 255);

    /* every icon: 24 x 24, a clear background, a dark outline that a
       1-bit display keeps */
    n = ed_icon_count();
    ED_CHECK(n >= 27);
    for (i = 0; i < n; i++) {
        ED_CHECK(ed_icon_data(ed_icon_name(i)) != NULL);
        ED_CHECK(ed_icon_parse(ed_icon_data(ed_icon_name(i)), &ic));
        ED_CHECK(ic.w == 24 && ic.h == 24);
        dark = clear = 0;
        for (k = 0; k < ic.w * ic.h; k++) {
            if (ic.none[ic.px[k]])
                clear++;
            else if (ed_icon_luma(ic.rgb[ic.px[k]]) < 128)
                dark++;
        }
        ED_CHECK(clear > 0 && dark >= 20);
        ed_icon_free(&ic);
    }
    ED_CHECK(ed_icon_data("line") != NULL);
    ED_CHECK(ed_icon_data("quit") == NULL);
    ED_CHECK(ed_icon_name(n) == NULL);
}
