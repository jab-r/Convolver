/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
/* convolver-test PATH-OF-convolve */

#include "convolver.hpp"
#include "samples.hpp"
#include "wav.hpp"

#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static int fails;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
            fails++; \
        } \
    } while (0)

static std::mt19937 rng(1);
static fs::path dir;
static std::string tool;

using wave = std::vector<double>;

static wave noise(size_t n, double amp = 1.0)
{
    std::uniform_real_distribution<double> d(-amp, amp);
    wave v(n);
    for (double &x : v) x = d(rng);
    return v;
}

/* Through the engine, in blocks. */
static std::vector<wave> run(convolver &c, const std::vector<wave> &in, int outputs, size_t n)
{
    const size_t b = c.block();
    std::vector<wave> padded = in, out((size_t)outputs, wave((n + b - 1) / b * b));
    for (auto &s : padded) s.resize(out[0].size(), 0.0);
    for (size_t at = 0; at < out[0].size(); at += b) {
        std::vector<const double *> i;
        std::vector<double *> o;
        for (auto &s : padded) i.push_back(s.data() + at);
        for (auto &s : out) o.push_back(s.data() + at);
        c.process(i.data(), o.data());
    }
    for (auto &s : out) s.resize(n);
    return out;
}

/* By the definition, one product at a time. */
static std::vector<wave> direct(const filter_matrix &m, const std::vector<wave> &in, size_t n)
{
    std::vector<wave> out((size_t)m.outputs, wave(n));
    for (const auto &c : m.cells)
        for (size_t k = 0; k < c.h.size(); k++)
            for (size_t i = 0; i < in[0].size() && i + k < n; i++)
                out[(size_t)c.out][i + k] += c.h[k] * in[(size_t)c.in][i];
    return out;
}

static double worst(const std::vector<wave> &a, const std::vector<wave> &b)
{
    double w = 0.0;
    for (size_t c = 0; c < a.size(); c++)
        for (size_t i = 0; i < a[c].size(); i++) w = std::max(w, std::fabs(a[c][i] - b[c][i]));
    return w;
}

static void test_engine()
{
    double w = 0.0;
    for (size_t block : {16u, 64u, 256u, 1024u, 0u}) {
        for (size_t len : {1u, 15u, 16u, 17u, 1000u, 3000u}) {
            filter_matrix m;
            m.inputs = 3;
            m.outputs = 4;                         /* output 3 is not fed */
            m.cells = {{0, 0, noise(len)}, {2, 0, noise(len / 2 + 1)}, {1, 1, noise(len)},
                       {0, 2, noise(len)}, {1, 2, noise(len)}, {2, 2, noise(len)}};
            /* A hole of several blocks, as a delay makes. */
            wave late(len + 700, 0.0);
            late.back() = 0.5;
            m.cells.push_back({2, 1, late});
            const std::vector<wave> in = {noise(2500), noise(2500), noise(2500)};
            const size_t n = 2500 + m.length();
            convolver c(m, block);
            const auto want = direct(m, in, n);
            const double e = worst(run(c, in, 4, n), want);
            w = std::max(w, e);
            c.reset();
            CHECK(worst(run(c, in, 4, n), want) == e);     /* nothing left over */
        }
    }
    printf("engine against direct convolution: largest error %.1e of full scale\n", w);
    CHECK(w < 1e-12);

    /* As long as real filters are. */
    filter_matrix m;
    m.inputs = m.outputs = 1;
    m.cells = {{0, 0, noise(65536, 0.01)}};
    const std::vector<wave> in = {noise(70000)};
    for (size_t block : {256u, 0u}) {
        convolver c(m, block);
        const double e = worst(run(c, in, 1, 135535), direct(m, in, 135535));
        printf("65536 taps, block %zu: largest error %.1e of full scale\n", c.block(), e);
        CHECK(e < 1e-12);
    }
}

static void le(std::string &s, uint64_t v, int bytes)
{
    for (int i = 0; i < bytes; i++) s += (char)(v >> (8 * i) & 0xFF);
}

/* A plain WAV file: format 1 (PCM) or 3 (float). */
static std::string make_wav(const std::string &name, int rate, int ch, int fmt, int bits,
                            const wave &v, uint32_t mask = 0, const char *extra = "")
{
    std::string d;
    for (double x : v) {
        if (fmt == 1) {
            le(d, (uint64_t)(int64_t)std::llround(x * std::pow(2.0, bits - 1)), bits / 8);
        } else if (bits == 32) {
            const float f = (float)x;
            uint32_t u;
            memcpy(&u, &f, 4);
            le(d, u, 4);
        } else {
            uint64_t u;
            memcpy(&u, &x, 8);
            le(d, u, 8);
        }
    }
    std::string f, s = "RIFF";
    le(f, mask ? 0xFFFE : fmt, 2);
    le(f, ch, 2);
    le(f, rate, 4);
    le(f, (uint64_t)rate * ch * bits / 8, 4);
    le(f, ch * bits / 8, 2);
    le(f, bits, 2);
    if (mask) {
        le(f, 22, 2);
        le(f, bits, 2);
        le(f, mask, 4);
        le(f, fmt, 2);
        f += std::string("\0\0\0\0\x10\0\x80\0\0\xAA\0\x38\x9B\x71", 14);
    }
    le(s, 0, 4);
    s += "WAVE";
    s += std::string(extra, strlen(extra) ? 8 + 4 : 0);
    s += "fmt ";
    le(s, f.size(), 4);
    s += f + "data";
    le(s, d.size(), 4);
    s += d;
    const std::string path = (dir / name).string();
    std::ofstream(path, std::ios::binary) << s;
    return path;
}

