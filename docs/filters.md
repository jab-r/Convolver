<!--
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
ALL RIGHTS RESERVED
-->
# Filters: WAV and CFG

The `.cfg` format is that of [Convolver](https://convolver.sourceforge.net/config.html), the Windows program, which other players also read.
It is a plain text file:

```
48000 2 2 0          sample rate, inputs, outputs, speaker mask of the outputs (hex, or 0)
0 0                  delay of each input in ms
0 1.5                delay of each output in ms
left.wav             a filter: the impulse response,
0                      which channel of that file, from 0
0.0                    which inputs it takes
0.0                    which outputs it goes to
right.wav            the next filter, and so on
0
1.0
1.0
```

The explanations on the right are not part of the file; the format has no comments.

## Channels and weights

Channels count from 0, in the order of the WAV file that is played.
The digits after the point are a weight: `1.5` is channel 1 at half level.
`1.0` is channel 1 at full level, not at zero.
A minus sign inverts; `-0.0` is refused as ambiguous, so write `-0.99999` for channel 0.

A filter can take several inputs and feed several outputs, and filters that feed the same output are added together.
That is enough for bass management, crossovers and several subwoofers.

## Which filter is used

`--filter` takes one of:

- a `.cfg` file as above,
- a `.cfg` file that lists others, one `.cfg` or `.wav` per line,
- a folder, for every `.cfg` file in it,
- a WAV file, whose channel *n* filters channel *n*.

A set fits if its number of inputs is that of the music.
Of the sets that fit, the one for the sample rate of the music is used, exactly as it was exported.
If there is none, another set is resampled to that rate: the one for the lowest rate above it, so that nothing has to be made up, or else the one for the highest rate below.
Any two rates will do.
If two sets fit and are for the same rate, the first in a list is used; in a folder that is an error, because there is no order to go by.

## Resampled filters

A resampled set does to the music what the original does, and cuts nothing of the music off.
Up to 0.907 of the lower of the two Nyquist frequencies, which is 20 kHz between 44.1 and 48 kHz, its response is the original's.
`make check` finds it within 0.000001 dB and 0.00001° up to 85 % of that Nyquist frequency, and what is cut off the ends of a filter 150 dB below the filter.

Above that, up to the top of the new range, each filter continues at the level and with the delay that it has there.
So a low-pass for a subwoofer stays closed, and a corrected speaker plays the rest of the music at the level of its top, uncorrected.
Going up, that is because the set says nothing there: a set for 48 kHz says nothing above 21.8 kHz.
Going down, what the set says would end in a step at the new Nyquist frequency, which would ring for a long time, so the last 9 % below it are treated the same way.
For a filter that is flat at the top, `make check` finds the level held within 0.013 dB going up and 0.11 dB going down.

It is reported whenever it happens, with what it costs:

- **Delay.** Every channel is later by the same amount, because resampling puts a little before the start of each filter.
  It is about 100 samples of the lower of the two rates going up and 110 going down, which is 2.1 and 2.3 ms at 48 kHz.
- **Unfiltered channels.** A filter of one sample, which only copies, delays or turns down, stays one sample, so a channel that is only copied still comes out bit for bit.
  Its delay is rounded to a whole sample of the new rate, so it can be up to half a sample off the others.
- **Headroom.** The worst case of a resampled filter can be some dB above the original's, because a sample that comes to lie between two samples of the new rate becomes several, and `--headroom auto` then turns the music down by that much more.
  For a filter that is flat at the top, `make check` finds up to 6.0 dB going down and 4.5 dB from 44.1 to 48 kHz when that sample lies halfway between two, and nothing when it lies on one, as it always does from 48 to 96 kHz.
  The loudest sine stays as loud.

Exporting a set for each sample rate you play is still the way to get exactly what the measuring program designed, and the only way to have the top of a higher rate corrected.

## Differences from the original

- A file that is not where the `.cfg` says is looked for by name beside the `.cfg`, so paths from another computer do no harm.
- Filters may differ in length. This is reported, because linear-phase filters of different lengths put the speakers out of time.
- Delays are rounded to whole samples, about 0.02 ms at 48 kHz, and can be up to 10 s.
- Impulse responses must be WAV: 16, 24 or 32-bit PCM, or 32 or 64-bit float.
- A mask of `FF` is taken as 7.1 with side speakers if that is what the music has.
- Zipped sets, as Roon takes them, have to be unzipped first.
