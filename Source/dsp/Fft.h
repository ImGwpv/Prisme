#pragma once

#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace prisme
{

/** Complex FFT, power-of-two sizes. Stockham autosort radix-4 (plus one radix-2 stage
    when needed) on split real/imaginary arrays, so the inner loops vectorise. */
class Fft
{
public:
    explicit Fft (int order)
        : n (1 << order), twRe ((size_t) n), twIm ((size_t) n), tmpRe ((size_t) n), tmpIm ((size_t) n)
    {
        for (int i = 0; i < n; ++i)
        {
            const auto a = -2.0 * 3.14159265358979323846 * i / n;
            twRe[(size_t) i] = (float) std::cos (a);
            twIm[(size_t) i] = (float) std::sin (a);
        }
    }

    int size() const noexcept { return n; }

    /** Forward transform, in place. */
    void perform (float* re, float* im) noexcept
    {
        auto* xr = re;            auto* xi = im;
        auto* yr = tmpRe.data();  auto* yi = tmpIm.data();
        int len = n, stride = 1;

        while (len >= 4)
        {
            stage4 (len, stride, xr, xi, yr, yi);
            std::swap (xr, yr);
            std::swap (xi, yi);
            len >>= 2;
            stride <<= 2;
        }

        if (len == 2)
        {
            stage2 (stride, xr, xi, yr, yi);
            std::swap (xr, yr);
            std::swap (xi, yi);
        }

        if (xr != re)
        {
            std::copy_n (xr, n, re);
            std::copy_n (xi, n, im);
        }
    }

private:
    void stage4 (int len, int s, const float* __restrict xr, const float* __restrict xi,
                 float* __restrict yr, float* __restrict yi) const noexcept
    {
        const int q1 = len / 4;

        for (int p = 0; p < q1; ++p)
        {
            const auto w1r = twRe[(size_t) (p * s)],     w1i = twIm[(size_t) (p * s)];
            const auto w2r = twRe[(size_t) (2 * p * s)], w2i = twIm[(size_t) (2 * p * s)];
            const auto w3r = twRe[(size_t) (3 * p * s)], w3i = twIm[(size_t) (3 * p * s)];

            const float* __restrict ar = xr + s * p;            const float* __restrict ai = xi + s * p;
            const float* __restrict br = xr + s * (p + q1);     const float* __restrict bi = xi + s * (p + q1);
            const float* __restrict cr = xr + s * (p + 2 * q1); const float* __restrict ci = xi + s * (p + 2 * q1);
            const float* __restrict dr = xr + s * (p + 3 * q1); const float* __restrict di = xi + s * (p + 3 * q1);
            float* __restrict o0r = yr + s * (4 * p);     float* __restrict o0i = yi + s * (4 * p);
            float* __restrict o1r = yr + s * (4 * p + 1); float* __restrict o1i = yi + s * (4 * p + 1);
            float* __restrict o2r = yr + s * (4 * p + 2); float* __restrict o2i = yi + s * (4 * p + 2);
            float* __restrict o3r = yr + s * (4 * p + 3); float* __restrict o3i = yi + s * (4 * p + 3);

            for (int q = 0; q < s; ++q)
            {
                const auto apcR = ar[q] + cr[q], apcI = ai[q] + ci[q];
                const auto amcR = ar[q] - cr[q], amcI = ai[q] - ci[q];
                const auto bpdR = br[q] + dr[q], bpdI = bi[q] + di[q];
                const auto jbmdR = -(bi[q] - di[q]), jbmdI = br[q] - dr[q];

                o0r[q] = apcR + bpdR;
                o0i[q] = apcI + bpdI;
                const auto t1r = amcR - jbmdR, t1i = amcI - jbmdI;
                o1r[q] = w1r * t1r - w1i * t1i;
                o1i[q] = w1r * t1i + w1i * t1r;
                const auto t2r = apcR - bpdR, t2i = apcI - bpdI;
                o2r[q] = w2r * t2r - w2i * t2i;
                o2i[q] = w2r * t2i + w2i * t2r;
                const auto t3r = amcR + jbmdR, t3i = amcI + jbmdI;
                o3r[q] = w3r * t3r - w3i * t3i;
                o3i[q] = w3r * t3i + w3i * t3r;
            }
        }
    }

    static void stage2 (int s, const float* __restrict xr, const float* __restrict xi,
                        float* __restrict yr, float* __restrict yi) noexcept
    {
        for (int q = 0; q < s; ++q)
        {
            yr[q] = xr[q] + xr[q + s];      yi[q] = xi[q] + xi[q + s];
            yr[q + s] = xr[q] - xr[q + s];  yi[q + s] = xi[q] - xi[q + s];
        }
    }

    int n;
    std::vector<float> twRe, twIm, tmpRe, tmpIm;
};

} // namespace prisme
