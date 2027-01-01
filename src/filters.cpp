/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
#include "filters.hpp"

#include "fft.hpp"
#include "wav.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <map>
#include <new>
#include <numeric>

namespace {

struct ir_file {
    int channels;
    size_t frames;
    std::vector<double> data;    /* interleaved */
};

/* A limit only against files that are not impulse responses. */
constexpr uint64_t MAX_FRAMES = 1u << 24;

bool read_ir(const std::string &path, int rate_hz, ir_file &out, std::string &err)
{
    wav_reader w;
    if (!w.open(path, err)) return false;
    const wav_info &i = w.info();
    if (i.rate_hz != rate_hz) {
        err = path + ": is at " + std::to_string(i.rate_hz) + " Hz, but the configuration at "
            + std::to_string(rate_hz) + " Hz";
        return false;
    }
    if (i.frames == 0 || i.frames > MAX_FRAMES) {
        err = path + (i.frames ? ": too long for a filter" : ": empty");
        return false;
    }
    out.channels = i.channels;
    out.frames = (size_t)i.frames;
    out.data.resize(out.frames * (size_t)i.channels);
    if (w.read(out.data.data(), out.frames) != out.frames) {
        err = path + ": read error";
        return false;
    }
    for (double v : out.data) {
        if (!std::isfinite(v)) {
            err = path + ": contains values that are not numbers";
            return false;
        }
    }
    return true;
}

/* Resampling, by the response: a filter is transformed at a length that
 * gives both rates the same distance between bins, and its bins become those
 * of the new filter, which the inverse transform at the other length turns
 * into samples. fft_inverse() divides by that length, so the response comes
 * out as it went in, and the gain with it.
 *
 * A filter keeps its response up to this share of the lower of the two
 * Nyquist frequencies, which is 20 kHz at 44.1 kHz. */
constexpr double KEEP = 20000.0 / 22050.0;

/* From there to that Nyquist frequency it fades into its continuation, along
 * the running sum of a Kaiser window. That shape decides how far the
 * conversion spreads a sample in time: as far as spread() says, and beyond
 * that more than 100 dB less. */
constexpr double BETA = 14.0;

constexpr double PI = 3.14159265358979323846;

using cplx = std::complex<double>;

/* Modified Bessel function of the first kind, order 0. */
double bessel_i0(double x)
{
    double sum = 1.0, term = 1.0;
    for (int k = 1; term > 1e-17 * sum; k++) {
        const double q = x / (2.0 * k);
        term *= q * q;
        sum += term;
    }
    return sum;
}

/* How much of a filter's own response is kept in bins `flat` to `top`: all
 * of it at the first, none at the last. */
std::vector<double> fade(size_t flat, size_t top)
{
    const size_t n = top - flat;
    std::vector<double> w(n + 1, 0.0);
    double sum = 0.0;
    for (size_t k = 0; k < n; k++) {
        const double u = (2.0 * (double)k + 1.0) / (double)n - 1.0;
        w[k] = bessel_i0(BETA * std::sqrt(1.0 - u * u));
        sum += w[k];
    }
    double left = sum;
    for (size_t k = 0; k < n; k++) {
        const double step = w[k];
        w[k] = left / sum;
        left -= step;
    }
    return w;
}

/* How far a sample is spread, each way, in seconds: to the first zero of
 * the Kaiser window's transform, and by what the glide of the continuation
 * can change its delay. Going down that is more, because the glide has only
 * half the cross-fade to the new Nyquist frequency. */
double spread(double from_hz, double to_hz)
{
    const double low = std::min(from_hz, to_hz) / 2.0;
    return std::sqrt(BETA * BETA + PI * PI) / (PI * (1.0 - KEEP) * low)
        + 1.0 / (4.0 * (to_hz / 2.0 - (1.0 + KEEP) / 2.0 * low));
}

/* What a filter is taken to do above the range where its response is kept:
 * the level of the top sixth of an octave of that range, and the delay it
 * has there. */
struct continuation {
    double level, phase, delay, mid;    /* phase at bin `mid`; delay in turns per bin */

