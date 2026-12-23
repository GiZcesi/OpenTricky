/*
 * recomp_sse_ftz.c -- the flush-to-zero mode of the SSE operations of the functions that take a
 * reciprocal square root (recomp_types.h, "Flush-to-zero", which says which and why).
 *
 * What the CPU does with bit 15 of MXCSR set and the underflow exception masked: when the result,
 * rounded to 24 bits as if the exponent had no limit, is smaller than 2^-126, it writes a zero of the
 * result's sign, whether the result was exact or not. The operations come here only with a result
 * that is a denormal or 2^-126 itself.
 */
#include "recomp_types.h"

__thread int g_sse_ftz;

void recomp_ldmxcsr(uint32_t mxcsr)
{
    g_sse_ftz = (int)(mxcsr >> 15 & 1u);
}

static float ss_underflow(float r, float a, float b, char op)
{
    double x = r;                               /* a sum or a difference this small is exact */
    if (!g_sse_ftz || !SSE_XBOX_BITS()) return r;
    if (op == '*') x = (double)a * b;           /* exact: 48 bits at most */
    else if (op == '/') x = (double)a / b;
    /* 24 bits round to 2^-126, a normal number, from 2^-126 - 2^-151 on. A denormal has fewer bits: it
     * rounds to 2^-126 from 2^-126 - 2^-150 on, and in between the CPU still writes a zero. */
    return fabs(x) < 0x1.FFFFFFp-127 ? copysignf(0.0f, r) : r;
}

__m128 recomp_ps_underflow(__m128 r, __m128 a, __m128 b, char op)
{
    recomp_xmm_t vr, va, vb;
    int i;
    _mm_storeu_ps(vr.l, r); _mm_storeu_ps(va.l, a); _mm_storeu_ps(vb.l, b);
    for (i = 0; i < 4; i++)
        if (vr.u[i] + vr.u[i] - 1u < 0x01000000u)
            vr.l[i] = ss_underflow(vr.l[i], va.l[i], vb.l[i], op);
    return _mm_loadu_ps(vr.l);
}
