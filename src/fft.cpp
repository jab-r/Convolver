/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
#include "fft.hpp"

#define POCKETFFT_CACHE_SIZE 16
#define POCKETFFT_NO_MULTITHREADING
#include "pocketfft_hdronly.h"

namespace {

constexpr ptrdiff_t REAL = sizeof(double), CPLX = sizeof(std::complex<double>);

}  // namespace

void fft_forward(size_t rows, size_t n, const double *time, std::complex<double> *freq)
{
    if (rows == 0) return;
    pocketfft::r2c<double>({rows, n}, {(ptrdiff_t)n * REAL, REAL},
                           {(ptrdiff_t)(n / 2 + 1) * CPLX, CPLX}, 1, true, time, freq, 1.0);
}

void fft_inverse(size_t rows, size_t n, const std::complex<double> *freq, double *time)
{
    if (rows == 0) return;
    pocketfft::c2r<double>({rows, n}, {(ptrdiff_t)(n / 2 + 1) * CPLX, CPLX},
                           {(ptrdiff_t)n * REAL, REAL}, 1, false, freq, time, 1.0 / (double)n);
}