static std::string make_text(const std::string &name, const std::string &text)
{
    const std::string path = (dir / name).string();
    std::ofstream(path, std::ios::binary) << text;
    return path;
}

static wave read_all(const std::string &path, wav_info &info)
{
    wav_reader r;
    std::string err;
    if (!r.open(path, err)) {
        printf("%s\n", err.c_str());
        info = {};
        return {};
    }
    info = r.info();
    wave v(info.frames * (size_t)info.channels);
    CHECK(r.read(v.data(), info.frames + 5) == info.frames);
    return v;
}

static void test_wav()
{
    const wave v = {0.0, 0.5, -1.0, 0.25, -0.125, 0.75};
    wav_info i;
    for (int bits : {16, 24, 32}) {
        CHECK(read_all(make_wav("a.wav", 48000, 2, 1, bits, v), i) == v);
        CHECK(i.rate_hz == 48000 && i.channels == 2 && i.bits == bits && i.frames == 3);
    }
    for (int bits : {32, 64}) CHECK(read_all(make_wav("a.wav", 96000, 3, 3, bits, v), i) == v);
    CHECK(read_all(make_wav("a.wav", 96000, 2, 3, 32, v, 0x3, "JUNK\4\0\0\0abcd"), i) == v);
    CHECK(i.mask == 3 && i.is_float);

    /* 24-bit extremes, an odd number of bytes, and our own writer. */
    const std::string path = (dir / "w.wav").string();
    const int32_t x[5] = {8388607, -8388608, 1, -1, 0};
    std::string err;
    {
        wav_writer w;
        CHECK(w.open(path, 44100, 1, 4, 5, err));
        CHECK(w.write(x, 2) && w.write(x + 2, 3) && !w.write(x, 1) && w.close());
    }
    const wave r = read_all(path, i);
    CHECK(i.mask == 4 && i.bits == 24 && r.size() == 5 && fs::file_size(path) % 2 == 0);
    for (size_t k = 0; k < r.size(); k++) CHECK(r[k] * 8388608.0 == x[k]);
    wav_writer big;
    CHECK(!big.open(path, 96000, 16, 0, 100000000, err));

    wav_reader bad;
    CHECK(!bad.open(make_text("bad.wav", "hello there, not audio"), err));
    std::string s;
    {
        std::ifstream f(path, std::ios::binary);
        s.assign(std::istreambuf_iterator<char>(f), {});
    }
    wav_reader cut;
    CHECK(!cut.open(make_text("cut.wav", s.substr(0, s.size() - 6)), err));
}

static bool load(const std::string &path, int rate, int inputs, filter_matrix &m, std::string &err)
{
    filter_cfg c;
    return cfg_find(path, rate, inputs, c, err) && filters_load(c, m, err);
}

static const wave *cell(const filter_matrix &m, int in, int out)
{
    for (const auto &c : m.cells)
        if (c.in == in && c.out == out) return &c.h;
    return nullptr;
}

