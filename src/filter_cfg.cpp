/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
#include "filter_cfg.hpp"

#include "wav.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace {

constexpr int MAX_CHANNELS = 64;
constexpr double MAX_DELAY_MS = 10000.0;

struct text_line {
    int number;
    std::string text;
};

std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)tolower(c); });
    return s;
}

std::vector<std::string> words(const std::string &s)
{
    std::istringstream in(s);
    std::vector<std::string> v;
    for (std::string w; in >> w;) v.push_back(w);
    return v;
}

/* Plain decimal numbers only: no hex, "nan" or "inf". */
bool number(const std::string &s, double &v)
{
    if (s.empty() || s.find_first_not_of("0123456789+-.eE") != std::string::npos) return false;
    char *end = nullptr;
    v = strtod(s.c_str(), &end);
    return *end == 0 && std::isfinite(v);
}

bool whole(const std::string &s, int lo, int hi, int &v)
{
    double d;
    if (!number(s, d) || d != std::floor(d) || d < lo || d > hi) return false;
    v = (int)d;
    return true;
}

bool hex(const std::string &s, uint32_t &v)
{
    if (s.empty() || s.size() > 8 || s.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
        return false;
    v = (uint32_t)strtoul(s.c_str(), nullptr, 16);
    return true;
}

/* Channel and gain in one number: "2.5" is channel 2 at 0.5, "2.0" channel 2
 * at 1, and a minus sign inverts. */
bool parse_channels(const std::string &text, int count, std::vector<std::pair<int, double>> &out,
                    std::string &why)
{
    for (const auto &w : words(text)) {
        double v;
        if (!number(w, v)) {
            why = "'" + w + "' is not a channel and weight such as 0.0 or 1.5";
            return false;
        }
        if (v == 0.0 && w[0] == '-') {
            why = "'" + w + "' is ambiguous; write -0.99999 to invert channel 0";
            return false;
        }
        const double a = std::fabs(v), ch = std::floor(a);
        if (ch >= count) {
            why = "channel " + w + " does not exist; there are " + std::to_string(count)
                + ", counted from 0";
            return false;
        }
        /* Taken from the digits, so that "15.1" gives 0.1 and not
         * 0.0999999999999996. */
        const size_t dot = w.find('.');
        double gain = dot == std::string::npos || w.find_first_of("eE") != std::string::npos
            ? a - ch : strtod(("0" + w.substr(dot)).c_str(), nullptr);
        if (gain == 0.0) gain = 1.0;
        out.emplace_back((int)ch, v < 0.0 ? -gain : gain);
    }
    if (out.empty()) why = "expected channel numbers";
    return !out.empty();
}

/* A file named in a configuration: as written, or of the same name beside
 * the configuration, since the folder is often one on another computer.
 * Upper and lower case may differ there, as on Windows. Empty if missing. */
std::string find_file(const std::string &written, const fs::path &folder)
{
    std::error_code ec;
    std::string s = written;
    std::replace(s.begin(), s.end(), '\\', '/');
    if (fs::is_regular_file(folder / s, ec)) return (folder / s).string();
    const std::string want = lower(s.substr(s.find_last_of("/:") + 1));
    for (const auto &e : fs::directory_iterator(folder.empty() ? "." : folder, ec))
        if (lower(e.path().filename().string()) == want) return (folder / e.path().filename()).string();
    return "";
}

bool read_lines(const std::string &path, std::vector<text_line> &out, std::string &err)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        err = path + ": cannot open";
        return false;
    }
    std::string s;
    for (int n = 1; std::getline(f, s); n++) {
        if (n == 1 && s.compare(0, 3, "\xEF\xBB\xBF") == 0) s.erase(0, 3);
        if (s.find('\0') != std::string::npos) {
            err = path + ": not plain text (save it as UTF-8)";
            return false;
        }
        const size_t a = s.find_first_not_of(" \t\r");
        if (a == std::string::npos) continue;
        out.push_back({n, s.substr(a, s.find_last_not_of(" \t\r") - a + 1)});
    }
    if (out.empty()) err = path + ": empty";
    return !out.empty();
}

bool parse_filter(const std::string &path, const std::vector<text_line> &lines, filter_cfg &c,
                  std::string &err)
{
    size_t i = 0;
    const auto fail = [&](const std::string &why) {
        err = path + (i < lines.size() ? ":" + std::to_string(lines[i].number) : "") + ": " + why;
        return false;
    };
    c = filter_cfg{};
    c.name = path;
    const auto head = words(lines[0].text);
    if (head.size() != 4 || !whole(head[0], 1, 10000000, c.rate_hz)
        || !whole(head[1], 1, MAX_CHANNELS, c.inputs) || !whole(head[2], 1, MAX_CHANNELS, c.outputs)
        || !hex(head[3], c.mask))
        return fail("expected: sample rate, input channels, output channels, speaker mask (hex)");
    int speakers = 0;
    for (uint32_t m = c.mask; m; m &= m - 1) speakers++;
    if (c.mask && speakers != c.outputs)
        return fail("mask " + head[3] + " has " + std::to_string(speakers) + " speakers, but there are "
                    + std::to_string(c.outputs) + " outputs");

    /* Normally a line for the inputs and one for the outputs; some have both
     * on one line. */
    std::vector<double> delays;
    const size_t want = (size_t)(c.inputs + c.outputs);
    for (i = 1; delays.size() < want; i++) {
        if (i == lines.size()) return fail("the delays are missing");
        for (const auto &w : words(lines[i].text)) {
            double v;
            if (!number(w, v) || v < 0.0 || v > MAX_DELAY_MS)
                return fail("expected " + std::to_string(c.inputs) + " input and "
                            + std::to_string(c.outputs) + " output delays in ms, not '" + w + "'");
            delays.push_back(v);
        }
        if (delays.size() > want)
            return fail("more delays than the " + std::to_string(want) + " channels");
    }
    c.in_delay_ms.assign(delays.begin(), delays.begin() + c.inputs);
    c.out_delay_ms.assign(delays.begin() + c.inputs, delays.end());

    const fs::path folder = fs::path(path).parent_path();
    if (i == lines.size()) return fail("no filters");
    while (i < lines.size()) {
        filter_path p;
        std::string why;
        p.file = find_file(lines[i].text, folder);
        if (p.file.empty()) return fail("no such file: " + lines[i].text);
        if (lines.size() - i < 4)
            return fail("a filter needs four lines: file, its channel, inputs, outputs");
        i++;
        if (!whole(lines[i].text, 0, 65535, p.file_channel))
            return fail("expected the channel of the filter file, from 0");
        i++;
        if (!parse_channels(lines[i].text, c.inputs, p.in, why)) return fail("input: " + why);
        i++;
        if (!parse_channels(lines[i].text, c.outputs, p.out, why)) return fail("output: " + why);
        i++;
        c.paths.push_back(p);
    }
    return true;
}

