# Phase EQ

**A small, free equaliser for Windows.** Shape your sound on a graph, and every app on that device hears it. No Equalizer APO, no .NET, nothing else to install. One installer for x64 and one for ARM64, about 0.2 MB each.

![Phase EQ shaping a pair of headphones: a curve with five dots, the bass and treble raised](app.png)

**[Download the 0.7.2 beta](https://github.com/zero-entropy-dev/phase-eq/releases/tag/0.7.2).** It runs every day on an ARM64 laptop but hasn't been tried on Intel or AMD sound hardware yet, so please [say how it went](https://github.com/zero-entropy-dev/phase-eq/issues). Uninstalling puts your sound back.

## What it does

- **Shape:** pull the line to add a dot. Drag a dot up or down, Alt-drag to move it, scroll to make it wider or narrower. Right-click cancels.
- **Bass and treble:** pull either end of the line.
- **Volume:** the bar beside the graph moves the whole curve, from −24 to +12 dB. A [limiter](audio/README.md#the-limiter) stops peaks distorting.
- **A and B:** keep two versions and switch while the music plays.
- **Headphone corrections:** paste Equalizer APO text, such as an [AutoEq](https://github.com/jaakkopasanen/AutoEq) correction, with Ctrl+V.
- **Every device** keeps its own sound, and switching is instant.
- **Stays on** after the window closes and after Windows restarts.

## What it changes

Phase EQ adds its own audio effect to Windows. The app asks before setting up your devices, and Windows asks for permission once.

The effect isn't signed, so Windows must be allowed to load unsigned audio effects. That applies to every audio effect on the PC. The app explains this and asks first, and saying no changes nothing.

On devices that use Equalizer APO, Phase takes its place. Uninstalling puts back your original sound, Equalizer APO and the Windows setting.

## Building it

- [The app](native/README.md): building, the installer and the controls.
- [The audio engine](audio/README.md): the filters, the limiter and the tests.

Every change builds both installers on clean GitHub Windows machines, then installs, sets up and removes them for real.

When reporting an issue, include your Windows version, whether the PC is x64 or ARM64, your speakers or headphones, and the steps. Leave out device IDs and personal paths.

## Licence

Free software under the [GNU General Public License, version 3](LICENSE).
