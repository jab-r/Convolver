#pragma once
/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
/* To 24 bits, and what must not be filtered. */

#include <cstddef>
#include <cstdint>

/* Rounds to 24 bits with TPDF dither. One per channel, with its own seed, so
 * that the channels' dither is not the same. */
class quantizer {
public:
    quantizer(uint32_t seed, bool dither) : rng_(seed * 2654435769u | 1u), dither_(dither) {}

    /* 1.0 is full scale. Writes every `stride`-th value of `out`. */
    void run(const double *in, size_t n, int32_t *out, size_t stride);

    uint64_t clipped() const { return clipped_; }

private:
    double uniform();

    uint32_t rng_;
    bool dither_;
    uint64_t clipped_ = 0;
};

/* True if interleaved samples (1.0 is full scale) are DSD in PCM frames
 * (DoP), which filtering would turn into noise. */
bool is_dop(const double *in, size_t frames, int channels);
