/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
#include "headphones.hpp"

#ifndef HAVE_OAR

bool headphones_built()
{
    return false;
}

std::unique_ptr<headphones> headphones_make(const std::string &, const std::vector<std::string> &, int,
                                            std::string &err)
{
    err = "this Convolver was built without the Open Audio Renderer, which renders for headphones";
    return nullptr;
}

#else

extern "C" {    /* its headers do not say so themselves */
#include "oar.h"
#include "oar_base.h"
}

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

constexpr double SILENT = 1e-7;       /* -140 dB: the end of a filter, for the tail */

/* A part of the album that the renderer takes as one piece. */
struct element {
    oar_layout_t layout;
    std::vector<std::string> speakers;     /* of its channels, in the renderer's order */
    uint32_t id = 0;
    std::vector<int> from;                 /* the album's channel for each, -1 for none */
    std::vector<float> data;               /* one block of each channel, one after another */
};

bool has(const std::vector<std::string> &v, const std::string &s)
{
    return std::find(v.begin(), v.end(), s) != v.end();
}

/* The elements that hold these speakers.
 *
 * The renderer has the one pair of surrounds of 5.1 further back (110
 * degrees) than the sides of 7.1 (90), so an album with sides and no rears
 * is given to its 5.1 family. Wides and middle heights are pairs of their
 * own beside 7.1.4, not its 9.1.6: that one has the LFE on the left. */
std::vector<element> elements_for(const std::vector<std::string> &album, std::string &err)
{
    std::vector<element> v;
    const bool rears = has(album, "Lrs") || has(album, "Rrs");
    const bool sides = has(album, "Lss") || has(album, "Rss");
    element base;
    if (sides && !rears) {
        base.layout = ck_oar_layout_514;
        base.speakers = {"L", "R", "C", "LFE", "Lss", "Rss", "Ltf", "Rtf", "Ltr", "Rtr"};
    } else {
        base.layout = ck_oar_layout_714;
        base.speakers = {"L", "R", "C", "LFE", "Lss", "Rss", "Lrs", "Rrs", "Ltf", "Rtf", "Ltr", "Rtr"};
    }
    v.push_back(base);
    if (has(album, "Lw") || has(album, "Rw")) {
        element e;
        e.layout = ck_oar_layout_stereo_f;
        e.speakers = {"Lw", "Rw"};
        v.push_back(e);
    }
    if (has(album, "Ltm") || has(album, "Rtm")) {
        element e;
        e.layout = ck_oar_layout_stereo_tpsi;
        e.speakers = {"Ltm", "Rtm"};
        v.push_back(e);
    }
    std::vector<bool> placed(album.size(), false);
    for (auto &e : v) {
        for (const auto &s : e.speakers) {
            const auto it = std::find(album.begin(), album.end(), s);
            e.from.push_back(it == album.end() ? -1 : (int)(it - album.begin()));
            if (it != album.end()) placed[(size_t)(it - album.begin())] = true;
        }
    }
    for (size_t i = 0; i < album.size(); i++) {
        if (!placed[i]) {
            err = "the renderer for headphones has no place for the speaker " + album[i];
            return {};
        }
    }
    return v;
}

/* 21 ms at 44.1 and 48 kHz, and as long at the rates above: the renderer's
 * work grows as its filters, which are longer there, are cut into more
 * blocks. */
size_t block_for(int rate_hz)
{
    size_t b = 1024;
    for (int r = rate_hz; r >= 88200 && b < 65536; r /= 2) b *= 2;
    return b;
}

class renderer : public headphones {
public:
    renderer(oar_t *oar, std::vector<element> elements, size_t block, int rate_hz)
        : oar_(oar), els_(std::move(elements)), block_(block), rate_hz_(rate_hz), ears_(2 * block)
    {
        for (auto &e : els_) e.data.assign(e.speakers.size() * block_, 0.0f);
        if (rate_hz > 48000)
            notes_.push_back("its filters are made for 48000 Hz and fitted to " + std::to_string(rate_hz)
                             + " Hz: they pass nothing above 24 kHz");
    }

    ~renderer() override { oar_destroy(oar_); }

    size_t block() const override { return block_; }
    uint64_t tail() const override { return tail_; }
    const std::vector<std::string> &notes() const override { return notes_; }

    bool render(const float *const *in, float *ears) override
    {
        for (auto &e : els_) {
            for (size_t c = 0; c < e.speakers.size(); c++)
                if (e.from[c] >= 0) memcpy(e.data.data() + c * block_, in[e.from[c]], block_ * sizeof(float));
        }
        return run(ears);
    }

