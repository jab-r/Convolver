/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
/* headphones-test: the Open Audio Renderer as this library hands it on.
 * Which ear hears which speaker, that it is a fixed set of filters (the same
 * whenever a sound comes, and the sum for two sounds at once), how long a
 * sound goes on, and the sample rates. Without the renderer: that it says so. */

#include "headphones.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

static int fails;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
            fails++; \
        } \
    } while (0)

static std::mt19937 rng(1);

using wave = std::vector<float>;

static bool refused(const std::string &filters, const std::vector<std::string> &speakers, const char *says)
{
    std::string err;
    const bool ok = !headphones_make(filters, speakers, 48000, err) && err.find(says) != std::string::npos;
    if (!ok) printf("got '%s', not '%s'\n", err.c_str(), says);
    return ok;
}

/* `in` through the renderer in its blocks; `n` frames of each ear. */
static std::vector<wave> run(headphones &h, const std::vector<wave> &in, size_t n)
{
    const size_t b = h.block(), all = (n + b - 1) / b * b;
    std::vector<wave> padded = in, out(2);
    for (auto &s : padded) s.resize(all, 0.0f);
    wave ears(2 * b);
    for (size_t at = 0; at < all; at += b) {
        std::vector<const float *> p;
        for (auto &s : padded) p.push_back(s.data() + at);
        if (!h.render(p.data(), ears.data())) {
            printf("the renderer failed\n");
            fails++;
            break;
        }
        out[0].insert(out[0].end(), ears.begin(), ears.begin() + (ptrdiff_t)b);
        out[1].insert(out[1].end(), ears.begin() + (ptrdiff_t)b, ears.end());
    }
    for (auto &s : out) s.resize(n, 0.0f);
    return out;
}

static double rms(const wave &v, size_t from, size_t to)
{
    double sq = 0.0;
    for (size_t i = from; i < to && i < v.size(); i++) sq += (double)v[i] * v[i];
    return std::sqrt(sq / (double)std::max<size_t>(to - from, 1));
}

static double peak(const std::vector<wave> &v)
{
    double p = 0.0;
    for (const auto &s : v)
        for (float x : s) p = std::max(p, (double)std::fabs(x));
    return p;
}

static double db(double ratio) { return 20.0 * std::log10(std::max(ratio, 1e-12)); }

/* A burst of noise from each speaker in turn, `slot` frames apart: for each,
 * how much louder the left ear hears it than the right, in dB; printed. True
 * if every left speaker is louder on the left by 1 dB, its partner on the
 * right by as much within 0.5 dB, and those in the middle are the same in
 * both ears within 0.1 dB. */
static bool sides(const std::string &filters, const std::vector<std::string> &speakers)
{
    const size_t slot = 24000, len = 4800;
    std::string err;
    const auto h = headphones_make(filters, speakers, 48000, err);
    if (!h) {
        printf("%s\n", err.c_str());
        return false;
    }
    std::uniform_real_distribution<float> d(-0.1f, 0.1f);
    wave burst(len);
    for (float &x : burst) x = d(rng);
    std::vector<wave> in(speakers.size(), wave(slot * speakers.size(), 0.0f));
    for (size_t k = 0; k < speakers.size(); k++) std::copy(burst.begin(), burst.end(), in[k].begin() + (ptrdiff_t)(k * slot));
    const auto out = run(*h, in, slot * speakers.size());

    bool ok = true;
    std::vector<double> left(speakers.size());
    printf("%zu speakers, %s, left ear over right in dB:", speakers.size(), filters.c_str());
    for (size_t k = 0; k < speakers.size(); k++) {
        left[k] = db(rms(out[0], k * slot, (k + 1) * slot) / std::max(rms(out[1], k * slot, (k + 1) * slot), 1e-12));
        printf(" %s %+.2f", speakers[k].c_str(), left[k]);
    }
    printf("\n");
    for (size_t k = 0; k < speakers.size(); k++) {
        const std::string &s = speakers[k];
        bool here = true;
        if (s[0] == 'L' && s != "LFE") {
            const size_t other = (size_t)(std::find(speakers.begin(), speakers.end(), "R" + s.substr(1))
                                          - speakers.begin());
            here = left[k] >= 1.0 && other < speakers.size() && std::fabs(left[k] + left[other]) <= 0.5;
        } else if (s[0] != 'R') {
            here = std::fabs(left[k]) <= 0.1;
        }
        if (!here) printf("%s is not where it should be\n", s.c_str());
        ok = ok && here;
    }
    return ok;
}

/* The most that two sounds differ, the second `shift` frames later, as a
 * share of the first one's peak. */
static double apart(const std::vector<wave> &a, const std::vector<wave> &b, size_t shift)
{
    double most = 0.0;
    for (size_t e = 0; e < 2; e++)
        for (size_t i = 0; i + shift < b[e].size() && i < a[e].size(); i++)
            most = std::max(most, (double)std::fabs(a[e][i] - b[e][i + shift]));
    return most / std::max(peak(a), 1e-30);
}

