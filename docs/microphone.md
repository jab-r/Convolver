<!--
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
ALL RIGHTS RESERVED
-->
# Choosing a microphone

Convolver does not measure rooms, but the filters it plays are only as good as the measurement behind them.
This page suggests a microphone to use with a measurement program such as [REW](https://www.roomeqwizard.com/).

**Status:** these are recommendations from published specifications, manuals and reviews, read in December 2026.
None of these microphones has been tried with this project.

## Which one

| You | Microphone | Why |
|---|---|---|
| Most people | [miniDSP UMIK-2](https://www.minidsp.com/products/acoustic-measurement/umik-2) | USB, so no audio interface is needed. Records at up to 192 kHz, and one review found it [about 10 dB quieter](https://archimago.blogspot.com/2026/01/minidsp-umik-2-measurement-microphone.html) than the UMIK-1. |
| On a tight budget | [miniDSP UMIK-1](https://www.minidsp.com/products/acoustic-measurement/umik-1) | Also USB. Records at 48 kHz only, which still covers the audible range. |
| Have an audio interface, or need the most dependable timing between many speakers | [iSEMcon EMX-7150](https://rationalacoustics.com/products/isemcon-emx-7150) | XLR, so the interface can also carry a wired timing reference. Needs phantom power, a spare input and a spare output. |

Each comes with calibration data measured for that one microphone.

## Calibration file

Download the file for your microphone's serial number and load it in the measurement program.
For the UMIKs, miniDSP [offers two](https://support.minidsp.com/support/solutions/articles/47000681537-where-is-my-umik-1-2-calibration-file-):

| Microphone points at | File | Use for |
|---|---|---|
| The ceiling | the one ending in `_90deg.txt` | Surround and Atmos: ear-level speakers all reach it from the side |
| The speakers | the one without | Stereo |

They differ at high frequencies, so the wrong one gives the wrong treble.
With the microphone pointing up, sound from height speakers arrives nearer to its axis than the 90° file assumes, so be wary of correcting their top octaves.

For the EMX-7150 we found no mention of a 90° file; ask before buying it for surround.

## Timing between speakers

Filters that also align the speakers in time need measurements that share a timing reference.

- **USB microphone:** use REW's [acoustic timing reference](https://www.roomeqwizard.com/help/help_en-GB/html/makingmeasurements.html), a short high-frequency sweep from one speaker before each measurement.
  That speaker needs a tweeter, so it cannot be the subwoofer, and REW cannot then average several sweeps.
- **XLR microphone:** a cable from a spare output to a spare input of the interface does the same job without depending on a speaker.

Either way, leave the microphone and the reference speaker where they are while measuring every speaker from that position.
Measure one speaker twice and check that the delays agree; some people report [unsteady results](https://www.avnirvana.com/threads/inconsistent-acoustic-timing-reference-using-umik-1.14612/latest) with USB microphones.

## Exporting the filters

Export one set for each sample rate you play.
Without one for the rate of the music, a set for another rate is resampled, but only an exported set is exactly what the measuring program designed; see [`filters.md`](filters.md).
The microphone's own rate does not limit this: filters from a 48 kHz measurement can be exported at 96 kHz.
Nothing above 24 kHz was measured in that case, so leave that range uncorrected.
