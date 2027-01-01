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

/* What filters_resample() did, for those who need it as numbers. */
struct filter_resampling {
    size_t shift = 0;      /* every filter is later by this many samples of the new rate */
    double lost = 0.0;     /* the largest share of a filter's energy that was cut off */
};

/* Converts filters made for one sample rate to another, whichever the two
 * are, so that they do the same to the music. Up to 0.907 of the lower of
 * the two Nyquist frequencies the response stays as it is. Above that, to
 * the top of the new range, each filter continues at the level and with the
 * delay that it has there, so nothing of the music is cut off: a low-pass
 * stays closed, and the correction of a speaker lets the rest through.
 * Going up, the filters say nothing about that range. Going down, what they
 * say would end in a step at the new Nyquist frequency, which would ring
 * for long. Nothing happens if the filters are for `rate_hz` already;
 * otherwise a note says what was done.
 *
 * The conversion puts a little before the start of a filter. To keep it,
 * every filter comes out later by the same `shift`, 100 to 110 samples of
 * the lower rate, so the channels stay in time with each other. A filter of
 * one sample (a copy, a gain, a delay) stays one sample, its delay rounded
 * to a whole sample of the new rate, so filters_is_copy() still holds; if
 * there are no others, nothing is made later.
 *
 * filters_gain() and filters_safe_level() are for afterwards: the worst case
 * of a resampled filter can be some dB above the original's. */
bool filters_resample(filter_matrix &m, int rate_hz, std::string &err,
                      filter_resampling *done = nullptr);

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
