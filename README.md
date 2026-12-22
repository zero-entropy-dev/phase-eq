# Phase EQ

A free equaliser for all sound on Windows. Native x64 and ARM64, 0.2 MB, no Equalizer APO or .NET.

![Phase EQ shaping a pair of headphones: a curve with six dots, the bass and treble raised, one dot picked with its width shaded, and a green light showing it's working](app.png)

**[Download the beta](https://github.com/zero-entropy-dev/phase-eq/releases)** · Tested on ARM64, not yet on Intel or AMD. [Say how it went](https://github.com/zero-entropy-dev/phase-eq/issues).

## Use

- Alt-drag moves a dot, scrolling widens it, right-click cancels.
- The side bar sets volume, −24 to +12 dB, with a [limiter](audio/README.md#the-limiter).
- A and B: keep two versions and switch while music plays.
- Ctrl+V pastes Equalizer APO text, such as an [AutoEq](https://github.com/jaakkopasanen/AutoEq) correction.
- Each device keeps its own sound. It stays on after closing and restarting.
- It only goes online when you click **Check for updates**.

## Before you install

It's unsigned, so it asks to let Windows load unsigned audio effects (all of them, not just Phase). It replaces Equalizer APO where that's installed. Uninstalling undoes both.

## Build

[The app](native/README.md) and [the audio engine](audio/README.md). Every change is built, installed and removed on clean GitHub Windows machines.

Reporting an issue? Include your Windows version, x64 or ARM64, and your speakers or headphones.

## Licence

[GPL version 3](LICENSE).
