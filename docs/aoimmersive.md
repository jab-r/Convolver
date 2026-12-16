<!--
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
ALL RIGHTS RESERVED
-->
# Using it in AOImmersive

Nothing here is written yet.
It is based on `ravenna-tx` at commit `5243f81`.

## Where it goes

`send_stream()` in `sender/src/tx.cpp` makes each 1 ms packet just before it is due, and restarts the streams if it falls 20 ms behind.
Filtering does not belong there.
`player` decodes up to eight seconds ahead on its own thread, and starts to play with two seconds in hand.
There the size of a block does not matter much, as long as it stays well under those two seconds.

The order has to be: decode, fold down, filter, round to 24 bits, buffer.
Today the fold-down (`mixer::run`) comes after the buffer and does its own rounding, so for a filtered album it moves to the player's thread and hands over double-precision samples.
Without a filter nothing changes, and the streams stay bit for bit as they are.

## Channel order

This is the easiest thing to get wrong.
A `.cfg` file counts channels in WAV order, in which the rear pair comes **before** the side pair.
`ravenna-tx` streams have the sides first.
Channels therefore have to be matched by speaker name, or the side and rear corrections are swapped without any error.

| Channel | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| 7.1 WAV and `.cfg` | L | R | C | LFE | Lrs | Rrs | Lss | Rss |
| `ravenna-tx` | L | R | C | LFE | Lss | Rss | Lrs | Rrs |

The WAV speaker mask has no middle heights (Ltm, Rtm), so for 9.1.6 and 7.1.6 there is no standard order.
The room file has to state it:

```
correction: filters/room.cfg
correction-order: L R C LFE Lrs Rrs Lss Rss Ltf Rtf Ltr Rtr
```

## Other points

- **Level.** The fold-down and the filters must share one `headroom`, worked out from both together.
  It must apply to every album, also one that needs no fold-down.
- **Between tracks** the filter runs on, so albums stay gapless.
  After the last track it has to be fed silence until its tail has been sent.
- **DoP** has to be detected, and sent unfiltered or refused.
- **More outputs than speakers**, for a second subwoofer or an active crossover, would need streams that no layout has today.
- **Live sound**, such as the virtual sound card planned for the Mac, needs small blocks and filters with little delay of their own.
  A linear-phase filter of 65,536 taps delays 48 kHz sound by 0.68 s, whatever the processor.
