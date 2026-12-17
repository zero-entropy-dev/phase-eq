# Phase EQ

**A compact parametric equaliser for Windows.** Shape a curve with the mouse, fine-tune it by number, then switch between two versions while the music plays.

![Phase EQ editor with four bands and the selected filter drawn beneath the combined curve](editor.png)

Phase EQ is free to use. This early source release includes the standalone C# editor and an experimental C++ engine for Windows on ARM64 and x64.

## Try the editor

On Windows with the .NET 8 Desktop SDK, run these commands from the repository root.

```powershell
dotnet build Equaliser/PhaseEQ.csproj -c Release -o bin/eq
dotnet bin/eq/PhaseEQ.dll
```

For an isolated UI check, use `dotnet bin/eq/PhaseEQ.dll --test` instead of launching the editor. The test uses temporary profiles and simulated settings.

| To | Use |
| --- | --- |
| Shape a band | Drag vertically for gain, Alt-drag for frequency, scroll for width |
| Make a precise change | Hold Shift or enter Hz, dB and Q directly |
| Compare two curves | Ctrl+1 and Ctrl+2 |
| Reset a band's gain | Double-click its point |
| Add or remove a band | Use **+ Band** or right-click a point |

## What changes your sound?

Open **Outputs** beside A/B for a read-only snapshot of Windows playback devices. **Windows default** and **Editing** can differ if you switch devices while the editor is open. **Phase attached** describes registration. The main status line reports processing. Reopen the list to refresh, or run `dotnet bin/eq/PhaseEQ.dll --outputs` to check devices without opening a window.

The editor can preview curves and copy filters without an engine. On a configured output it can control [Equalizer APO](https://sourceforge.net/projects/equalizerapo/) or the native Phase engine. Edits can affect every app using that output and persist after the window closes. Use the power button to bypass EQ before closing if you want the original sound.

**Building the editor does not install a system audio effect.** The native engine has processed live audio on one ARM64 laptop. Broader device support, restart, sleep and recovery still need testing. There is no general-purpose native installer in this release.

## Inside the project

- [Editor](Equaliser/PhaseEQ.csproj) · WPF, a [custom curve display](EqCurve.cs), named presets and separate A/B drafts.
- [Audio engine](audio/engine.h) · Up to 16 bell filters, preamp and short transitions between curves. Windows hosts the effect, so the editor can close.
- [Native tests](audio/README.md) · Build the engine and measure its response without changing a playback device.

When reporting an issue, include the Windows build, CPU architecture, output model, audio engine and steps to reproduce. Leave out device IDs and personal paths.
