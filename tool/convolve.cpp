/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
/* convolve: apply a filter configuration to a WAV file, or describe it. */

#include "convolver.hpp"
#include "samples.hpp"
#include "wav.hpp"

#include <getopt.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace {

[[noreturn]] void die(const std::string &msg)
{
    fprintf(stderr, "convolve: %s\n", msg.c_str());
    exit(1);
}

void usage(FILE *f)
{
    fputs("usage: convolve --filter CFG [options] IN.wav OUT.wav\n"
          "       convolve --filter CFG --check\n"
          "Filters a WAV file and writes a 24-bit one, longer by the length of the\n"
          "filter. Channels are in the order of the WAV file.\n"
          "\n"
          "  --filter CFG     a .cfg file, a .cfg file that lists others, a folder of\n"
          "                   them, or a WAV impulse response (see docs/filters.md).\n"
          "                   The one for the file's channels and sample rate is used;\n"
          "                   without one for the rate, another is resampled\n"
          "  --headroom H     auto: turn every channel down just enough that nothing\n"
          "                   can ever clip (default). A number: turn down by that many\n"
          "                   dB and count what clips\n"
          "  --block N        block size, a power of two from 16 to 1048576 (default:\n"
          "                   the fastest)\n"
          "  --check          read every filter and describe it\n",
          f);
}

double db(double x) { return 20.0 * std::log10(x); }

/* By bit of a WAV speaker mask, with AOImmersive's names where it has one. */
std::string speaker(uint32_t mask, int channel)
{
    static const char *const NAMES[18] = {
        "L", "R", "C", "LFE", "Lrs", "Rrs", "Lw", "Rw", "Cs", "Lss", "Rss",
        "Ts", "Ltf", "Ctf", "Rtf", "Ltr", "Ctr", "Rtr",
    };
    for (int b = 0; b < 18; b++)
        if (mask >> b & 1u && channel-- == 0) return NAMES[b];
    return "-";
}

void describe(const filter_matrix &m, const std::string &name, uint32_t in_mask, uint32_t out_mask)
{
    const size_t n = m.length();
    printf("%s: %d Hz, %d in, %d out, %zu samples (%.0f ms)\n", name.c_str(), m.rate_hz, m.inputs,
           m.outputs, n, 1e3 * (double)n / m.rate_hz);
    const auto gain = filters_gain(m);
    for (int o = 0; o < m.outputs; o++) {
        printf("  out %2d %-4s from", o, speaker(out_mask, o).c_str());
        double peak = 0.0;
        size_t at = 0;
        for (const auto &c : m.cells) {
            if (c.out != o) continue;
            printf(" %d", c.in);
            if (in_mask) printf(" %s", speaker(in_mask, c.in).c_str());
            for (size_t k = 0; k < c.h.size(); k++)
                if (std::fabs(c.h[k]) > peak) peak = std::fabs(c.h[at = k]);
        }
        const filter_gain &g = gain[(size_t)o];
        if (peak == 0.0) printf(" nothing: silent\n");
        else if (filters_is_copy(m, o)) printf(": unchanged, delayed %.2f ms\n", 1e3 * (double)at / m.rate_hz);
        else printf(": peak at %.2f ms, loudest sine %+.1f dB, worst case %+.1f dB\n",
                    1e3 * (double)at / m.rate_hz, db(g.sine), db(g.any));
    }
    for (const auto &s : m.notes) printf("  note: %s\n", s.c_str());
}

int check(const std::string &filter)
{
    std::vector<filter_cfg> all;
    std::string err;
    if (!cfg_list(filter, all, err)) die(err);
    for (const auto &c : all) {
        filter_matrix m;
        if (!filters_load(c, m, err)) die(err);
        describe(m, c.name, 0, m.mask);
        printf("  --headroom auto: %+.1f dB\n", db(filters_safe_level(m)));
    }
    return 0;
}

}  // namespace