bool from_wav(const std::string &path, filter_cfg &c, std::string &err)
{
    wav_reader w;
    if (!w.open(path, err)) return false;
    const int n = w.info().channels;
    if (n > MAX_CHANNELS) {
        err = path + ": too many channels";
        return false;
    }
    c = filter_cfg{};
    c.name = path;
    c.rate_hz = w.info().rate_hz;
    c.inputs = c.outputs = n;
    c.in_delay_ms.assign((size_t)n, 0.0);
    c.out_delay_ms = c.in_delay_ms;
    for (int i = 0; i < n; i++) c.paths.push_back({path, i, {{i, 1.0}}, {{i, 1.0}}});
    return true;
}

bool is_filter(const std::vector<text_line> &lines)
{
    double v;
    return number(words(lines[0].text)[0], v);
}

/* `listed`: named in a list, so it must not be a list itself. */
bool load(const std::string &path, bool listed, std::vector<filter_cfg> &out, std::string &err)
{
    filter_cfg c;
    if (lower(fs::path(path).extension().string()) == ".wav") {
        if (!from_wav(path, c, err)) return false;
        out.push_back(c);
        return true;
    }
    std::vector<text_line> lines;
    if (!read_lines(path, lines, err)) return false;
    if (is_filter(lines)) {
        if (!parse_filter(path, lines, c, err)) return false;
        out.push_back(c);
        return true;
    }
    if (listed) {
        err = path + ": a list cannot contain another list";
        return false;
    }
    for (const auto &l : lines) {
        const std::string f = find_file(l.text, fs::path(path).parent_path());
        if (f.empty()) {
            err = path + ":" + std::to_string(l.number) + ": no such file: " + l.text;
            return false;
        }
        if (!load(f, true, out, err)) return false;
    }
    return true;
}

}  // namespace

bool cfg_list(const std::string &path, std::vector<filter_cfg> &out, std::string &err)
{
    out.clear();
    std::error_code ec;
    if (!fs::is_directory(path, ec)) return load(path, false, out, err);

    std::vector<std::string> files;
    for (const auto &e : fs::directory_iterator(path, ec)) {
        const std::string name = e.path().filename().string();
        if (name[0] != '.' && lower(e.path().extension().string()) == ".cfg")
            files.push_back(e.path().string());
    }
    if (ec || files.empty()) {
        err = path + ": " + (ec ? ec.message() : "no .cfg files");
        return false;
    }
    std::sort(files.begin(), files.end());
    for (const auto &f : files) {
        /* A list here only names files that are read anyway. */
        std::vector<text_line> lines;
        if (!read_lines(f, lines, err)) return false;
        if (is_filter(lines) && !load(f, false, out, err)) return false;
    }
    if (out.empty()) err = path + ": no .cfg file there describes a filter";
    return !out.empty();
}

bool cfg_find(const std::string &path, int rate_hz, int inputs, filter_cfg &out, std::string &err)
{
    std::vector<filter_cfg> all;
    if (!cfg_list(path, all, err)) return false;

    /* The rate to take: the wanted one, or else the nearest above it, or
     * else the nearest below. */
    int rate = 0;
    std::string have;
    for (const auto &c : all) {
        have += (have.empty() ? "" : ", ") + std::to_string(c.rate_hz) + " Hz with "
            + std::to_string(c.inputs);
        if (c.inputs != inputs) continue;
        const bool better = rate < rate_hz ? c.rate_hz > rate : c.rate_hz >= rate_hz && c.rate_hz < rate;
        if (better) rate = c.rate_hz;
    }
    if (rate == 0) {
        err = path + ": no filter for " + std::to_string(inputs) + " input channels (there is: " + have
            + ")";
        return false;
    }
    const filter_cfg *found = nullptr;
    std::error_code ec;
    for (const auto &c : all) {
        if (c.rate_hz != rate || c.inputs != inputs) continue;
        if (!found) {
            found = &c;
        } else if (fs::is_directory(path, ec)) {
            err = path + ": both " + fs::path(found->name).filename().string() + " and "
                + fs::path(c.name).filename().string() + " are for " + std::to_string(rate)
                + " Hz with " + std::to_string(inputs) + " input channels; name one of them";
            return false;
        }
    }
    out = *found;
    return true;
}
