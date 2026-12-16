# CLAUDE.md

Guidance for Claude Code when working in this repository.

## What this repo is

The room correction convolver for AOImmersive (https://github.com/jab-r/AOImmersive), whose `ravenna-tx` is to link it.
See `README.md`, and `docs/aoimmersive.md` for how the two fit together.

## Rules

- The library needs only the C++17 standard library and the unmodified `third_party/pocketfft`, and must build on Linux and macOS.
- Filters come from measurement programs as WAV + CFG. Measuring rooms and designing filters are out of scope.
- What is not filtered stays bit for bit. Round to 24 bits once, at the end.
- Channels are matched by speaker name wherever names are known; `.cfg` files count in WAV order.
- Say what has and has not been verified, and back figures with `make check` or `make bench`.

## Style

Same as AOImmersive: K&R braces, 4-space indent, `#pragma once`, one sentence per line in Markdown, and its copyright header on every source file.
Commits: imperative mood, 72-character subject, no attribution or co-author lines.

## Checks

```sh
make check
make bench
make BUILD=build/asan CXXFLAGS="-O1 -g -fsanitize=address,undefined" LDFLAGS="-fsanitize=address,undefined" check
```
