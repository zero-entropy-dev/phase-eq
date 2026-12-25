# Phase EQ

A free equaliser for all sound on Windows. Native x64 and ARM64, 0.2 MB, no Equalizer APO or .NET.

## Download

- **[Most PCs (Intel or AMD)](https://github.com/zero-entropy-dev/phase-eq/releases/download/0.8.0/PhaseEQ-0.8.0-x64.msi)**
- **[Windows on ARM (Snapdragon)](https://github.com/zero-entropy-dev/phase-eq/releases/download/0.8.0/PhaseEQ-0.8.0-arm64.msi)**

Not sure which? Look under **Settings › System › About › System type**.

Open the file. If Windows warns you, choose **More info**, then **Run anyway**. Then click **Set up**. Smart App Control blocks it if that's on.

It's a beta, tested on ARM but not yet on Intel or AMD. [Tell me how it went](https://github.com/zero-entropy-dev/phase-eq/issues/new?template=feedback.yml), good or bad. [What's new](https://github.com/zero-entropy-dev/phase-eq/releases)

![Phase EQ shaping a pair of headphones: a curve with six dots, the bass and treble raised, one dot picked, and a green light showing it's working](app.png)

## Features

- **Works on all your sound:** music, games, films and the browser.
- **Shape sound by dragging dots** on one clear graph, and hear it as you move.
- **Every device keeps its own sound.** Headphones, speakers and Bluetooth each remember theirs.
- **Compare two versions** while the music plays.
- **Boosts without the crackle.** A built-in [limiter](audio/README.md#the-limiter) catches peaks that would distort.
- **Close it and it keeps working,** even after a restart.
- **Tiny, free and open source.** No account, no ads, no tracking, and it works offline.

## Before you install

It's unsigned, so it asks to let Windows load unsigned audio effects (all of them, not just Phase). It replaces Equalizer APO where that's installed. Uninstalling undoes both.

## Build

[The app](native/README.md) and [the audio engine](audio/README.md). Every change is built, installed and removed on clean GitHub Windows machines.

## Licence

[GPL version 3](LICENSE).
