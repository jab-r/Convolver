#pragma once
/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
/* Headphones: the speakers of an album rendered for two ears by the Open
 * Audio Renderer (https://github.com/AOMediaCodec/oar).
 *
 * The arithmetic is the renderer's, in 32-bit floating point, and so are the
 * filters. What is here is what it has to be told: which of its layouts hold
 * the speakers of an album, how large its blocks are, and that its limiter
 * stays off. Built only where that project is found; without it
 * headphones_make() always fails, with the reason. */

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class headphones {
public:
    virtual ~headphones() = default;

    virtual size_t block() const = 0;      /* frames per render() */

    /* For how many frames the sound of one sample goes on: the length of the
     * filters, less one. */
    virtual uint64_t tail() const = 0;

    /* in[c] points to block() samples of channel c, 1 being full scale.
     * `ears` gets block() samples for the left ear and then as many for the
     * right, at the level the renderer gives them: every speaker can add to
     * an ear, so they can be well over full scale. False if the renderer
     * fails, which has not been seen; `ears` is then not to be used. */
    virtual bool render(const float *const *in, float *ears) = 0;

    /* Things the user should know. */
    virtual const std::vector<std::string> &notes() const = 0;
};

/* A renderer for channels that are these speakers, by the names AOImmersive
 * has for them (L R C LFE Lss Rss Lrs Rrs Lw Rw Ltf Rtf Ltm Rtm Ltr Rtr), at
 * this sample rate, with the renderer's filters of this name: direct,
 * ambient or reverberant. Null with a reason in `err` on failure. */
std::unique_ptr<headphones> headphones_make(const std::string &filters, const std::vector<std::string> &speakers,
                                            int rate_hz, std::string &err);

/* Whether this library was built with the renderer. */
bool headphones_built();