static void test_cfg()
{
    make_wav("HL.wav", 44100, 2, 3, 64, {1, 2, 3, 4});     /* left 1 3, right 2 4 */
    make_wav("HR.wav", 44100, 2, 3, 64, {5, 6, 7, 8});
    filter_matrix m;
    std::string err;

    /* The cross-talk example of the format's documentation, with Windows
     * paths, line ends and spelling. */
    const std::string cross = make_text("cross.cfg",
        "44100 2 2 0\r\n0 0\r\n0 0\r\nC:\\Impulses\\HL.wav\r\n0\r\n0.0\r\n0.0\r\n"
        "C:\\Impulses\\hl.WAV\r\n1\r\n0.0\r\n1.0\r\nC:\\Impulses\\HR.wav\r\n0\r\n1.0\r\n0.0\r\n"
        "C:\\Impulses\\HR.wav\r\n1\r\n1.0\r\n1.0\r\n");
    CHECK(load(cross, 44100, 2, m, err));
    CHECK(m.cells.size() == 4 && *cell(m, 0, 0) == wave({1, 3}) && *cell(m, 0, 1) == wave({2, 4})
          && *cell(m, 1, 0) == wave({5, 7}) && *cell(m, 1, 1) == wave({6, 8}));

    /* Weights on both sides, several channels, inversion, delays, and paths
     * that add up. 1 ms is 44.1 samples. */
    const std::string mix = make_text("mix.cfg",
        "44100 3 2 33f\n0 0 0\n0 0\n");
    CHECK(!load(mix, 44100, 3, m, err) && err.find("mask") != std::string::npos);
    make_text("mix.cfg", "44100 3 2 3\n0 1 0\n0 2\nHL.wav\n0\n0.5 -1.0 2.25\n0.0 -1.5\n"
                         "HL.wav\n0\n0.5\n0.0\n");
    CHECK(load(mix, 44100, 3, m, err));
    CHECK(m.mask == 3 && *cell(m, 0, 0) == wave({1, 3}));
    const wave *h = cell(m, 1, 1);           /* -1 * -0.5, 3 ms late */
    CHECK(h && h->size() == 134 && (*h)[132] == 0.5 && (*h)[133] == 1.5 && (*h)[131] == 0.0);
    CHECK((*cell(m, 2, 0))[0] == 0.25 && (*cell(m, 1, 0))[44] == -1.0);

    const std::string head = "44100 2 2 0\n0 0\n0 0\n";
    const struct {
        const char *text, *says;
    } wrong[] = {
        {"44100 2 2\n", "expected: sample rate"},
        {"44100 2 2 0\n0 0\n", "delays are missing"},
        {"44100 2 2 0\n0 0\nHL.wav\n", "not 'HL.wav'"},
        {"44100 2 2 0\n0 0 0\n0 0\n", "more delays"},
        {"44100 2 2 0\n0 0\n0 -1\n", "delays"},
        {"44100 2 2 0\n0 0\n0 0\n", "no filters"},
        {"+none.wav\n0\n0.0\n0.0\n", "no such file: none.wav"},
        {"+HL.wav\n0\n0.0\n", "four lines"},
        {"+HL.wav\n2\n0.0\n0.0\n", "no channel 2"},
        {"+HL.wav\n0\n2.0\n0.0\n", ":6: input: channel 2.0 does not exist"},
        {"+HL.wav\n0\n-0.0\n0.0\n", "ambiguous"},
        {"+HL.wav\n0\n0.0\n0,5\n", "output: '0,5'"},
        {"missing.cfg\n", "no such file"},
        {"", "empty"},
    };
    for (const auto &w : wrong) {
        const std::string t = w.text[0] == '+' ? head + (w.text + 1) : w.text;
        err.clear();
        CHECK(!load(make_text("wrong.cfg", t), 44100, 2, m, err));
        if (err.find(w.says) == std::string::npos) {
            printf("FAIL: '%s' should say '%s'\n", err.c_str(), w.says);
            fails++;
        }
    }
    fs::remove(dir / "wrong.cfg");
    make_wav("at48.wav", 48000, 1, 3, 32, {1});
    const std::string rate = make_text("rate.cfg", "44100 1 1 0\n0\n0\nat48.wav\n0\n0.0\n0.0\n");
    CHECK(!load(rate, 44100, 1, m, err) && err.find("48000") != std::string::npos);
    fs::remove(dir / "rate.cfg");

    /* Choice by rate and channels: lists, folders and plain WAV files. */
    const std::string list = make_text("list.cfg", "at48.wav\ncross.cfg\nmix.cfg\nHL.wav\n");
    CHECK(load(list, 44100, 2, m, err) && m.cells.size() == 4);      /* cross, the first */
    CHECK(load(list, 48000, 1, m, err) && m.cells.size() == 1);
    CHECK(load(list, 96000, 2, m, err) && m.rate_hz == 44100 && m.cells.size() == 4);    /* to resample */
    CHECK(!load(list, 44100, 4, m, err) && err.find("no filter for 4 input") != std::string::npos);
    CHECK(load((dir / "HL.wav").string(), 44100, 2, m, err) && *cell(m, 1, 1) == wave({2, 4}));
    CHECK(load(dir.string(), 44100, 2, m, err) && m.cells.size() == 4);
    make_text("other.cfg", head + "HL.wav\n0\n0.0\n0.0\n");
    CHECK(!load(dir.string(), 44100, 2, m, err) && err.find("both") != std::string::npos);
    CHECK(load((dir / "other.cfg").string(), 44100, 2, m, err) && m.notes.size() == 1);
}