    /* `f` has the filter's n / 2 + 1 bins. Those up to `flat` are kept as
     * they are, and from there to `top` they fade into this. `length` is the
     * filter's, and `last` the bin of the new Nyquist frequency. */
    continuation(const std::vector<cplx> &f, size_t n, size_t flat, size_t top, size_t length, size_t last)
    {
        const size_t from = (size_t)(0.9 * (double)flat);
        double power = 0.0;
        cplx turn = 0.0, sum = 0.0;
        for (size_t j = from; j < flat; j++) {
            power += std::norm(f[j]);
            turn += f[j + 1] * std::conj(f[j]);
        }
        /* The average over a band, so that a narrow notch is not taken for
         * the level, and a delay that lies within the filter. */
        level = std::sqrt(power / (double)(flat - from));
        delay = std::clamp(-std::arg(turn) / (2.0 * PI), 0.0, (double)(length - 1) / (double)n);
        mid = (double)(flat + top) / 2.0;
        for (size_t j = from; j <= flat; j++)
            sum += f[j] * std::polar(1.0, 2.0 * PI * delay * ((double)j - mid));
        phase = std::arg(sum);
        /* Samples are real, so the bin at the new Nyquist frequency has to
         * be: the delay is changed by the little that brings its phase to a
         * multiple of pi. Pinned in the middle of the cross-fade, it stays
         * close to the filter's own phase there. */
        const double span = (double)last - mid, end = phase - 2.0 * PI * delay * span;
        delay += (end - PI * std::round(end / PI)) / (2.0 * PI * span);
    }

    cplx at(size_t bin) const { return std::polar(level, phase - 2.0 * PI * delay * ((double)bin - mid)); }
};

/* How many samples of a filter are not zero, as far as it matters: 0, 1 or
 * 2 for more. `at` is where the last of them is. */
int count_samples(const std::vector<double> &h, size_t &at)
{
    int n = 0;
    for (size_t k = 0; k < h.size() && n < 2; k++) {
        if (h[k] == 0.0) continue;
        at = k;
        n++;
    }
    return n;
}

std::string hz(uint64_t rate) { return std::to_string(rate) + " Hz"; }

/* With two decimal places. */
std::string hundredths(double v)
{
    const long long n = std::llround(100.0 * v);
    return std::to_string(n / 100) + (n % 100 < 10 ? ".0" : ".") + std::to_string(n % 100);
}

}  // namespace

size_t filter_matrix::length() const
{
    size_t n = 0;
    for (const auto &c : cells) n = std::max(n, c.h.size());
    return n;
}

