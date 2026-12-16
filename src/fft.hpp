#pragma once
/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
/* Real FFTs in double precision, several channels at a time. */

#include <complex>
#include <cstddef>

/* `rows` transforms of `n` samples. Row r starts at time + r * n, and its
 * n / 2 + 1 bins at freq + r * (n / 2 + 1). */
void fft_forward(size_t rows, size_t n, const double *time, std::complex<double> *freq);

/* Scaled by 1 / n, so that it undoes fft_forward(). */
void fft_inverse(size_t rows, size_t n, const std::complex<double> *freq, double *time);