/* Which set is taken when none is for the rate of the music. */
static void test_choice()
{
    fs::create_directory(dir / "sets");
    const std::string sets = (dir / "sets").string(), two = " 2 2 0\n0 0\n0 0\none.wav\n0\n0.0\n0.0\n";
    make_wav("sets/one.wav", 48000, 1, 3, 32, {1});
    for (int rate : {96000, 44100, 48000})
        make_text("sets/two" + std::to_string(rate) + ".cfg", std::to_string(rate) + two);
    make_text("sets/one192000.cfg", "192000 1 1 0\n0\n0\none.wav\n0\n0.0\n0.0\n");
    filter_cfg c;
    std::string err;
    const auto rate = [&](const std::string &path, int want, int inputs) {
        return cfg_find(path, want, inputs, c, err) ? c.rate_hz : 0;
    };
    const auto says = [&](const char *what) { return err.find(what) != std::string::npos; };
    CHECK(rate(sets, 44100, 2) == 44100 && rate(sets, 48000, 2) == 48000);       /* its own */
    CHECK(rate(sets, 44101, 2) == 48000 && rate(sets, 88200, 2) == 96000);       /* the lowest above */
    CHECK(rate(sets, 8000, 2) == 44100 && rate(sets, 48000, 1) == 192000);
    CHECK(rate(sets, 192000, 2) == 96000 && rate(sets, 705600, 2) == 96000);     /* the highest below */
    CHECK(rate(sets, 384000, 1) == 192000);
    CHECK(rate(sets, 48000, 3) == 0 && says("no filter for 3 input channels (there is: 192000 Hz with 1"));

    /* Two for the rate that is taken: an error in a folder, where there is
     * no order, but not for the other rates; in a list the first wins. */
    make_text("sets/again96000.cfg", "96000" + two);
    CHECK(rate(sets, 96000, 2) == 0 && says("both again96000.cfg and two96000.cfg are for 96000 Hz"));
    CHECK(rate(sets, 88200, 2) == 0 && says("both again96000.cfg and two96000.cfg are for 96000 Hz"));
    CHECK(rate(sets, 192000, 2) == 0 && says("name one of them"));
    CHECK(rate(sets, 48000, 2) == 48000 && rate(sets, 22050, 2) == 44100);
    const std::string list = make_text("sets/list.cfg", "two96000.cfg\nagain96000.cfg\ntwo44100.cfg\n");
    CHECK(rate(list, 88200, 2) == 96000 && fs::path(c.name).filename() == "two96000.cfg");
    CHECK(rate(list, 44100, 2) == 44100 && rate(list, 48000, 2) == 96000 && rate(list, 8000, 2) == 44100);
    CHECK(rate(list, 44100, 1) == 0 && says("no filter for 1 input channels"));
}

static const double PI = 3.14159265358979323846;

static double db(double x) { return 20.0 * std::log10(x); }

/* What a filter does at one frequency, by the definition: the sum of its
 * samples, each turned by its delay. `early` samples are taken off the
 * delay of all. */
static std::complex<double> response(const wave &h, int rate, double hz, double early = 0.0)
{
    const std::complex<double> turn = std::polar(1.0, -2.0 * PI * hz / rate);
    std::complex<double> sum = 0.0;
    for (size_t k = h.size(); k-- > 0;) sum = sum * turn + h[k];
    return sum * std::polar(1.0, 2.0 * PI * hz / rate * early);
}

static filter_matrix one_filter(int rate, const wave &h)
{
    filter_matrix m;
    m.rate_hz = rate;
    m.inputs = m.outputs = 1;
    m.cells = {{0, 0, h}};
    return m;
}

/* A few samples and nothing else, so that the response is known exactly at
 * every frequency: it does not depend on the rate they are written at. */
static const struct {
    int at;
    double gain;
} TAPS[] = {{0, 0.9}, {7, -0.35}, {23, 0.2}, {58, 0.12}, {131, -0.07}};

static wave taps()
{
    wave h(132, 0.0);
    for (const auto &t : TAPS) h[(size_t)t.at] = t.gain;
    return h;
}

static std::complex<double> taps_response(int rate, double hz)
{
    std::complex<double> sum = 0.0;
    for (const auto &t : TAPS) sum += t.gain * std::polar(1.0, -2.0 * PI * hz * t.at / rate);
    return sum;
}

/* As the correction of a speaker is at the top of its range: one sample, at
 * -6 dB here, with a boost of the bass added to it. */
static wave corrected(int rate, size_t at)
{
    wave h(4096, 0.0);
    const double w = 2.0 * PI * 60.0 / rate;
    for (size_t k = 0; at + k < h.size(); k++)
        h[at + k] = 0.25 * w * std::exp(-0.25 * w * (double)k) * std::sin(w * (double)k);
    h[at] = 0.5;
    return h;
}

/* A linear-phase low-pass at 120 Hz, as bass management has: a sinc under a
 * Hamming window, which leaves something to measure at the top. */
static wave low_pass(int rate)
{
    wave h(2047);
    const double mid = (double)(h.size() - 1) / 2.0;
    for (size_t k = 0; k < h.size(); k++) {
        const double x = 2.0 * 120.0 / rate * ((double)k - mid);
        h[k] = 2.0 * 120.0 / rate * (x == 0.0 ? 1.0 : std::sin(PI * x) / (PI * x))
            * (0.54 - 0.46 * std::cos(PI * (double)k / mid));
    }
    return h;
}

