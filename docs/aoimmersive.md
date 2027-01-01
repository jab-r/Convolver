<!--
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
ALL RIGHTS RESERVED
-->
# Using it in AOImmersive

`ravenna-tx` links this library when the two projects are checked out side by side.
How to use it is in AOImmersive's [`docs/room-correction.md`](https://github.com/jab-r/AOImmersive/blob/main/docs/room-correction.md).

The sender uses `filter_cfg.hpp`, `filters.hpp`, `convolver.hpp` and `samples.hpp`, so a change to those has to be made in both projects.

- **Where it runs.** In the thread that reads files ahead, never in the one that sends packets.
- **Sample rate.** `cfg_find()` gives the set for the rate of the music or, without one, the set for the nearest rate, which keeps its own `rate_hz`.
  Whoever calls it has to pass the loaded matrix through `filters_resample()`, which does nothing when the rates agree; otherwise filters made for another rate are applied as they are.
  That comes before anything else is worked into the matrix and before the headroom is asked for.
- **One sum.** The sender's fold-down is multiplied into the filter matrix, so samples are computed and rounded once, and one headroom covers both.
- **Channel order.** A `.cfg` file counts in WAV order, with the rears before the sides; the streams have the sides first.
  The sender matches them by speaker name, and its room file has `correction-order` for other orders and for the middle heights, which WAV does not have.

## Not done

- **More outputs than speakers**, for a second subwoofer or an active crossover, would need streams that no layout has today.
- **Live sound**, such as the virtual sound card planned for the Mac, needs small blocks and filters with little delay of their own.
  A linear-phase filter of 65,536 taps delays 48 kHz sound by 0.68 s, whatever the processor.
