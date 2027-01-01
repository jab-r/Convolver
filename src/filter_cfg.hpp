#pragma once
/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
/* Filter configurations: the text format of Convolver
 * (https://convolver.sourceforge.net/config.html), which other players read
 * too. See docs/filters.md. */

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

struct filter_path {
    std::string file;
    int file_channel = 0;                       /* from 0 */
    std::vector<std::pair<int, double>> in;     /* channel from 0, and gain */
    std::vector<std::pair<int, double>> out;
};

struct filter_cfg {
    std::string name;                  /* the file it came from */
    int rate_hz = 0;
    int inputs = 0, outputs = 0;
    uint32_t mask = 0;                 /* speakers of the outputs, 0 if not given */
    std::vector<double> in_delay_ms, out_delay_ms;
    std::vector<filter_path> paths;
};

/* Every configuration that `path` offers. It can be
 *  - a .cfg file that describes one filter,
 *  - a .cfg file that lists others, one .cfg or .wav per line,
 *  - a .wav file, whose channel n filters channel n, or
 *  - a folder, for all the .cfg files in it. */
bool cfg_list(const std::string &path, std::vector<filter_cfg> &out, std::string &err);

/* The one for this number of input channels and this sample rate. Without
 * one for the rate it is the one for the nearest rate above, or else for the
 * nearest below: `out.rate_hz` says which, and filters_resample() converts
 * what it describes. If several fit, the first in a list file wins; in a
 * folder that is an error, because there is no order to go by. */
bool cfg_find(const std::string &path, int rate_hz, int inputs, filter_cfg &out, std::string &err);