    /* How long the sound of one sample goes on, from a click on every
     * speaker; the renderer is silent again afterwards. False if it does not
     * render. */
    bool measure()
    {
        for (auto &e : els_)
            for (size_t c = 0; c < e.speakers.size(); c++) e.data[c * block_] = 0.5f;
        const size_t most = (size_t)(1.0 * rate_hz_) / block_ + 4;     /* no filter of it is a second long */
        uint64_t last = 0;
        for (size_t b = 0; b < most; b++) {
            if (!run(ears_.data())) return false;
            bool any = false;
            for (size_t i = 0; i < block_; i++) {
                if (std::fabs(ears_[i]) > SILENT || std::fabs(ears_[block_ + i]) > SILENT) {
                    last = b * block_ + i;
                    any = true;
                }
            }
            for (auto &e : els_) std::fill(e.data.begin(), e.data.end(), 0.0f);
            if (!any && b > 0) break;
        }
        tail_ = last;
        return last > 0;
    }

private:
    bool run(float *ears)
    {
        for (auto &e : els_) {
            oar_audio_block_t in = {e.data.data(), (uint32_t)e.speakers.size(), (uint32_t)block_};
            if (oar_update_audio_element_data(oar_, e.id, &in) != ck_oar_ok) return false;
        }
        oar_audio_block_t out = {ears, 2, (uint32_t)block_};
        return oar_render(oar_, &out) == ck_oar_ok;
    }

    oar_t *oar_;
    std::vector<element> els_;
    size_t block_;
    int rate_hz_;
    uint64_t tail_ = 0;
    std::vector<float> ears_;        /* for measure() */
    std::vector<std::string> notes_;
};

}  // namespace

bool headphones_built()
{
    return true;
}

std::unique_ptr<headphones> headphones_make(const std::string &filters, const std::vector<std::string> &speakers,
                                            int rate_hz, std::string &err)
{
    const int profile = filters == "direct" ? ck_direct : filters == "reverberant" ? ck_reverberant
        : filters == "ambient" ? ck_ambient : -1;
    if (profile < 0) {
        err = "the filters for headphones are direct, ambient or reverberant, not " + filters;
        return nullptr;
    }
    if (speakers.empty()) {
        err = "there are no speakers to render for headphones";
        return nullptr;
    }
    std::vector<element> els = elements_for(speakers, err);
    if (els.empty()) return nullptr;

    const size_t block = block_for(rate_hz);
    oar_config_t oc;
    memset(&oc, 0, sizeof(oc));
    oc.target_layout = ck_oar_layout_binaural;
    oc.samples_per_channel = (uint32_t)block;
    oc.sampling_rate = (uint32_t)rate_hz;
    oar_t *oar = oar_create(&oc);
    const int group = oar ? oar_add_audio_group(oar) : -1;
    bool ok = group >= 0;
    uint32_t id = 0;
    for (auto &e : els) {
        if (!ok) break;
        oar_audio_element_config_t ec;
        memset(&ec, 0, sizeof(ec));
        ec.type = ck_channel_based;
        ec.cbc.layout = e.layout;
        ec.parameters.flags = def_parameter_set_flag_iamf_element_rendering_config;
        ec.parameters.element_rendering_config.headphones_rendering_mode = ck_world_locked;
        ec.parameters.element_rendering_config.binaural_filter_profile = (oar_binaural_filter_profile_t)profile;
        e.id = ++id;
        ok = oar_add_audio_element(oar, (uint32_t)group, e.id, &ec) == ck_oar_ok
            && (size_t)oar_get_number_of_audio_element_channels(oar, e.id) == e.speakers.size();
    }
    /* Its limiter changes the level from moment to moment; the level is for
     * whoever takes the ears to set, where it can be seen. */
    ok = ok && oar_enable_limiter(oar, 0) == ck_oar_ok && oar_get_number_of_output_channels(oar) == 2;
    if (!ok) {
        if (oar) oar_destroy(oar);
        err = "the renderer for headphones does not start at " + std::to_string(rate_hz) + " Hz with "
            + std::to_string(speakers.size()) + " channels";
        return nullptr;
    }

    auto r = std::make_unique<renderer>(oar, std::move(els), block, rate_hz);
    if (!r->measure()) {
        err = "the renderer for headphones gives no sound";
        return nullptr;
    }
    return r;
}

#endif