int main()
{
    const std::vector<std::string> s714 = {"L", "R", "C", "LFE", "Lrs", "Rrs", "Lss", "Rss", "Ltf", "Rtf", "Ltr", "Rtr"};
    std::string err;

    if (!headphones_built()) {
        CHECK(!headphones_make("ambient", s714, 48000, err) && err.find("built without") != std::string::npos);
        printf("built without the Open Audio Renderer: it says so\n");
        printf(fails ? "headphones-test: %d FAILED\n" : "headphones-test: ALL PASS\n", fails);
        return fails != 0;
    }

    CHECK(refused("loud", s714, "direct, ambient or reverberant"));
    CHECK(refused("direct", {"L", "R", "Cs"}, "no place for the speaker Cs"));
    CHECK(refused("direct", {"L", "L"}, "no place for"));
    CHECK(refused("direct", {}, "no speakers"));

    /* Where the speakers are heard. 7.1.4 as a WAV file has it; then all
     * sixteen of 9.1.6, and the one pair of surrounds of 5.1. */
    CHECK(sides("direct", s714));
    CHECK(sides("ambient", {"L", "R", "C", "LFE", "Lss", "Rss", "Lrs", "Rrs", "Lw", "Rw", "Ltf", "Rtf", "Ltm",
                            "Rtm", "Ltr", "Rtr"}));
    CHECK(sides("direct", {"L", "R", "C", "LFE", "Lss", "Rss"}));

    /* A fixed set of filters: a click gives the same sound whenever it comes,
     * and two speakers at once give the sum of each alone. */
    for (const std::string &filters : {"direct", "ambient", "reverberant"}) {
        const auto one = headphones_make(filters, s714, 48000, err);
        const auto later = headphones_make(filters, s714, 48000, err);
        const auto other = headphones_make(filters, s714, 48000, err);
        const auto both = headphones_make(filters, s714, 48000, err);
        CHECK(one && later && other && both);
        if (!one || !later || !other || !both) continue;
        const size_t b = one->block(), t = (size_t)one->tail(), n = 100 + t + 3 * b, shift = b + 17;
        std::vector<wave> a(12, wave(n, 0.0f)), l(12, wave(n, 0.0f)), o(12, wave(n, 0.0f)), ab(12, wave(n, 0.0f));
        a[0][100] = 0.5f;                    /* L */
        l[0][100 + shift] = 0.5f;
        o[11][100] = -0.25f;                 /* Rtr */
        ab[0][100] = 0.5f;
        ab[11][100] = -0.25f;
        const auto ra = run(*one, a, n), rl = run(*later, l, n), ro = run(*other, o, n), rab = run(*both, ab, n);
        std::vector<wave> sum = ra;
        for (size_t e = 0; e < 2; e++)
            for (size_t i = 0; i < n; i++) sum[e][i] += ro[e][i];
        double after = 0.0;
        for (size_t e = 0; e < 2; e++)
            for (size_t i = 100 + t + 1; i < n; i++) after = std::max(after, (double)std::fabs(ra[e][i]));
        const double moved = apart(ra, rl, shift), added = apart(sum, rab, 0);
        printf("%s: blocks of %zu, a sound goes on for %zu samples (%.1f ms), then %.0e of full scale at most; "
               "a click %zu samples later %.0e of its peak apart, two speakers at once %.0e from their sum\n",
               filters.c_str(), b, t, t / 48.0, after, shift, moved, added);
        CHECK(peak(ra) > 0.01 && after <= 2e-7);
        CHECK(moved < 1e-4 && added < 1e-4);
        CHECK(filters == "direct" ? t > 100 && t < 1024 : t > 4096 && t < 16384);
        CHECK(one->notes().empty());
    }

    /* Other sample rates: a 1 kHz tone on the left speaker. */
    double at48[2] = {0.0, 0.0};
    for (int rate : {48000, 44100, 88200, 96000, 192000}) {
        const auto h = headphones_make("ambient", s714, rate, err);
        CHECK(h);
        if (!h) {
            printf("%d Hz: %s\n", rate, err.c_str());
            continue;
        }
        std::vector<wave> in(12, wave((size_t)rate, 0.0f));
        for (size_t i = 0; i < (size_t)rate; i++) in[0][i] = 0.1f * (float)std::sin(2.0 * M_PI * 1000.0 * (double)i / rate);
        const auto out = run(*h, in, (size_t)rate);
        const double ears[2] = {rms(out[0], (size_t)rate / 2, (size_t)rate), rms(out[1], (size_t)rate / 2, (size_t)rate)};
        if (rate == 48000) at48[0] = ears[0], at48[1] = ears[1];
        const double dl = db(ears[0] / std::max(at48[0], 1e-12)), dr = db(ears[1] / std::max(at48[1], 1e-12));
        printf("%6d Hz: blocks of %zu (%.1f ms), a sound goes on for %.1f ms, 1 kHz from the left %+.2f dB in the "
               "left ear and %+.2f dB in the right against 48000 Hz\n", rate, h->block(),
               1e3 * (double)h->block() / rate, 1e3 * (double)h->tail() / rate, dl, dr);
        CHECK(std::fabs(dl) < 0.2 && std::fabs(dr) < 0.2);
        CHECK(h->block() * 1000 / (size_t)rate <= 24);
        CHECK(h->notes().empty() == (rate <= 48000));
    }

    printf(fails ? "headphones-test: %d FAILED\n" : "headphones-test: ALL PASS\n", fails);
    return fails != 0;
}