int main(int argc, char **argv)
{
    std::string filter, headroom = "auto";
    size_t block = 0;
    bool only_check = false;
    const option longopts[] = {
        {"filter", required_argument, nullptr, 'f'},
        {"headroom", required_argument, nullptr, 'H'},
        {"block", required_argument, nullptr, 'b'},
        {"check", no_argument, nullptr, 'c'},
        {"help", no_argument, nullptr, 'h'},
        {nullptr, 0, nullptr, 0},
    };
    for (int c; (c = getopt_long(argc, argv, "h", longopts, nullptr)) != -1;) {
        char *end = nullptr;
        switch (c) {
        case 'f': filter = optarg; break;
        case 'H': headroom = optarg; break;
        case 'b': {
            const long v = strtol(optarg, &end, 10);
            if (*end || v < 16 || v > 1048576 || (v & (v - 1)))
                die("--block must be a power of two from 16 to 1048576");
            block = (size_t)v;
            break;
        }
        case 'c': only_check = true; break;
        case 'h': usage(stdout); return 0;
        default: usage(stderr); return 2;
        }
    }
    if (filter.empty() || argc - optind != (only_check ? 0 : 2)) {
        usage(stderr);
        return 2;
    }
    double level = 0.0;
    if (headroom != "auto") {
        char *end = nullptr;
        const double v = strtod(headroom.c_str(), &end);
        if (end == headroom.c_str() || *end || !(v >= 0.0 && v <= 60.0))
            die("--headroom must be 'auto' or 0 to 60 dB");
        level = std::pow(10.0, -v / 20.0);
    }
    if (only_check) return check(filter);

    const std::string in_path = argv[optind], out_path = argv[optind + 1];
    std::string err;
    std::error_code ec;
    if (std::filesystem::equivalent(in_path, out_path, ec)) die("the input and the output are the same file");
    wav_reader in;
    if (!in.open(in_path, err)) die(err);
    const wav_info info = in.info();
    if (info.frames == 0) die(in_path + ": empty");
    filter_cfg cfg;
    filter_matrix m;
    /* Without filters for the rate of the music, those for another are
     * resampled; a note says so. */
    if (!cfg_find(filter, info.rate_hz, info.channels, cfg, err) || !filters_load(cfg, m, err)
        || !filters_resample(m, info.rate_hz, err))
        die(err);

    /* FF is an old way to write 7.1. Taken literally its last pair are the
     * wides, where today's files have the sides. */
    uint32_t mask = m.mask;
    if (mask == 0 && m.outputs == m.inputs) mask = info.mask;
    if (mask == 0xFF && info.mask == 0x63F) mask = info.mask;
    if (level == 0.0) level = filters_safe_level(m);
    describe(m, cfg.name, info.mask, mask);
    filters_scale(m, level);
    if (level != 1.0) printf("every channel %+.1f dB for headroom\n", db(level));

    convolver conv(m, block);
    const size_t n = conv.block(), ins = (size_t)m.inputs, outs = (size_t)m.outputs;
    std::vector<double> rows(n * ins), a(n * ins), b(n * outs);
    std::vector<int32_t> pcm(n * outs);
    std::vector<const double *> ap;
    std::vector<double *> bp;
    std::vector<quantizer> q;
    for (size_t i = 0; i < ins; i++) ap.push_back(a.data() + i * n);
    for (size_t o = 0; o < outs; o++) {
        bp.push_back(b.data() + o * n);
        /* A copy of a 24-bit channel has nothing to round. */
        const bool exact = filters_is_copy(m, (int)o) && !info.is_float && info.bits <= 24;
        q.emplace_back((uint32_t)o + 1, !exact);
    }

    wav_writer out;
    const uint64_t total = info.frames + (m.length() ? m.length() - 1 : 0);
    uint64_t read = 0;
    bool opened = false;
    const auto give_up = [&](const std::string &why) {
        if (opened) std::filesystem::remove(out_path, ec);
        die(why);
    };
    for (uint64_t done = 0; done < total;) {
        const size_t got = in.read(rows.data(), n);
        read += got;
        if (got < n && read != info.frames) give_up(in_path + ": read error");
        if (done == 0) {
            if (is_dop(rows.data(), got, info.channels))
                die(in_path + ": this is DSD (DoP); filtering would destroy it");
            if (!out.open(out_path, info.rate_hz, m.outputs, mask, total, err)) die(err);
            opened = true;
        }
        std::fill(rows.begin() + (ptrdiff_t)(got * ins), rows.end(), 0.0);
        for (size_t i = 0; i < ins; i++)
            for (size_t k = 0; k < n; k++) a[i * n + k] = rows[k * ins + i];
        conv.process(ap.data(), bp.data());
        const size_t keep = (size_t)std::min<uint64_t>(n, total - done);
        for (size_t o = 0; o < outs; o++) q[o].run(bp[o], keep, pcm.data() + o, outs);
        if (!out.write(pcm.data(), keep)) give_up(out_path + ": write error");
        done += keep;
    }
    if (!out.close()) give_up(out_path + ": write error");

    uint64_t clipped = 0;
    for (const auto &c : q) clipped += c.clipped();
    if (clipped)
        printf("%llu samples clipped; use more --headroom\n", (unsigned long long)clipped);
    return 0;
}
