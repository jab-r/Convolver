/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
#include "wav.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>

namespace {

uint32_t le(const uint8_t *p, int bytes)
{
    uint32_t v = 0;
    for (int i = 0; i < bytes; i++) v |= (uint32_t)p[i] << (8 * i);
    return v;
}

void put(std::vector<uint8_t> &v, uint64_t x, int bytes)
{
    for (int i = 0; i < bytes; i++) v.push_back((uint8_t)(x >> (8 * i)));
}

void put(std::vector<uint8_t> &v, const char *tag) { v.insert(v.end(), tag, tag + 4); }

}  // namespace

wav_reader::~wav_reader()
{
    if (f_) fclose(f_);
}

bool wav_reader::open(const std::string &path, std::string &err)
{
    const auto fail = [&](const std::string &why) {
        err = path + ": " + why;
        return false;
    };
    f_ = fopen(path.c_str(), "rb");
    if (!f_) return fail(strerror(errno));
    uint8_t h[12];
    if (fread(h, 1, 12, f_) != 12 || memcmp(h, "RIFF", 4) != 0 || memcmp(h + 8, "WAVE", 4) != 0)
        return fail("not a WAV file");
    bool have_fmt = false;
    for (;;) {
        if (fread(h, 1, 8, f_) != 8) return fail("no audio data");
        const uint32_t size = le(h + 4, 4);
        if (memcmp(h, "data", 4) == 0) {
            if (!have_fmt) return fail("no format before the audio data");
            const off_t here = ftello(f_);
            if (here < 0 || fseeko(f_, 0, SEEK_END) != 0) return fail(strerror(errno));
            const uint64_t rest = (uint64_t)(ftello(f_) - here);
            if (fseeko(f_, here, SEEK_SET) != 0) return fail(strerror(errno));
            /* Programs that write to a pipe leave the size at 0 or all ones. */
            const bool unknown = size == 0 || size == 0xFFFFFFFFu;
            if (!unknown && size > rest) return fail("cut short");
            const uint64_t row = (uint64_t)info_.channels * (uint64_t)info_.bits / 8;
            left_ = info_.frames = (unknown ? rest : size) / row;
            return true;
        }
        long skip = (long)size + (size & 1);
        if (memcmp(h, "fmt ", 4) == 0) {
            uint8_t f[40] = {};
            const size_t n = std::min<size_t>(size, sizeof(f));
            if (n < 16 || fread(f, 1, n, f_) != n) return fail("bad format");
            skip -= (long)n;
            uint32_t tag = le(f, 2);
            info_.channels = (int)le(f + 2, 2);
            info_.rate_hz = (int)le(f + 4, 4);
            info_.bits = (int)le(f + 14, 2);
            if (tag == 0xFFFE && n == 40) {
                info_.mask = le(f + 20, 4);
                tag = le(f + 24, 2);
            }
            info_.is_float = tag == 3;
            const int b = info_.bits;
            if (!(tag == 1 && (b == 16 || b == 24 || b == 32)) && !(tag == 3 && (b == 32 || b == 64)))
                return fail("only 16, 24 and 32-bit PCM and 32 and 64-bit float can be read");
            if (info_.channels < 1 || info_.rate_hz < 1) return fail("bad format");
            have_fmt = true;
        }
        if (fseeko(f_, skip, SEEK_CUR) != 0) return fail(strerror(errno));
    }
}

size_t wav_reader::read(double *out, size_t frames)
{
    const size_t ch = (size_t)info_.channels, bytes = (size_t)info_.bits / 8;
    frames = (size_t)std::min<uint64_t>(frames, left_);
    raw_.resize(frames * ch * bytes);
    frames = fread(raw_.data(), ch * bytes, frames, f_);
    left_ -= frames;
    const uint8_t *p = raw_.data();
    for (size_t i = 0; i < frames * ch; i++, p += bytes) {
        if (!info_.is_float) {
            out[i] = (int32_t)(le(p, (int)bytes) << (32 - info_.bits)) / 2147483648.0;
        } else if (bytes == 4) {
            float v;
            memcpy(&v, p, 4);
            out[i] = v;
        } else {
            memcpy(&out[i], p, 8);
        }
    }
    return frames;
}

wav_writer::~wav_writer()
{
    if (f_) fclose(f_);
}

bool wav_writer::open(const std::string &path, int rate_hz, int channels, uint32_t mask,
                      uint64_t frames, std::string &err)
{
    const uint64_t row = (uint64_t)channels * 3, data = frames * row;
    if (data + 100 > 0xFFFFFFFFull) {
        err = path + ": the result would be larger than a WAV file can be (4 GB)";
        return false;
    }
    f_ = fopen(path.c_str(), "wb");
    if (!f_) {
        err = path + ": " + strerror(errno);
        return false;
    }
    channels_ = channels;
    left_ = frames;
    std::vector<uint8_t> h;
    put(h, "RIFF");
    put(h, 4 + 48 + 8 + data + (data & 1), 4);
    put(h, "WAVE");
    put(h, "fmt ");
    put(h, 40, 4);
    put(h, 0xFFFE, 2);
    put(h, (uint64_t)channels, 2);
    put(h, (uint64_t)rate_hz, 4);
    put(h, (uint64_t)rate_hz * row, 4);
    put(h, row, 2);
    put(h, 24, 2);
    put(h, 22, 2);
    put(h, 24, 2);
    put(h, mask, 4);
    static const uint8_t pcm[16] = {1, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71};
    h.insert(h.end(), pcm, pcm + 16);
    put(h, "data");
    put(h, data, 4);
    if (fwrite(h.data(), 1, h.size(), f_) != h.size()) {
        err = path + ": " + strerror(errno);
        return false;
    }
    return true;
}

bool wav_writer::write(const int32_t *in, size_t frames)
{
    if (frames > left_) return false;
    left_ -= frames;
    raw_.clear();
    for (size_t i = 0; i < frames * (size_t)channels_; i++) put(raw_, (uint32_t)in[i], 3);
    if (left_ == 0 && frames > 0 && ftello(f_) % 2 != (off_t)(raw_.size() % 2)) raw_.push_back(0);
    return fwrite(raw_.data(), 1, raw_.size(), f_) == raw_.size();
}

bool wav_writer::close()
{
    const bool ok = fclose(f_) == 0 && left_ == 0;
    f_ = nullptr;
    return ok;
}
