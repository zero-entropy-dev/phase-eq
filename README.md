# Phase EQ

**A small, free equaliser for Windows.** Shape your sound on a graph, and every app on that device hears it. It needs no Equalizer APO, no .NET and nothing else installed. There is one installer for ARM64 and one for x64, each about 0.2 MB.

![Phase EQ shaping a pair of headphones: a curve with five dots, the bass and treble raised](app.png)

**[Download the 0.7.2 beta](https://github.com/zero-entropy-dev/phase-eq/releases/tag/0.7.2).** It has run every day on one ARM64 laptop, with Equalizer APO removed, through its speakers and Bluetooth headphones. It has not yet been tried on an Intel or AMD PC's sound hardware, so please [say how it went](https://github.com/zero-entropy-dev/phase-eq/issues). Uninstalling puts your sound back.

## What it does

- **Shape the sound:** pull the line to add a dot. Drag a dot to make that part louder or quieter, Alt-drag to move it, and scroll to make it wider or narrower. Right-click cancels.
- **Bass and treble:** pull either end of the line to raise or lower everything below or above a point.
- **Volume:** the bar beside the graph moves the whole curve, from −24 to +12 dB. A [limiter](audio/README.md#the-limiter) turns peaks down instead of letting them distort.
- **Compare:** **A** and **B** hold two versions. Switch between them while the music plays.
- **Headphone corrections:** paste Equalizer APO text, such as an [AutoEq](https://github.com/jaakkopasanen/AutoEq) correction, with Ctrl+V.
- **Every device:** speakers and each pair of headphones keep their own sound. Switching, in the app or in Windows, is instant once Phase is set up.
- **Stays on:** the sound keeps working after the window closes and after Windows restarts.
- **Keyboard:** Left and Right pick a dot, Up and Down change it. Point at **?** in the corner for the main shortcuts. Screen readers can read and change everything through Windows UI Automation. It has not yet been tried with a screen reader.

## What it changes on your PC

Phase EQ is its own Windows audio effect. Windows runs it, so the window can close. It affects every app on the device you set up.

1. The installer needs no administrator. It installs the app, then opens it.
2. The app offers to set up your devices. It says what will change. Windows asks for permission once, and sound stops for a moment.
3. The effect has no paid certificate, so Windows must be allowed to load unsigned audio effects (`DisableProtectedAudioDG`). That loosens a protection for every audio effect on the PC. The app explains this and asks first. **Saying no changes nothing.**
4. Uninstalling puts your original sound back, and that setting too, unless it was already on or another app needs it. Your saved sounds stay.

Phase never runs alongside Equalizer APO on one device. Setting up takes Equalizer APO off each device Phase uses, and uninstalling Phase puts it back.

## Inside the project

- [The app](native/README.md): Win32, Direct2D and DirectWrite in C++, with the audio effect inside it. It also covers the installer and how smooth drawing is.
- [The audio effect](audio/README.md): up to 16 filters, the volume, a limiter and short fades between sounds. It explains the tests, which measure the sound without touching a real device.
- [The older C# editor](#the-older-c-editor): the first version, kept for comparison.

Every change to `main` builds both installers on clean GitHub Windows machines, then installs, sets up and removes them for real. Those machines have no real speakers, so the sound itself is checked by the tests above.

When reporting an issue, include the Windows build, whether the PC is ARM64 or x64, the speakers or headphones, and the steps. Leave out device IDs and personal paths.

## The older C# editor

![The older C# editor with four dots](editor.png)

The first version needs the .NET 8 Desktop SDK. It can also control Equalizer APO. It shares saved sounds with the app, except sounds with a bass or treble end, or a volume above +6 dB, which it can't read.

```powershell
dotnet build Equaliser/PhaseEQ.csproj -c Release -o bin/eq
dotnet bin/eq/PhaseEQ.dll
```

`dotnet bin/eq/PhaseEQ.dll --test` checks it with pretend devices instead.

## Licence

Phase EQ is free software under the [GNU General Public License, version 3](LICENSE). You may use, change and share it, including for money. Anyone who passes on a copy, changed or not, must pass on its source under the same licence.
