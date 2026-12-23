"""
rcpss / rcpps / rsqrtss / rsqrtps as the Intel CPU answers them (the Xbox's Pentium III).

The CPU does not compute 1/x or 1/sqrt(x): it reads a table, and the code that uses
these instructions refines the guess with a Newton step. Its tables follow a formula:

  rcp    index = the top 11 bits of the input's mantissa; value = 1 / (the middle of
         that interval), rounded to nearest to 12 bits of mantissa;
  rsqrt  index = the exponent field's lowest bit and the top 10 bits of the mantissa;
         value = 1 / sqrt(the middle of that interval), rounded the same way.

So the lifted code reproduces the hardware's bits with integer operations only: the
same bits on any PC, whoever made its CPU. Checked against an Intel CPU on all 2^32
inputs of rcpps and rsqrtps. The exponent and the special values (zero,
denormal, infinity, NaN, negative, tiny results) are handled in recomp_types.h.

    python -m tools.recomp.sse_approx <out.c>      write the tables as C
"""

import sys
from math import isqrt


def rcp_table():
    """2048 entries: 12-bit mantissa of 1 / (1 + (2i + 1) / 4096), result in (0.5, 1)."""
    out = []
    for i in range(2048):
        # t = round((2 / x - 1) * 4096), x = (4097 + 2i) / 4096: exact, no tie (odd divisor)
        num, den = 4096 * (4095 - 2 * i), 4097 + 2 * i
        out.append((2 * num + den) // (2 * den))
    return out


def rsqrt_table():
    """2048 entries, index (e & 1) << 10 | top 10 mantissa bits: 12-bit mantissa of
    1 / sqrt(x), x the middle of the interval (odd e: [1, 2); even e: [2, 4)), result in (0.5, 1)."""
    out = [0] * 2048
    for odd in (0, 1):
        for i in range(1024):
            # x = (2049 + 2i) / 2048, times 2 for an even exponent field
            xn, xd = (2049 + 2 * i) * (1 if odd else 2), 2048
            # t = floor((2 / sqrt(x) - 1) * 4096 + 1/2) = floor((floor(16384 / sqrt(x)) - 8191) / 2)
            two_y = isqrt((16384 * 16384 * xd) // xn)
            out[(odd << 10) | i] = (two_y - 8191) // 2
    return out


def c_source():
    def block(name, tab, what):
        rows = [", ".join("%4d" % v for v in tab[k:k + 16]) for k in range(0, len(tab), 16)]
        return ("/* %s */\nconst uint16_t %s[2048] = {\n    %s\n};\n"
                % (what, name, ",\n    ".join(rows)))
    return ("/* recomp_sse_approx.c -- written by xboxrecomp/tools/recomp/sse_approx.py: do not edit.\n"
            " * The tables of rcpss / rcpps / rsqrtss / rsqrtps (recomp_types.h, SSE_XBOX_BITS). */\n"
            "#include <stdint.h>\n\n"
            + block("recomp_rcp_tab", rcp_table(),
                    "rcp: index = mantissa >> 12; 12-bit mantissa of the result, shifted left by 11")
            + "\n"
            + block("recomp_rsqrt_tab", rsqrt_table(),
                    "rsqrt: index = (exponent & 1) << 10 | mantissa >> 13; 12-bit mantissa of the result, "
                    "shifted left by 11")
            + "\n/* 1: the CPU's bits (the default); 0: the port's older maths, for the runs recorded before (by their replay file's version) */\n"
            "int g_sse_xbox_bits = 1;\n"
            "__thread int g_sse_xbox_bits_here = -1;\n")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with open(sys.argv[1], "w", newline="\n") as f:
        f.write(c_source())