/* The sample of a filter for rate `from` that comes to lie nearest to
 * halfway between two samples of rate `to`. */
static size_t halfway(int from, int to)
{
    size_t best = 64;
    double least = 1.0;
    for (size_t at = 64; at < 400; at++) {
        const double x = (double)at * to / from, d = std::fabs(x - std::floor(x) - 0.5);
        if (d < least - 1e-9) {
            least = d;
            best = at;
        }
    }
    return best;
}

static void test_resample()
{
    std::string err;
    filter_resampling r;

    /* Nothing to do. */
    filter_matrix same = one_filter(48000, noise(300));
    const wave before = same.cells[0].h;
    CHECK(filters_resample(same, 48000, err, &r) && same.cells[0].h == before && same.rate_hz == 48000);
    CHECK(same.notes.empty() && r.shift == 0 && r.lost == 0.0);
    CHECK(!filters_resample(same, 0, err) && same.cells[0].h == before);

    /* Against the exact response, up to 85 % of the lower Nyquist frequency.
     * Anything folded down from above would show here too. */
    const int pairs[][2] = {{48000, 44100}, {44100, 48000}, {96000, 48000}, {48000, 96000},
                            {48000, 192000}, {192000, 44100}, {44100, 47999}};
    for (const auto &p : pairs) {
        filter_matrix m = one_filter(p[0], taps());
        CHECK(filters_resample(m, p[1], err, &r) && m.rate_hz == p[1] && m.notes.size() == 1);
        const wave &h = m.cells[0].h;
        const double top = 0.85 * std::min(p[0], p[1]) / 2.0;
        double level = 0.0, phase = 0.0, delay = 0.0, dc = 0.0;
        for (int i = 0; i <= 3000; i++) {
            const double f = 20.0 + (top - 20.0) * i / 3000.0;
            const auto want = taps_response(p[0], f), got = response(h, p[1], f, (double)r.shift);
            const double turn = std::fabs(std::arg(got * std::conj(want)));
            level = std::max(level, std::fabs(db(std::abs(got) / std::abs(want))));
            phase = std::max(phase, turn * 180.0 / PI);
            delay = std::max(delay, turn / (2.0 * PI * f));
        }
        for (double v : h) dc += v;
        dc = std::fabs(dc / taps_response(p[0], 0.0).real() - 1.0);
        printf("%6d to %6d Hz: up to %5.0f Hz within %.1e dB, %.1e degrees, %.1e ns; DC gain within "
               "%.1e; %.1f dB cut off; %zu samples (%.2f ms) later\n", p[0], p[1], top, level, phase,
               delay * 1e9, dc, 10.0 * std::log10(r.lost), r.shift, 1e3 * (double)r.shift / p[1]);
        CHECK(level < 1e-5 && phase < 1e-4 && delay < 1e-10 && dc < 1e-7 && r.lost < 1e-14);
        CHECK(h.size() == (taps().size() * (size_t)p[1] + (size_t)p[0] - 1) / (size_t)p[0] + 2 * r.shift);
    }

    /* Above the range where the response is kept a filter goes on as it is
     * at the top of that range, whether the rate goes up or down. The delay
     * cannot be exact there, because a sine at the new Nyquist frequency can
     * only be a whole number of samples late: the sample of these filters is
     * where that matters most. */
    const int above[][2] = {{44100, 48000}, {48000, 96000}, {48000, 192000},
                            {96000, 48000}, {48000, 44100}, {192000, 44100}};
    for (const auto &p : above) {
        const double from = 20000.0 / 22050.0 * std::min(p[0], p[1]) / 2.0, held = db(0.5);
        const size_t at = halfway(p[0], p[1]);
        filter_matrix m = one_filter(p[0], corrected(p[0], at));
        CHECK(filters_resample(m, p[1], err, &r));
        CHECK(m.notes[0].find("are for " + std::to_string(p[0]) + " Hz and were resampled to "
                              + std::to_string(p[1]) + " Hz: everything is ") != std::string::npos);
        CHECK(m.notes[0].find("later, and above " + std::to_string((int)std::lround(from))
                              + " Hz each filter continues at the level it has just below")
              != std::string::npos);
        double level = 0.0, delay = 0.0;
        for (int i = 0; i <= 2000; i++) {
            const double f = from + (p[1] / 2.0 - from) * i / 2000.0;
            const auto got = response(m.cells[0].h, p[1], f, (double)r.shift);
            const auto turn = got * std::polar(1.0, 2.0 * PI * f * (double)at / p[0]);
            level = std::max(level, std::fabs(db(std::abs(got)) - held));
            delay = std::max(delay, std::fabs(std::arg(turn)) / (2.0 * PI * f));
        }
        printf("%6d to %6d Hz: a filter at %.2f dB at the top is within %.3f dB of that from %.0f to "
               "%d Hz, and a sine there within %.1f us of its delay; %.1f dB cut off; %zu samples later\n",
               p[0], p[1], held, level, from, p[1] / 2, delay * 1e6, 10.0 * std::log10(r.lost), r.shift);
        CHECK(level < 0.12 && delay < 0.5005 / p[1] && r.lost < 1e-14);

        const wave closed = low_pass(p[0]);
        m = one_filter(p[0], closed);
        CHECK(filters_resample(m, p[1], err, &r));
        double below = 0.0, over = 0.0;
        for (int i = 0; i <= 2000; i++) {
            const double f = from + (p[1] / 2.0 - from) * i / 2000.0;
            over = std::max(over, std::abs(response(m.cells[0].h, p[1], f)));
            below = std::max(below, std::abs(response(closed, p[0], from * (0.9 + 0.1 * i / 2000.0))));
        }
        printf("%6d to %6d Hz: a low-pass that is at most %.1f dB in the top of that range is at most "
               "%.1f dB above it; %.1f dB cut off\n", p[0], p[1], db(below), db(over),
               10.0 * std::log10(r.lost));
        CHECK(over < below * 1.01 && over < 1e-4 && r.lost < 1e-14);
    }

    /* One sample stays one sample, and a copy a copy. */
    {
        filter_matrix m;
        m.rate_hz = 48000;
        m.inputs = 3;
        m.outputs = 3;
        wave late(101, 0.0), quiet(12, 0.0);
        late[100] = 1.0;
        quiet[11] = -0.5;
        m.cells = {{0, 0, late}, {1, 1, quiet}, {2, 1, {1.0}}};
        filter_matrix n = m;
        CHECK(filters_resample(m, 44100, err, &r) && r.shift == 0 && r.lost == 0.0);
        CHECK(m.notes.size() == 1 && m.notes[0].find("converted to 44100 Hz") != std::string::npos);
        CHECK(m.cells[0].h.size() == 93 && m.cells[0].h[92] == 1.0 && filters_is_copy(m, 0));
        CHECK(m.cells[1].h.size() == 11 && m.cells[1].h[10] == -0.5 && m.cells[2].h == wave({1.0}));

        /* Beside a filter that is transformed they are as much later. */
        n.cells.push_back({2, 2, taps()});
        CHECK(filters_resample(n, 44100, err, &r) && r.shift > 0);
        CHECK(n.notes[0].find("one sample stays one") != std::string::npos);
        size_t others = 0;
        for (double v : n.cells[0].h) others += v != 0.0;
        CHECK(others == 1 && n.cells[0].h.size() == 93 + r.shift && n.cells[0].h.back() == 1.0);
        CHECK(filters_is_copy(n, 0) && !filters_is_copy(n, 1) && !filters_is_copy(n, 2));
        CHECK(n.cells[1].h.size() == 11 + r.shift && n.cells[1].h.back() == -0.5);
        CHECK(n.cells[2].h.size() == 1 + r.shift && n.cells[2].h.back() == 1.0);
        printf(" 48000 to  44100 Hz: one sample at 100 is one sample at 92, a copy still, and %zu later "
               "beside a filter of several\n", r.shift);
    }

    /* There and back, with a filter that has something in every sample. */
    {
        wave h = noise(2000);
        for (size_t k = 0; k < h.size(); k++) h[k] *= std::exp(-(double)k / 300.0);
        filter_matrix m = one_filter(48000, h);
        filter_resampling back;
        CHECK(filters_resample(m, 96000, err, &r) && filters_resample(m, 48000, err, &back));
        CHECK(m.notes.size() == 2);
        const double early = (double)r.shift / 2.0 + (double)back.shift;
        double worst = 0.0, power = 0.0;
        for (int i = 0; i <= 3000; i++) {
            const double f = 20.0 + (20400.0 - 20.0) * i / 3000.0;
            const auto want = response(h, 48000, f);
            worst = std::max(worst, std::abs(response(m.cells[0].h, 48000, f, early) - want));
            power += std::norm(want) / 3001.0;
        }
        printf(" 48000 to  96000 Hz and back: up to 20400 Hz the response differs by at most %.0f dB of "
               "the filter's level; %zu samples became %zu, %.2f ms later\n",
               db(worst / std::sqrt(power)), h.size(), m.cells[0].h.size(), early / 48.0);
        CHECK(worst < 1e-7 * std::sqrt(power));
    }

    /* What headroom it costs: the worst case of filters_gain() grows when
     * the one sample of a filter comes to lie between two of the new rate,
     * because it is then spread over several. Sample 37, and then the least
     * and the most over 16 places for it. */
    const int costs[][2] = {{48000, 44100}, {44100, 48000}, {96000, 48000}, {48000, 96000}};
    for (const auto &p : costs) {
        filter_gain was = {0.0, 0.0}, is = was;
        double least = 1e9, most = 0.0;
        for (size_t at = 32; at < 48; at++) {
            filter_matrix m = one_filter(p[0], corrected(p[0], at));
            const filter_gain old = filters_gain(m)[0];
            CHECK(filters_resample(m, p[1], err));
            const filter_gain now = filters_gain(m)[0];
            least = std::min(least, db(now.any / old.any));
            most = std::max(most, db(now.any / old.any));
            CHECK(std::fabs(db(now.sine / old.sine)) < 0.1);
            if (at == 37) was = old, is = now;
        }
        printf("%6d to %6d Hz: loudest sine %+.2f dB and worst case %+.2f dB, from %+.2f and %+.2f dB; "
               "the worst case grows by %.2f to %.2f dB with the place of the sample\n", p[0], p[1],
               db(is.sine), db(is.any), db(was.sine), db(was.any), least, most);
    }
}

