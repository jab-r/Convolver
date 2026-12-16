#pragma once
/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
/* WAV files: impulse responses, and the audio of the command-line tool. */

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

struct wav_info {
    int rate_hz = 0;
    int channels = 0;
    int bits = 0;
    bool is_float = false;
    uint32_t mask = 0;      /* speaker mask, 0 if the file has none */
    uint64_t frames = 0;
};

/* Reads 16, 24 and 32-bit PCM and 32 and 64-bit float. Integer full scale
 * becomes 1.0, exactly: 24-bit sample v is returned as v / 8388608. */
class wav_reader {
public:
    wav_reader() = default;
    ~wav_reader();
    wav_reader(const wav_reader &) = delete;
    wav_reader &operator=(const wav_reader &) = delete;

    bool open(const std::string &path, std::string &err);
    const wav_info &info() const { return info_; }

    /* Interleaved. Returns the frames read: fewer than asked for only at the
     * end, or if the file cannot be read. */
    size_t read(double *out, size_t frames);

private:
    FILE *f_ = nullptr;
    wav_info info_;
    uint64_t left_ = 0;
    std::vector<uint8_t> raw_;
};

/* Writes 24-bit PCM with a speaker mask. */
class wav_writer {
public:
    wav_writer() = default;
    ~wav_writer();
    wav_writer(const wav_writer &) = delete;
    wav_writer &operator=(const wav_writer &) = delete;

    /* `frames` must be the number that will be written. Fails if that is
     * more than a WAV file can hold (4 GB). */
    bool open(const std::string &path, int rate_hz, int channels, uint32_t mask,
              uint64_t frames, std::string &err);
    /* Interleaved 24-bit values. */
    bool write(const int32_t *in, size_t frames);
    bool close();

private:
    FILE *f_ = nullptr;
    int channels_ = 0;
    uint64_t left_ = 0;
    std::vector<uint8_t> raw_;
};
