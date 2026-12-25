# The app

[Phase EQ](../README.md) as one small Win32 program, drawn with Direct2D, with the [audio engine](../audio/README.md) inside.

## Building

```powershell
./native/Check.ps1 -Compiler 'C:\tools\zig\zig.exe' -Headers 'C:\tools\aposdk'
./native/Package.ps1
```

Use [Zig 0.15.2](https://ziglang.org/download/) and the [Windows headers](../audio/README.md#building-and-testing) the engine needs. `Check.ps1` tests everything on pretend devices and opens a window briefly. `Package.ps1` then makes `bin/installer/PhaseEQ-arm64.msi`. Add `-X64` to both for Intel and AMD. Add `-Measure` to `Check.ps1` to time drawing instead.

## Controls

- **Add a dot:** pull the line, right-click it, or press Insert.
- **Remove a dot:** right-click it, or press Delete. Ctrl+Z undoes.
- **Change a dot:** drag up or down for loudness, sideways for pitch, and scroll for width. The pitch holds until the mouse has clearly gone sideways. While a dot is in use, a shaded strip shows how much of the sound it moves. Shift is finer. Click a number below the graph to type it.
- **Bass and treble:** pull either end of the line. Dragging sideways moves where it starts.
- **Volume:** drag the bar beside the graph, and the whole curve moves with it. Right-click returns it to 0.
- **Cancel:** right-click during a drag, or in a menu or box.
- **Paste EQ settings,** or Ctrl+V, reads Equalizer APO `Preamp` and `Filter` lines. A dot beyond Phase's limits moves to the nearest one, and it says so. Text it can't read changes nothing.
- **The light** beside the device name is green while Phase shapes the sound, grey while it waits for something to play, and amber when something needs a look. The line at the bottom only speaks up then.
- **Flat:** one click sets the version you're on back to zero. Undo brings the sound and its name back.
- **Devices** that are switched off or unplugged stay in the menu, greyed out, if they have a sound of their own. A new one shows **Set up** when Windows switches to it. If Windows takes an old device for a new one, such as after pairing again, it gets its old sound back.
- **The window** opens where you left it, at the same size. If that screen has gone, it moves to one that's there.
- **Updates:** the device menu has **Check for updates**. It reads GitHub's public list of releases and opens the download page if there is a newer one. Phase never goes online otherwise.
- **Keyboard:** Tab goes through the dots from left to right, then on to the buttons. End, then Tab, skips the dots. Up and Down change loudness, Left and Right change pitch, and [ and ] make a dot narrower or wider. B turns EQ on or off, and Ctrl+1 and Ctrl+2 pick A or B. F1, or pointing at **?**, lists the shortcuts.

## Installing

The installer needs no administrator. The app asks before setting up your devices, and again before turning on the Windows setting for unsigned audio effects. A newer version offers to update the engine the same way. If another program turns that setting off, the EQ button says **Fix**.

Uninstalling puts the original sound and the Windows setting back first. If it can't, the app stays so you can try again. Saved sounds stay in `%LOCALAPPDATA%\Phase`. If setup fails, its log is in `%ProgramFiles%\Phase EQ Setup`.

[TestInstall.ps1](TestInstall.ps1) installs, sets up, removes and uninstalls for real on GitHub's throwaway machines, through [this workflow](../.github/workflows/installer.yml). Those machines have no real speakers.

## Releasing

Raise the version in [version.h](version.h), update the [release notes](../.github/release-notes.md), then push a tag with that version, such as `0.7.3`. GitHub builds both installers, tests them as above and publishes the same files. If anything fails, nothing is published.

## The code

| File | Holds |
| --- | --- |
| [curve.h](curve.h) | The graph, its gestures and the volume |
| [library.h](library.h) | Saved sounds, the last session and the window's place |
| [text.h](text.h) | Sounds as text, to copy and paste |
| [menu.h](menu.h) | Menus and keys |
| [editor.h](editor.h) | Undo, A and B, and switching devices |
| [pc.h](pc.h), [pretend.h](pretend.h) | The real PC, and a pretend one for tests |
| [setup.h](setup.h) | The engine inside, and the step that runs as administrator |
| [app.cpp](app.cpp), [access.h](access.h) | The window, and what screen readers see |
| [version.h](version.h) | The version. Raise it for every installed package |

On an ARM64 laptop a full-screen frame takes about 2 ms, fast enough for 144 Hz everywhere but while resizing. No x64 PC has been timed.