static void test_gain()
{
    filter_matrix m;
    m.rate_hz = 48000;
    m.inputs = 2;
    m.outputs = 3;
    m.cells = {{0, 0, {0.5, -0.5}}, {1, 0, {1.0}}, {0, 1, {0, 0, 1.0}}};
    const auto g = filters_gain(m);
    CHECK(std::fabs(g[0].any - 2.0) < 1e-12 && std::fabs(g[0].sine - 2.0) < 1e-12);
    CHECK(filters_safe_level(m) == 0.5);
    CHECK(!filters_is_copy(m, 0) && filters_is_copy(m, 1) && filters_is_copy(m, 2));
    filters_scale(m, 0.5);
    CHECK(!filters_is_copy(m, 1) && m.cells[2].h[2] == 0.5);
    m.cells = {{0, 0, {0.25}}};
    CHECK(filters_safe_level(m) == 1.0);      /* never turned up */
}

static void test_samples()
{
    /* Dither: no bias, and the noise TPDF should have (with the rounding,
     * half an LSB RMS). */
    const wave v(200000, 100.3 / 8388608.0);
    std::vector<int32_t> out(v.size());
    quantizer q(1, true);
    q.run(v.data(), v.size(), out.data(), 1);
    double mean = 0.0, sq = 0.0;
    for (int32_t x : out) mean += x;
    mean /= (double)out.size();
    for (int32_t x : out) sq += (x - mean) * (x - mean);
    CHECK(std::fabs(mean - 100.3) < 0.01);
    CHECK(std::fabs(std::sqrt(sq / (double)out.size()) - 0.5) < 0.01);

    quantizer hard(1, false);
    const double loud[3] = {1.0, -1.0, -1.5};
    hard.run(loud, 3, out.data(), 1);
    CHECK(out[0] == 8388607 && out[1] == -8388608 && out[2] == -8388608 && hard.clipped() == 2);

    wave dop(256);
    for (size_t f = 0; f < 128; f++)
        for (size_t c = 0; c < 2; c++) {
            const uint32_t w = (f % 2 ? 0xFA0000u : 0x050000u) | (rng() & 0xFFFFu);
            dop[f * 2 + c] = (int32_t)(w << 8) / 2147483648.0;
        }
    CHECK(is_dop(dop.data(), 128, 2));
    dop[40] = 0.0;
    CHECK(!is_dop(dop.data(), 128, 2));
    CHECK(!is_dop(wave(256, 0.0).data(), 128, 2));
}

