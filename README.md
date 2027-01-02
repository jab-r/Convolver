<!--
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
ALL RIGHTS RESERVED
-->
# Convolver

The sound processing for [AOImmersive](https://github.com/jab-r/AOImmersive): room correction, and rendering for headphones.
AOImmersive carries the music over the network; what is done to the sound on the way is here.

It is a library that AOImmersive's sender links, and `convolve`, a command-line tool that filters WAV files.

| | For | Done by |
|---|---|---|
| Room correction | each speaker of a room | a matrix of FIR filters from a measurement program, run by this project's own convolution |
| Rendering for headphones | two ears | the [Open Audio Renderer](https://github.com/AOMediaCodec/oar), which this library sets up and hands on |

A room has one or the other, since headphones have no room to correct.
Both are optional to the sender, which is built with what it finds, and an album that needs neither is sent bit for bit.

**Status:** room correction and the tool work and are tested on Linux (x86-64) and on a Mac (arm64), the resampling of filters to another sample rate included.
Nothing has been tried with filters exported from a real measurement program.
The rendering for headphones came here from AOImmersive's sender on 2027-01-01.
Before that it had been checked on a Mac and on Linux and heard on the Mac.
Since then it has been built and checked on the Mac only, where what the sender sends is byte for byte what it was.

## Not an engine of its own where there is a good one

This project is where the processing is gathered, not a place to write it anew.
For headphones the work is the Open Audio Renderer's.
Its own convolution is under a hundred lines on pocketfft, and is there because the correction of files has to happen inside the sender: ahead of the packets, in one sum with the fold-down, rounded once.
It is not developed further unless something specific needs it.
[CamillaDSP](https://github.com/HEnquist/camilladsp) is a mature program that convolves and equalises live sound between two sound devices.
It is a program of its own and not a library, so it cannot do that inside the sender; it could stand in front of it, playing into the sound card that `ravenna-tx --input` reads.
That has not been tried.

## Room correction

Filters come from a measurement program as WAV impulse responses with a `.cfg` file that says which goes where; see [`docs/filters.md`](docs/filters.md).
This project does not measure rooms or design filters.
To measure yours, see [Choosing a microphone](docs/microphone.md).

What the sender takes from this library is in [`docs/aoimmersive.md`](docs/aoimmersive.md); how to use it there is in AOImmersive's [`docs/room-correction.md`](https://github.com/jab-r/AOImmersive/blob/main/docs/room-correction.md).

## Headphones

A surround or Atmos album, as the channels that a decoder made of it, is heard on headphones from the directions of its speakers.
The Open Audio Renderer of the Alliance for Open Media does that: it turns the speakers into third-order Ambisonics, and that into two ears, with filters of its own in three kinds, `direct`, `ambient` and `reverberant`.

What is here, in `src/headphones.cpp`, is what the renderer has to be told: which of its layouts hold the speakers of an album, how large its blocks are, and that its limiter stays off.
The arithmetic and the filters are the renderer's, in 32-bit floating point.
The level and the samples that are sent are the sender's.
How to use it is in AOImmersive's [`docs/headphones.md`](https://github.com/jab-r/AOImmersive/blob/main/docs/headphones.md).

Used this way the renderer is a fixed set of filters, which `make check` shows; see [Measured](#measured).

### Ambisonics, and what may come

Today Ambisonics is only what the renderer works in on the way from speakers to ears.
Nothing in AOImmersive reads or plays Ambisonic music.

The renderer can do more than is asked of it here.
By its own README it takes Ambisonics from the zeroth to the fourth order and objects with positions, beside speaker channels, and renders them to the speakers of a layout as well as to two ears, with head tracking for the ears.
It is the reference implementation of the Alliance's renderer for [IAMF](https://aomediacodec.github.io/iamf/), its format for immersive sound.

If music comes to be distributed in that form, Ambisonics included, this is where it would be taken up: the renderer would make two ears of it as now, or the speakers of a room, and the correction of the room would follow.
None of that is built or tried: nothing of ours reads such a file, and the renderer has only been given speakers and asked for ears.

## Use

The tool and the library need only a C++17 compiler and `make`.

```sh
make
build/convolve --filter room.cfg --check          # read the filters and describe them
build/convolve --filter room.cfg in.wav out.wav   # 24-bit, with the speaker mask kept
```

- **Channels.** A set has up to 64 inputs and 64 outputs, not necessarily as many of one as of the other, and any input can feed any output.
  `ravenna-tx` wants one input and one output for each speaker of the room.
- **Level.** By default every channel is turned down by the same amount, just enough that no signal can ever clip.
  That is safe but can be quiet; `--headroom 3` turns down by 3 dB instead, and counts clipped samples.
- **Rounding.** The arithmetic is double precision, rounded once to 24 bits with TPDF dither.
  A channel whose filter is a unit impulse comes out bit for bit.
- **Sample rate.** The set exported for the rate of the music is used as it is.
  Without one, the set for the nearest rate is resampled, and that is reported; see [`docs/filters.md`](docs/filters.md).
- **DSD** in PCM frames (DoP) is refused, because filtering would turn it into noise.

The renderer is a submodule of this repository, `third_party/oar`, at the commit that the figures here were made with.
The rendering for headphones is built in once it has been fetched:

```sh
git submodule update --init third_party/oar
make check                # builds the renderer too, into build/oar, and tests with it
make OAR=/some/where      # another checkout of the renderer
make OAR= check           # without it
```

Where the submodule has not been fetched, everything is built without the renderer, and says so.
The library itself needs only the renderer's headers.
A program that renders is linked with the renderer's own build, which `make renderer` runs (`OAR_DIR=` says where it goes); that needs cmake 3.28 or later, a compiler for C++20 and, the first time, the network.
`convolve` does not render for headphones; the sender does.
The renderer's licence allows it to be linked into a GPL program; see [Licence](#licence).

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

Headphones, by `make check` on a Mac (arm64, 2027-01-01), for 7.1.4 at 48 kHz:

| Filters | A sound goes on for | A click 1041 samples later | Two speakers at once |
|---|---|---|---|
| `direct` | 255 samples, 5.3 ms | the same within 2 × 10⁻⁷ of its peak | their sum within 1 × 10⁻⁷ |
| `ambient` | 8191 samples, 171 ms | 9 × 10⁻⁸ | 2 × 10⁻⁷ |
| `reverberant` | 8191 samples, 171 ms | 7 × 10⁻⁸ | 9 × 10⁻⁸ |

At 44.1, 88.2, 96 and 192 kHz a sound goes on for the same 171 ms, and 1 kHz from the left speaker is within 0.01 dB of its level at 48 kHz in each ear.

Those filters, once, through this project's own convolution: the `ambient` filters for 7.1.4 were taken from the renderer with an impulse on each speaker and written as a set of 12 inputs and 2 outputs at 48 kHz.
A 7.1.4 file of noise from each speaker in turn, run through `convolve` with that set, came out as the renderer's own output of the same file to within 172 steps of 24 bits, the difference 90 dB below the sound (RMS).
That is what the 24-bit file that the filters were measured through accounts for: -115 dB of full scale by reckoning, -114 and -116 found.
For such a set the default level is of no use: every speaker could add to each ear at once, so `--headroom auto` turns the music down by 42 dB, and a number has to be given instead.
This was with programs that are not in this repository.

## Layout

```
src/          the library: convolver, filters, filter_cfg, samples, wav, fft; headphones
tool/         convolve
test/         convolver-test, headphones-test and bench
docs/         the filter format, choosing a microphone, and the use in AOImmersive
third_party/  pocketfft, unmodified; oar, the Open Audio Renderer, a submodule
```

## Licence

GPL-3.0, the same as AOImmersive.
pocketfft is BSD-licensed.
The Open Audio Renderer is under the BSD 3-Clause Clear License, which allows it to be part of a GPL program: the Free Software Foundation lists that licence as compatible with version 3 of the GPL.
A program that contains it keeps the renderer's copyright notice and disclaimer beside it (`LICENSE` in its folder).
That licence grants no patent rights of itself; those come from the Alliance's patent licence beside it (`PATENTS`), which is royalty-free and has conditions of its own.
What the renderer's build fetches and links in has licences of its own: Abseil the Apache License 2.0 and Eigen mostly the MPL 2.0, both on that list as compatible with version 3 of the GPL, and PFFFT a BSD-style licence.
The renderer is here as a submodule, unmodified: this repository records which commit of it is used, and its files come from its own repository.
