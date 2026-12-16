/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
#include "samples.hpp"

#include <cmath>

double quantizer::uniform()
{
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return (double)rng_ / 4294967296.0 - 0.5;
}

void quantizer::run(const double *in, size_t n, int32_t *out, size_t stride)
{
    for (size_t i = 0; i < n; i++) {
        double v = in[i] * 8388608.0;
        if (dither_) {
            v += uniform();
            v += uniform();
        }
        v = std::nearbyint(v);
        if (!(v <= 8388607.0 && v >= -8388608.0)) {
            v = v > 0.0 ? 8388607.0 : -8388608.0;
            clipped_++;
        }
        out[i * stride] = (int32_t)v;
    }
}

bool is_dop(const double *in, size_t frames, int channels)
{
    constexpr size_t ENOUGH = 64;
    if (frames < ENOUGH) return false;
    int last = 0;
    for (size_t f = 0; f < ENOUGH; f++) {
        for (int c = 0; c < channels; c++) {
            /* The marker is the top 8 bits: 05 and FA in turn. */
            const int top = (int)std::floor(in[f * (size_t)channels + (size_t)c] * 128.0) & 0xFF;
            if (top != 0x05 && top != 0xFA) return false;
            if (c == 0 && top == last) return false;
            if (c == 0) last = top;
            if (top != last) return false;
        }
    }
    return true;
}