static int convolve(const std::string &args)
{
    const int r = system(("'" + tool + "' " + args + " > '" + (dir / "log").string() + "' 2>&1").c_str());
    return r == -1 ? -1 : WEXITSTATUS(r);
}

static bool log_has(const char *s)
{
    std::ifstream f(dir / "log");
    return std::string(std::istreambuf_iterator<char>(f), {}).find(s) != std::string::npos;
}

static void test_tool()
{
    /* 24-bit noise at full scale through a delayed unit impulse on one
     * channel and an inverted one on the other. */
    wave v(2 * 50001);
    for (double &x : v) x = (double)((int32_t)(rng() & 0xFFFFFF) - 8388608) / 8388608.0;
    const std::string in = make_wav("in.wav", 48000, 2, 1, 24, v, 3), out = (dir / "out.wav").string();
    make_wav("unit.wav", 48000, 1, 3, 32, {0, 0, 1, 0});
    const std::string cfg = make_text("unit.cfg",
        "48000 2 2 0\n0 0\n0 1\nunit.wav\n0\n0.0\n0.0\nunit.wav\n0\n1.0\n1.0\n");
    const std::string files = "'" + in + "' '" + out + "'";
    wav_info i;
    for (const char *block : {"", "--block 64 "}) {
        CHECK(convolve("--filter '" + cfg + "' " + block + files) == 0);
        const wave r = read_all(out, i);
        CHECK(i.frames == 50001 + 50 && i.mask == 3 && i.bits == 24);
        size_t wrong = 0;
        for (size_t f = 0; f < i.frames; f++) {
            wrong += r[f * 2] != (f >= 2 && f - 2 < 50001 ? v[(f - 2) * 2] : 0.0);
            wrong += r[f * 2 + 1] != (f >= 50 ? v[(f - 50) * 2 + 1] : 0.0);
        }
        printf("unit impulse, 24-bit noise: %zu of %zu samples differ\n", wrong, r.size());
        CHECK(wrong == 0);
    }

    /* A filter that can clip: automatic headroom prevents it, 0 dB counts. */
    make_wav("loud.wav", 48000, 2, 3, 32, {1, 1, -1, 1, 1, -1});
    const std::string loud = "--filter '" + (dir / "loud.wav").string() + "' ";
    CHECK(convolve(loud + files) == 0 && log_has("-9.5 dB for headroom") && !log_has("clipped"));
    CHECK(convolve(loud + "--headroom 0 " + files) == 0 && log_has("clipped"));
    CHECK(convolve(loud + "--check") == 0);
    CHECK(convolve(loud + "'" + in + "' '" + in + "'") == 1 && log_has("same file"));
    fs::remove(out);
    CHECK(convolve("--filter '" + (dir / "at48.wav").string() + "' " + files) == 1 && !fs::exists(out));
    CHECK(log_has("no filter for 2 input channels"));

    wave dop(400);
    for (size_t k = 0; k < dop.size(); k++)
        dop[k] = (int32_t)((k / 2 % 2 ? 0xFA6969u : 0x056969u) << 8) / 2147483648.0;
    make_wav("in.wav", 48000, 2, 1, 24, dop);
    CHECK(convolve("--filter '" + cfg + "' " + files) == 1 && log_has("DoP") && !fs::exists(out));
}

