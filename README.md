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
| Shape a band | Drag its dot vertically for loudness (gain), Alt-drag for pitch (frequency), scroll for sharpness (Q) |
| Make a precise change | Hold Shift or enter Hz, dB and Q directly |
| Compare two versions | **A** and **B**, or Ctrl+1 and Ctrl+2 |
| Reset a dot's loudness | Double-click it |
| Add or remove a dot | Use **+ Add dot** or right-click |
| Change the overall volume (preamp) | Open **Volume** at the top right. With the Phase engine a boost never lowers it, and a [limiter](audio/README.md#the-limiter) softens peaks that would distort. Equalizer APO has none, so there Auto ignores the first 3 dB of boost and takes back the rest. Very loud music can still clip by up to 3 dB |

## What changes your sound?

The top row names the device Phase is changing and says whether EQ is on. Click the **Device** button to see the connected Windows playback devices. A tick marks the one this window is changing. Click another to switch your sound and the window to it. Each device keeps its own curve, so a new one starts flat. If you pick a device in Windows, or headphones connect, the window follows.

Phase is set up on all your devices at once, including known ones that are unplugged. The first click on a device without Phase asks you, then Windows asks for permission and sound cuts out for a moment. After that, only a device Windows has never seen before asks again. A device that can't take Phase is left unchanged and doesn't hold up the others.

Picking a device, including the ticked one, makes it the Windows playback device once Phase is there. The device used for calls stays the same. Windows has no documented way to do this, so a future update could break it. Phase then asks you to pick the device in Windows. If sound is going elsewhere, the status line at the bottom of the window says so. That line also reports whether Phase is processing. **Remove Phase…** in the same list puts the original sound back on every device. Reopen the list to refresh, or run `dotnet bin/eq/PhaseEQ.dll --outputs` to check devices without opening a window.

The editor can preview curves and copy filters without an engine. On a configured output it can control [Equalizer APO](https://sourceforge.net/projects/equalizerapo/) or the native Phase engine. Edits can affect every app using that output and persist after the window closes. Turn **EQ off** before closing if you want the original sound.

**Building the editor does not install a system audio effect.** The native engine has processed live audio on one ARM64 laptop. Broader device support, restart, sleep and recovery still need testing. An [installer](native/README.md#the-installer) can be built from source but is not ready for everyday PCs.

## Inside the project

- [Editor](Equaliser/PhaseEQ.csproj) · WPF, a [custom curve display](EqCurve.cs), named presets and separate A/B drafts.
- [Audio engine](audio/engine.h) · Up to 16 bell and shelf filters, preamp, a limiter and short transitions between curves. Windows hosts the effect, so the editor can close.
- [Native editor](native/README.md) · The whole editor without .NET, and an installer that carries the engine. Built from source for now.
- [Native tests](audio/README.md) · Build the engine and measure its response without changing a playback device.

When reporting an issue, include the Windows build, CPU architecture, output model, audio engine and steps to reproduce. Leave out device IDs and personal paths.

## Licence

Phase EQ is free software under the [GNU General Public License, version 3](LICENSE). You may use, change and share it, including for money. Anyone who passes on a copy, changed or not, must pass on its source under the same licence.
