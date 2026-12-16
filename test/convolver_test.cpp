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

using signal = std::vector<double>;

static signal noise(size_t n, double amp = 1.0)
{
    std::uniform_real_distribution<double> d(-amp, amp);
    signal v(n);
    for (double &x : v) x = d(rng);
    return v;
}

/* Through the engine, in blocks. */
static std::vector<signal> run(convolver &c, const std::vector<signal> &in, int outputs, size_t n)
{
    const size_t b = c.block();
    std::vector<signal> padded = in, out((size_t)outputs, signal((n + b - 1) / b * b));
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
static std::vector<signal> direct(const filter_matrix &m, const std::vector<signal> &in, size_t n)
{
    std::vector<signal> out((size_t)m.outputs, signal(n));
    for (const auto &c : m.cells)
        for (size_t k = 0; k < c.h.size(); k++)
            for (size_t i = 0; i < in[0].size() && i + k < n; i++)
                out[(size_t)c.out][i + k] += c.h[k] * in[(size_t)c.in][i];
    return out;
}

static double worst(const std::vector<signal> &a, const std::vector<signal> &b)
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
            signal late(len + 700, 0.0);
            late.back() = 0.5;
            m.cells.push_back({2, 1, late});
            const std::vector<signal> in = {noise(2500), noise(2500), noise(2500)};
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
    const std::vector<signal> in = {noise(70000)};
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
                            const signal &v, uint32_t mask = 0, const char *extra = "")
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

static signal read_all(const std::string &path, wav_info &info)
{
    wav_reader r;
    std::string err;
    if (!r.open(path, err)) {
        printf("%s\n", err.c_str());
        info = {};
        return {};
    }
    info = r.info();
    signal v(info.frames * (size_t)info.channels);
    CHECK(r.read(v.data(), info.frames + 5) == info.frames);
    return v;
}

static void test_wav()
{
    const signal v = {0.0, 0.5, -1.0, 0.25, -0.125, 0.75};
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
    const signal r = read_all(path, i);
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

static const signal *cell(const filter_matrix &m, int in, int out)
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
    CHECK(m.cells.size() == 4 && *cell(m, 0, 0) == signal({1, 3}) && *cell(m, 0, 1) == signal({2, 4})
          && *cell(m, 1, 0) == signal({5, 7}) && *cell(m, 1, 1) == signal({6, 8}));

    /* Weights on both sides, several channels, inversion, delays, and paths
     * that add up. 1 ms is 44.1 samples. */
    const std::string mix = make_text("mix.cfg",
        "44100 3 2 33f\n0 0 0\n0 0\n");
    CHECK(!load(mix, 44100, 3, m, err) && err.find("mask") != std::string::npos);
    make_text("mix.cfg", "44100 3 2 3\n0 1 0\n0 2\nHL.wav\n0\n0.5 -1.0 2.25\n0.0 -1.5\n"
                         "HL.wav\n0\n0.5\n0.0\n");
    CHECK(load(mix, 44100, 3, m, err));
    CHECK(m.mask == 3 && *cell(m, 0, 0) == signal({1, 3}));
    const signal *h = cell(m, 1, 1);           /* -1 * -0.5, 3 ms late */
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
    CHECK(!load(list, 96000, 2, m, err) && err.find("96000") != std::string::npos);
    CHECK(load((dir / "HL.wav").string(), 44100, 2, m, err) && *cell(m, 1, 1) == signal({2, 4}));
    CHECK(load(dir.string(), 44100, 2, m, err) && m.cells.size() == 4);
    make_text("other.cfg", head + "HL.wav\n0\n0.0\n0.0\n");
    CHECK(!load(dir.string(), 44100, 2, m, err) && err.find("both") != std::string::npos);
    CHECK(load((dir / "other.cfg").string(), 44100, 2, m, err) && m.notes.size() == 1);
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
    const signal v(200000, 100.3 / 8388608.0);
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

    signal dop(256);
    for (size_t f = 0; f < 128; f++)
        for (size_t c = 0; c < 2; c++) {
            const uint32_t w = (f % 2 ? 0xFA0000u : 0x050000u) | (rng() & 0xFFFFu);
            dop[f * 2 + c] = (int32_t)(w << 8) / 2147483648.0;
        }
    CHECK(is_dop(dop.data(), 128, 2));
    dop[40] = 0.0;
    CHECK(!is_dop(dop.data(), 128, 2));
    CHECK(!is_dop(signal(256, 0.0).data(), 128, 2));
}

static int convolve(const std::string &args)
{
    const int r = system(("'" + tool + "' " + args + " > '" + (dir / "log").string() + "' 2>&1").c_str());
    return r == -1 ? -1 : WEXITSTATUS(r);
}

static void test_tool()
{
    /* 24-bit noise at full scale through a delayed unit impulse on one
     * channel and an inverted one on the other. */
    signal v(2 * 50001);
    for (double &x : v) x = (double)((int32_t)(rng() & 0xFFFFFF) - 8388608) / 8388608.0;
    const std::string in = make_wav("in.wav", 48000, 2, 1, 24, v, 3), out = (dir / "out.wav").string();
    make_wav("unit.wav", 48000, 1, 3, 32, {0, 0, 1, 0});
    const std::string cfg = make_text("unit.cfg",
        "48000 2 2 0\n0 0\n0 1\nunit.wav\n0\n0.0\n0.0\nunit.wav\n0\n1.0\n1.0\n");
    const std::string files = "'" + in + "' '" + out + "'";
    wav_info i;
    for (const char *block : {"", "--block 64 "}) {
        CHECK(convolve("--filter '" + cfg + "' " + block + files) == 0);
        const signal r = read_all(out, i);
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
    const auto log_has = [](const char *s) {
        std::ifstream f(dir / "log");
        return std::string(std::istreambuf_iterator<char>(f), {}).find(s) != std::string::npos;
    };
    CHECK(convolve(loud + files) == 0 && log_has("-9.5 dB for headroom") && !log_has("clipped"));
    CHECK(convolve(loud + "--headroom 0 " + files) == 0 && log_has("clipped"));
    CHECK(convolve(loud + "--check") == 0);
    CHECK(convolve(loud + "'" + in + "' '" + in + "'") == 1 && log_has("same file"));
    fs::remove(out);
    CHECK(convolve("--filter '" + (dir / "HL.wav").string() + "' " + files) == 1 && !fs::exists(out));

    signal dop(400);
    for (size_t k = 0; k < dop.size(); k++)
        dop[k] = (int32_t)((k / 2 % 2 ? 0xFA6969u : 0x056969u) << 8) / 2147483648.0;
    make_wav("in.wav", 48000, 2, 1, 24, dop);
    CHECK(convolve("--filter '" + cfg + "' " + files) == 1 && log_has("DoP") && !fs::exists(out));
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
    test_gain();
    test_samples();
    test_tool();
    fs::remove_all(dir);
    printf(fails ? "convolver-test: %d FAILED\n" : "convolver-test: ALL PASS\n", fails);
    return fails != 0;
}
