/* format.c - lengths for display in the model's units (UX_SPEC 7.1). */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "doc/model.h"
#include "vcb/vcb.h"

const char *ed_unit_name(int units)
{
    switch (units) {
    case ED_UNIT_CM: return "cm";
    case ED_UNIT_M:  return "m";
    case ED_UNIT_IN: return "\"";
    case ED_UNIT_FT: return "'";
    }
    return "mm";
}

static double round_to(double x, int prec)
{
    double k = pow(10.0, (double)prec);

    return floor(x * k + 0.5) / k;
}

void ed_vcb_fmt(double mm, int units, int prec, char *buf, int n)
{
    double x = mm / ed_unit_mm(units), shown, ft, in;
    const char *approx;
    char *b = buf;
    int sign = mm < 0.0;

    if (prec < 0)
        prec = 0;
    if (prec > 6)
        prec = 6;
    x = fabs(x);
    if (units == ED_UNIT_FT) {
        /* feet and inches: 1' 6" */
        in = x * 12.0;
        ft = floor(in / 12.0 + 1e-9);
        in = round_to(in - 12.0 * ft, prec);
        if (in >= 12.0) {
            ft += 1.0;
            in -= 12.0;
        }
        shown = ft * 12.0 + in;
        approx = fabs(shown - x * 12.0) > 1e-9 * (1.0 + x) ? "~ " : "";
        ed_snprintf(b, (size_t)n, "%s%s%.0f' %.*f\"", approx, sign ? "-" : "",
                    ft, prec, in);
        return;
    }
    shown = round_to(x, prec);
    approx = fabs(shown - x) > 1e-9 * (1.0 + x) ? "~ " : "";
    ed_snprintf(b, (size_t)n, "%s%s%.*f%s", approx, sign && shown > 0.0 ?
                "-" : "", prec, shown, ed_unit_name(units));
}
