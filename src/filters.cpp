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
