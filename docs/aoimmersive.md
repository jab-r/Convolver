<!--
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
ALL RIGHTS RESERVED
-->
# Using it in AOImmersive

`ravenna-tx` links this library when the two projects are checked out side by side.
How to use it is in AOImmersive's [`docs/room-correction.md`](https://github.com/jab-r/AOImmersive/blob/main/docs/room-correction.md) and [`docs/headphones.md`](https://github.com/jab-r/AOImmersive/blob/main/docs/headphones.md).

The sender uses `filter_cfg.hpp`, `filters.hpp`, `convolver.hpp`, `samples.hpp` and `headphones.hpp`, so a change to those has to be made in both projects.
It looks for `src/headphones.hpp` when it is built, and refuses a Convolver from before that file was here.

## Room correction

- **Where it runs.** In the thread that reads files ahead, never in the one that sends packets.
- **Sample rate.** `cfg_find()` gives the set for the rate of the music or, without one, the set for the nearest rate, which keeps its own `rate_hz`.
  Whoever calls it has to pass the loaded matrix through `filters_resample()`, which does nothing when the rates agree; otherwise filters made for another rate are applied as they are.
  That comes before anything else is worked into the matrix and before the headroom is asked for.
- **One sum.** The sender's fold-down is multiplied into the filter matrix, so samples are computed and rounded once, and one headroom covers both.
- **Channel order.** A `.cfg` file counts in WAV order, with the rears before the sides; the streams have the sides first.
  The sender matches them by speaker name, and its room file has `correction-order` for other orders and for the middle heights, which WAV does not have.

## Headphones

- **What is here and what is the sender's.** `headphones_make()` takes the names of an album's speakers, the sample rate and the kind of filters, and gives a renderer: blocks of 32-bit floating point in, one for each channel, and two ears out.
  Which albums are rendered, the level, and the rounding to the 24 bits that are sent stay in the sender (`sender/src/binaural.cpp` there), because the level is the one its fold-down uses and its page shows.
- **The level.** The ears come out as the renderer gives them, which can be well over full scale, and its limiter is off.
  Whoever takes them has to set the level.
- **Speakers.** By the names AOImmersive has for them.
  The renderer's 7.1.4 holds an album with rears, its 5.1.4 one with sides alone, whose surrounds it has further back; wides and middle heights are pairs of their own beside either.
  A speaker that it has no place for is refused.
- **Blocks.** 1024 frames at 44.1 and 48 kHz and twice as many for each doubling of the rate, 21 to 23 ms, which is the delay it adds to live sound.
- **Where it runs.** As the correction: in the thread that reads ahead.
- **Building.** The renderer is the submodule `third_party/oar` here, and the sender's builds look for it there (`OAR=DIR` for another checkout of it, `OAR=` for none).
  The library needs only the renderer's headers.
  A program that renders is linked with the renderer's own libraries as well, some sixty of them.
  `make renderer OAR=DIR OAR_DIR=WHERE` builds them into `WHERE`, and the sender's builds ask for that, so that how the renderer is built is written down once, here.
  On the Mac the sender's build compiles this library's sources itself and only asks for the renderer.
  The renderer's build remembers where its sources were, so `make renderer` sets a `WHERE` up anew when they are somewhere else: the first build after the renderer became a submodule builds it once more.

## Not done

- **More outputs than speakers**, for a second subwoofer or an active crossover, would need streams that no layout has today.
- **Filters of little delay for live sound.**
  A linear-phase filter of 65,536 taps delays 48 kHz sound by 0.68 s, whatever the processor.
- **Headphones in `convolve`.** The tool filters files and does not render them for headphones; only the sender does.
