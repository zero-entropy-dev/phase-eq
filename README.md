# Phase EQ

A free equaliser for all sound on Windows. Native x64 and ARM64, 0.2 MB, no Equalizer APO or .NET.

## Download

- **[Most PCs (Intel or AMD)](https://github.com/zero-entropy-dev/phase-eq/releases/download/0.7.4/PhaseEQ-0.7.4-x64.msi)**
- **[Windows on ARM (Snapdragon)](https://github.com/zero-entropy-dev/phase-eq/releases/download/0.7.4/PhaseEQ-0.7.4-arm64.msi)**

Not sure which? Look under **Settings › System › About › System type**.

Open the file. If Windows warns you, choose **More info**, then **Run anyway**. Then click **Set up**. Smart App Control blocks it if that's on.

It's a beta, tested on ARM but not yet on Intel or AMD. [Tell me how it went](https://github.com/zero-entropy-dev/phase-eq/issues/new?template=feedback.yml), good or bad. [What's new](https://github.com/zero-entropy-dev/phase-eq/releases)

![Phase EQ shaping a pair of headphones: a curve with six dots, the bass and treble raised, one dot picked with its width shaded, and a green light showing it's working](app.png)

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

## Licence

[GPL version 3](LICENSE).
