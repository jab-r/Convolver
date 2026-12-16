/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
/* How much of one processor core a set of filters needs. */

#include "convolver.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

static void bench(int rate, int channels, size_t taps, bool full, size_t block)
{
    std::mt19937 rng(1);
    std::uniform_real_distribution<double> d(-1.0, 1.0);
    filter_matrix m;
    m.rate_hz = rate;
    m.inputs = m.outputs = channels;
    std::vector<double> h(taps);
    for (double &v : h) v = d(rng);
    for (int o = 0; o < channels; o++)
        for (int i = 0; i < channels; i++)
            if (full || i == o) m.cells.push_back({i, o, h});
    convolver c(m, block);
    const size_t n = c.block();
    std::vector<double> in(n * (size_t)channels), out(in.size());
    for (double &v : in) v = d(rng);
    std::vector<const double *> ip;
    std::vector<double *> op;
    for (size_t i = 0; i < (size_t)channels; i++) {
        ip.push_back(in.data() + i * n);
        op.push_back(out.data() + i * n);
    }
    using clock = std::chrono::steady_clock;
    for (int i = 0; i < 3; i++) c.process(ip.data(), op.data());
    double total = 0.0, worst = 0.0;
    size_t blocks = 0;
    while (total < 2.0 || blocks < 5) {
        const auto t = clock::now();
        c.process(ip.data(), op.data());
        const double s = std::chrono::duration<double>(clock::now() - t).count();
        total += s;
        worst = std::max(worst, s);
        blocks++;
    }
    const double real = (double)n / rate;
    printf("%7d %4d %-6s %7zu %6zu %9.2f %% %9.2f %%\n", rate, channels, full ? "full" : "one",
           taps, n, 100.0 * total / (double)blocks / real, 100.0 * worst / real);
    fflush(stdout);
}

int main()
{
    printf("One core, as a share of real time. Filters: one per channel, or full: every\n"
           "input to every output. Small blocks are what live sound would need.\n\n"
           "   rate   ch filters  taps  block   average   slowest block\n");
    bench(48000, 16, 65536, false, 0);
    bench(96000, 16, 131072, false, 0);
    bench(192000, 16, 262144, false, 0);
    bench(384000, 16, 524288, false, 0);
    bench(48000, 16, 65536, true, 0);
    bench(48000, 16, 65536, false, 256);
    return 0;
}