bool filters_load(const filter_cfg &cfg, filter_matrix &out, std::string &err)
{
    out = filter_matrix{};
    out.rate_hz = cfg.rate_hz;
    out.inputs = cfg.inputs;
    out.outputs = cfg.outputs;
    out.mask = cfg.mask;

    std::map<std::string, ir_file> files;
    std::map<std::pair<int, int>, std::vector<double>> sum;    /* by out, in */
    size_t shortest = SIZE_MAX, longest = 0;
    for (const auto &p : cfg.paths) {
        auto it = files.find(p.file);
        if (it == files.end()) {
            it = files.emplace(p.file, ir_file{}).first;
            if (!read_ir(p.file, cfg.rate_hz, it->second, err)) return false;
        }
        const ir_file &f = it->second;
        if (p.file_channel >= f.channels) {
            err = cfg.name + ": " + p.file + " has no channel " + std::to_string(p.file_channel)
                + "; it has " + std::to_string(f.channels) + ", counted from 0";
            return false;
        }
        shortest = std::min(shortest, f.frames);
        longest = std::max(longest, f.frames);
        for (const auto &i : p.in) {
            for (const auto &o : p.out) {
                const double ms = cfg.in_delay_ms[(size_t)i.first] + cfg.out_delay_ms[(size_t)o.first];
                const size_t delay = (size_t)std::llround(ms * 1e-3 * cfg.rate_hz);
                auto &h = sum[{o.first, i.first}];
                if (h.size() < delay + f.frames) h.resize(delay + f.frames, 0.0);
                const double g = i.second * o.second;
                const double *s = f.data.data() + p.file_channel;
                for (size_t k = 0; k < f.frames; k++) h[delay + k] += g * s[k * (size_t)f.channels];
            }
        }
    }
    if (shortest != longest)
        out.notes.push_back("the filter files differ in length (" + std::to_string(shortest) + " to "
                            + std::to_string(longest)
                            + " samples); if they are linear phase, the speakers will not be in time");
    std::vector<bool> fed((size_t)cfg.outputs, false);
    for (auto &s : sum) {
        auto &h = s.second;
        while (!h.empty() && h.back() == 0.0) h.pop_back();
        if (h.empty()) continue;
        fed[(size_t)s.first.first] = true;
        out.cells.push_back({s.first.second, s.first.first, std::move(h)});
    }
    for (size_t o = 0; o < fed.size(); o++)
        if (!fed[o]) out.notes.push_back("output " + std::to_string(o) + " has no filter and is silent");
    return true;
}

bool filters_resample(filter_matrix &m, int rate_hz, std::string &err, filter_resampling *done)
{
    if (done) *done = filter_resampling{};
    if (m.rate_hz <= 0 || rate_hz <= 0) {
        err = "filters cannot be resampled from " + std::to_string(m.rate_hz) + " Hz to "
            + std::to_string(rate_hz) + " Hz";
        return false;
    }
    if (rate_hz == m.rate_hz) return true;
    const uint64_t r1 = (uint64_t)m.rate_hz, r2 = (uint64_t)rate_hz, g = std::gcd(r1, r2);

    /* Filters of one sample are moved. The others are transformed, and all
     * made later by `shift` for what that puts before their start. */
    size_t longest = 0, at = 0, shift = 0;
    bool moved = false;
    for (const auto &c : m.cells) {
        const int n = count_samples(c.h, at);
        if (n == 2) longest = std::max(longest, c.h.size());
        moved = moved || n == 1;
    }
    if (longest) shift = (size_t)std::ceil(spread((double)r1, (double)r2) * (double)r2);

    /* Transforms with the same distance between bins at both rates, so that
     * bins can be copied, and long enough that what runs past the ends does
     * not come round onto the filter. */
    size_t k = 2;
    while ((r1 / g) * k < 2 * longest + 4 * (shift * r1 / r2 + 1)) k *= 2;
    const size_t n1 = (size_t)(r1 / g) * k, n2 = (size_t)(r2 / g) * k;
    const size_t top = std::min(n1, n2) / 2, flat = (size_t)(KEEP * (double)top);

    std::vector<filter_cell> cells;
    double lost = 0.0;
    try {
        std::vector<double> keep, t1, t2;
        std::vector<cplx> f1, f2;
        if (longest) {
            keep = fade(flat, top);
            t1.resize(n1);
            t2.resize(n2);
            f1.resize(n1 / 2 + 1);
            f2.resize(n2 / 2 + 1);
        }
        for (const auto &c : m.cells) {
            const int n = count_samples(c.h, at);
            if (n == 0) {
                cells.push_back(c);
                continue;
            }
            if (n == 1) {
                std::vector<double> h((size_t)((2 * at * r2 + r1) / (2 * r1)) + shift + 1, 0.0);
                h.back() = c.h[at];
                cells.push_back({c.in, c.out, std::move(h)});
                continue;
            }
            std::fill(std::copy(c.h.begin(), c.h.end(), t1.begin()), t1.end(), 0.0);
            fft_forward(1, n1, t1.data(), f1.data());
            std::copy(f1.begin(), f1.begin() + (ptrdiff_t)flat + 1, f2.begin());
            /* The filter's own response fades into the continuation, which
             * is all there is from the lower Nyquist frequency on. */
            const continuation above(f1, n1, flat, top, c.h.size(), n2 / 2);
            for (size_t j = flat + 1; j <= n2 / 2; j++) {
                f2[j] = above.at(j);
                if (j < top) f2[j] += keep[j - flat] * (f1[j] - f2[j]);
            }
            f2[n2 / 2] = f2[n2 / 2].real();
            fft_inverse(1, n2, f2.data(), t2.data());

            /* As long as it was, and `shift` more at each end. */
            std::vector<double> h((size_t)((c.h.size() * r2 + r1 - 1) / r1) + 2 * shift);
            for (size_t i = 0; i < h.size(); i++) h[i] = t2[(i + n2 - shift) % n2];
            double all = 0.0, cut = 0.0;
            for (size_t i = 0; i < n2; i++) {
                all += t2[i] * t2[i];
                if (i >= h.size() - shift && i < n2 - shift) cut += t2[i] * t2[i];
            }
            if (all > 0.0) lost = std::max(lost, cut / all);
            cells.push_back({c.in, c.out, std::move(h)});
        }
    } catch (const std::bad_alloc &) {
        err = "not enough memory to resample filters of " + std::to_string(longest) + " samples from "
            + hz(r1) + " to " + hz(r2);
        return false;
    }

    std::string note = "the filters are for " + hz(r1);
    if (longest) {
        note += " and were resampled to " + hz(r2) + ": everything is "
            + hundredths(1e3 * (double)shift / (double)r2) + " ms (" + std::to_string(shift)
            + " samples) later";
        note += ", and above " + hz((uint64_t)std::llround(KEEP * (double)std::min(r1, r2) / 2.0))
            + " each filter continues at the level it has just below";
        if (moved) note += "; a filter of one sample stays one, its delay rounded to a whole sample";
    } else {
        note += ": their delays were converted to " + hz(r2) + ", rounded to whole samples";
    }
    m.notes.push_back(note);
    m.cells = std::move(cells);
    m.rate_hz = rate_hz;
    if (done) *done = {shift, lost};
    return true;
}