/* Music at a rate that no filter is for. */
static void test_tool_rates()
{
    /* Copies stay copies: 2 and 50 samples at 48 kHz are 2 and 46 at 44.1. */
    wave v(2 * 5001);
    for (double &x : v) x = (double)((int32_t)(rng() & 0xFFFFFF) - 8388608) / 8388608.0;
    const std::string out = (dir / "out.wav").string();
    std::string files = "'" + make_wav("in44.wav", 44100, 2, 1, 24, v, 3) + "' '" + out + "'";
    wav_info i;
    CHECK(convolve("--filter '" + (dir / "unit.cfg").string() + "' " + files) == 0);
    CHECK(log_has("note: the filters are for 48000 Hz: their delays were converted to 44100 Hz"));
    wave r = read_all(out, i);
    CHECK(i.rate_hz == 44100 && i.frames == 5001 + 46 && i.mask == 3);
    size_t wrong = 0;
    for (size_t f = 0; f < i.frames; f++) {
        wrong += r[f * 2] != (f >= 2 && f - 2 < 5001 ? v[(f - 2) * 2] : 0.0);
        wrong += r[f * 2 + 1] != (f >= 46 ? v[(f - 46) * 2 + 1] : 0.0);
    }
    printf("unit impulses for 48000 Hz, 24-bit noise at 44100 Hz: %zu of %zu samples differ\n", wrong,
           r.size());
    CHECK(wrong == 0);

    /* Several samples: one sample of music brings out the filter as
     * filters_resample() makes it, but for the rounding and its dither. */
    const std::string filter = make_wav("taps.wav", 48000, 1, 3, 64, taps());
    wave click(3000, 0.0);
    click[0] = 0.5;
    files = "'" + make_wav("in96.wav", 96000, 1, 1, 24, click) + "' '" + out + "'";
    CHECK(convolve("--filter '" + filter + "' " + files) == 0);
    CHECK(log_has("note: the filters are for 48000 Hz and were resampled to 96000 Hz: everything is 2.06 ms "
                  "(198 samples) later, and above 21769 Hz"));
    filter_matrix m;
    std::string err;
    CHECK(load(filter, 96000, 1, m, err) && m.rate_hz == 48000 && filters_resample(m, 96000, err));
    const double level = filters_safe_level(m);
    r = read_all(out, i);
    CHECK(i.rate_hz == 96000 && i.frames == 3000 + m.length() - 1);
    double worst = 0.0;
    for (size_t f = 0; f < r.size(); f++)
        worst = std::max(worst, std::fabs(r[f] - (f < m.length() ? 0.5 * level * m.cells[0].h[f] : 0.0)));
    printf("a filter for 48000 Hz on music at 96000 Hz: within %.2f steps of 24 bits of the resampled "
           "filter\n", worst * 8388608.0);
    CHECK(worst * 8388608.0 < 1.51);
}

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    tool = fs::absolute(argv[1]).string();
    std::string name = (fs::temp_directory_path() / "convolver-test-XXXXXX").string();
    if (!mkdtemp(name.data())) return 2;
    dir = name;
    test_engine();
    test_wav();
    test_cfg();
    test_choice();
    test_resample();
    test_gain();
    test_samples();
    test_tool();
    test_tool_rates();
    fs::remove_all(dir);
    printf(fails ? "convolver-test: %d FAILED\n" : "convolver-test: ALL PASS\n", fails);
    return fails != 0;
}
