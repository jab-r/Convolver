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
- a `.cfg` file that lists others, one `.cfg` or `.wav` per line: the first that fits is used,
- a folder: the one `.cfg` file in it that fits; it is an error if two do,
- a WAV file, whose channel *n* filters channel *n*.

A filter fits if its sample rate and its number of inputs are those of the music.
Filters are never resampled, so export one set for each sample rate you play.

## Differences from the original

- A file that is not where the `.cfg` says is looked for by name beside the `.cfg`, so paths from another computer do no harm.
- Filters may differ in length. This is reported, because linear-phase filters of different lengths put the speakers out of time.
- Delays are rounded to whole samples, about 0.02 ms at 48 kHz, and can be up to 10 s.
- Impulse responses must be WAV: 16, 24 or 32-bit PCM, or 32 or 64-bit float.
- A mask of `FF` is taken as 7.1 with side speakers if that is what the music has.
- Zipped sets, as Roon takes them, have to be unzipped first.
