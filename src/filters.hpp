#pragma once
/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
/* The filters themselves, as a matrix: what each input adds to each output.
 * Weights and delays of the configuration are already worked in, and paths
 * between the same two channels are added together. */

#include "filter_cfg.hpp"

#include <cstdint>
#include <string>
#include <vector>

struct filter_cell {
    int in, out;                 /* channels, from 0 */
    std::vector<double> h;
};

struct filter_matrix {
    int rate_hz = 0;
    int inputs = 0, outputs = 0;
    uint32_t mask = 0;
    std::vector<filter_cell> cells;      /* at most one per in and out */
    std::vector<std::string> notes;      /* things the user should know */

    size_t length() const;               /* of the longest filter, in samples */
};

/* Reads the files. Delays are rounded to whole samples. */
bool filters_load(const filter_cfg &cfg, filter_matrix &out, std::string &err);

/* The most that each output can be raised above full scale, as a factor:
 * `any` for any signal at all, `sine` for the worst sine on every input. */
struct filter_gain {
    double any, sine;
};
std::vector<filter_gain> filters_gain(const filter_matrix &m);

/* The factor, at most 1, that keeps every output from ever clipping. */
double filters_safe_level(const filter_matrix &m);

void filters_scale(filter_matrix &m, double level);

/* True if the output is one input, delayed perhaps, with nothing changed.
 * Its samples are then whole numbers again and need no dither. */
bool filters_is_copy(const filter_matrix &m, int out);
