/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
#include "convolver.hpp"

#include "fft.hpp"

#include <algorithm>
#include <stdexcept>

namespace {

constexpr size_t MIN_AUTO = 1024, MAX_AUTO = 65536;

/* sum += x * h, written out because the library's complex product also
 * handles infinities, which stops the compiler from using SIMD. */
void multiply_add(const std::complex<double> *x, const std::complex<double> *h,
                  std::complex<double> *sum, size_t bins)
{
    const double *a = reinterpret_cast<const double *>(x), *b = reinterpret_cast<const double *>(h);
    double *s = reinterpret_cast<double *>(sum);
    for (size_t k = 0; k < 2 * bins; k += 2) {
        s[k] += a[k] * b[k] - a[k + 1] * b[k + 1];
        s[k + 1] += a[k] * b[k + 1] + a[k + 1] * b[k];
    }
}

}  // namespace

convolver::convolver(const filter_matrix &m, size_t block)
    : inputs_(m.inputs), outputs_(m.outputs), block_(block), parts_((size_t)m.outputs)
{
    if (block_ == 0)
        for (block_ = MIN_AUTO; block_ < m.length() && block_ < MAX_AUTO;) block_ *= 2;
    if (block_ & (block_ - 1)) throw std::invalid_argument("convolver: block must be a power of two");
    bins_ = block_ + 1;

    std::vector<double> t(2 * block_);
    for (const auto &c : m.cells) {
        for (size_t at = 0, i = 0; at < c.h.size(); at += block_, i++) {
            const auto from = c.h.begin() + (ptrdiff_t)at;
            const auto to = c.h.begin() + (ptrdiff_t)std::min(at + block_, c.h.size());
            if (std::all_of(from, to, [](double v) { return v == 0.0; })) continue;
            std::fill(std::copy(from, to, t.begin()), t.end(), 0.0);
            part p{c.in, i, std::vector<cplx>(bins_)};
            fft_forward(1, 2 * block_, t.data(), p.h.data());
            parts_[(size_t)c.out].push_back(std::move(p));
            depth_ = std::max(depth_, i + 1);
        }
    }
    past_.resize((size_t)inputs_ * block_);
    time_.resize((size_t)std::max(inputs_, outputs_) * 2 * block_);
    spectra_.resize(depth_ * (size_t)inputs_ * bins_);
    sum_.resize((size_t)outputs_ * bins_);
}

void convolver::reset()
{
    std::fill(past_.begin(), past_.end(), 0.0);
    std::fill(spectra_.begin(), spectra_.end(), cplx{});
}

void convolver::process(const double *const *in, double *const *out)
{
    const size_t row = (size_t)inputs_ * bins_;
    head_ = (head_ + 1) % depth_;
    for (size_t i = 0; i < (size_t)inputs_; i++) {
        double *t = time_.data() + i * 2 * block_, *p = past_.data() + i * block_;
        std::copy(p, p + block_, t);
        std::copy(in[i], in[i] + block_, t + block_);
        std::copy(in[i], in[i] + block_, p);
    }
    fft_forward((size_t)inputs_, 2 * block_, time_.data(), spectra_.data() + head_ * row);

    std::fill(sum_.begin(), sum_.end(), cplx{});
    for (size_t o = 0; o < (size_t)outputs_; o++)
        for (const auto &p : parts_[o])
            multiply_add(spectra_.data() + (head_ + depth_ - p.index) % depth_ * row + (size_t)p.in * bins_,
                         p.h.data(), sum_.data() + o * bins_, bins_);

    fft_inverse((size_t)outputs_, 2 * block_, sum_.data(), time_.data());
    for (size_t o = 0; o < (size_t)outputs_; o++) {
        const double *t = time_.data() + o * 2 * block_ + block_;
        std::copy(t, t + block_, out[o]);
    }
}