std::vector<filter_gain> filters_gain(const filter_matrix &m)
{
    size_t n = 1024;
    while (n < m.length() * 2) n *= 2;
    std::vector<double> time(n);
    std::vector<std::complex<double>> freq(n / 2 + 1);
    std::vector<std::vector<double>> level((size_t)m.outputs);
    std::vector<filter_gain> g((size_t)m.outputs, {0.0, 0.0});
    for (const auto &c : m.cells) {
        const size_t o = (size_t)c.out;
        for (double v : c.h) g[o].any += std::fabs(v);
        std::fill(std::copy(c.h.begin(), c.h.end(), time.begin()), time.end(), 0.0);
        fft_forward(1, n, time.data(), freq.data());
        level[o].resize(freq.size(), 0.0);
        for (size_t k = 0; k < freq.size(); k++) level[o][k] += std::abs(freq[k]);
    }
    for (size_t o = 0; o < g.size(); o++)
        for (double v : level[o]) g[o].sine = std::max(g[o].sine, v);
    return g;
}

double filters_safe_level(const filter_matrix &m)
{
    double worst = 1.0;
    for (const auto &g : filters_gain(m)) worst = std::max(worst, g.any);
    return 1.0 / worst;
}

void filters_scale(filter_matrix &m, double level)
{
    if (level == 1.0) return;
    for (auto &c : m.cells)
        for (double &v : c.h) v *= level;
}

bool filters_is_copy(const filter_matrix &m, int out)
{
    int ones = 0;
    for (const auto &c : m.cells) {
        if (c.out != out) continue;
        for (double v : c.h) {
            if (v == 0.0) continue;
            if (v != 1.0) return false;
            ones++;
        }
    }
    return ones <= 1;
}
