<!--
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
ALL RIGHTS RESERVED
-->
# Convolver

Room correction for [AOImmersive](https://github.com/jab-r/AOImmersive): a library that applies FIR filters to many channels, and `convolve`, a command-line tool that applies them to WAV files.

Filters come from a measurement program as WAV impulse responses with a `.cfg` file that says which goes where; see [`docs/filters.md`](docs/filters.md).
This project does not measure rooms or design filters.
To measure yours, see [Choosing a microphone](docs/microphone.md).

**Status:** the library and the tool work and are tested on Linux (x86-64) and on a Mac (arm64).
The resampling of filters to another sample rate has been run on the Mac and on Linux in a container (aarch64, GCC 14), not yet on x86-64.
Nothing has been tried with filters exported from a real measurement program.
`ravenna-tx` uses the library to correct what it sends; see [`docs/aoimmersive.md`](docs/aoimmersive.md).

## Use

Needs only a C++17 compiler and `make`.

```sh
make
build/convolve --filter room.cfg --check          # read the filters and describe them
build/convolve --filter room.cfg in.wav out.wav   # 24-bit, with the speaker mask kept
```

- **Level.** By default every channel is turned down by the same amount, just enough that no signal can ever clip.
  That is safe but can be quiet; `--headroom 3` turns down by 3 dB instead, and counts clipped samples.
- **Rounding.** The arithmetic is double precision, rounded once to 24 bits with TPDF dither.
  A channel whose filter is a unit impulse comes out bit for bit.
- **Sample rate.** The set exported for the rate of the music is used as it is.
  Without one, the set for the nearest rate is resampled, and that is reported; see [`docs/filters.md`](docs/filters.md).
- **DSD** in PCM frames (DoP) is refused, because filtering would turn it into noise.

## Measured

`make check`: against convolution by its definition the largest error is 5 × 10⁻¹³ of full scale, and 6 × 10⁻¹⁴ with 65,536 taps.

Filters resampled between 44.1, 48, 96 and 192 kHz, and from 44,100 to 47,999 Hz: up to 85 % of the lower Nyquist frequency the response is within 0.000001 dB and 0.00001° of the exact one, and what is cut off the ends of a filter is 150 dB below it (on a Mac, arm64, 2027-01-01).

`make bench`, on one core of a Xeon W-2245 (2026-12-16), 16 channels with a filter of 1.4 s each:

| Rate | Taps | Block | Share of one core |
|---|---|---|---|
| 48 kHz | 65,536 | 65,536 | 4 % |
| 96 kHz | 131,072 | 65,536 | 8 % |
| 192 kHz | 262,144 | 65,536 | 17 % |
| 384 kHz | 524,288 | 65,536 | 41 % |
| 48 kHz, every input to every output | 65,536 | 65,536 | 7 % |
| 48 kHz, small blocks as for live sound | 65,536 | 256 | 44 % |

So a GPU is not needed.

## Layout

```
src/          the library: convolver, filters, filter_cfg, samples, wav, fft
tool/         convolve
test/         convolver-test and bench
docs/         the filter format, choosing a microphone, and the use in AOImmersive
third_party/  pocketfft, unmodified
```

## Licence

GPL-3.0, the same as AOImmersive.
pocketfft is BSD-licensed.
