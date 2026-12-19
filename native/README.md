# Native editor

The [Phase EQ](../README.md) editor without .NET, as one small program. **It changes your sound** on any output where the Phase engine is already set up. Elsewhere it is a preview. There is no installer yet.

```powershell
./native/Check.ps1 -Compiler 'C:\tools\zig\zig.exe' -Editor 'bin/eq/PhaseEQ.dll'
./bin/native/PhaseEQ.Native.exe
```

Use [Zig 0.15.2](https://ziglang.org/download/). Add `-X64` for Intel and AMD, which builds into `bin/native-x64`. `-Editor` is optional: it swaps files with a built C# editor and compares every byte. The checks use pretend devices and open a window briefly. Add `-Measure` to time drawing instead.

## Using it

- **Add a dot:** pull the line up or down. Right-click or Insert also works.
- **Remove a dot:** right-click it, or press Delete. Ctrl+Z brings it back.
- **Change a dot:** drag for loudness, Alt-drag for pitch, scroll for sharpness. Shift is finer. Double-click resets loudness. Click a number below the graph to type it.
- **Keyboard:** Tab moves between controls. Page Up and Page Down choose a dot and the arrow keys move it. B switches EQ on or off. Ctrl+1 and Ctrl+2 choose A or B.

It shares saved sounds with the C# editor. Use one of them at a time: each refuses to overwrite a change made by the other. It does not control Equalizer APO.

## The code

| File | Holds |
| --- | --- |
| [curve.h](curve.h) | The graph, its gestures and the automatic volume. Its line comes from the filters in the [audio engine](../audio/engine.h). |
| [library.h](library.h) | Saved sounds and the last session, in the C# editor's encrypted files. |
| [editor.h](editor.h) | Undo, A and B, switching devices and what the status line may claim. |
| [pc.h](pc.h), [pretend.h](pretend.h) | The real PC, and a pretend one that can fail on demand. |
| [app.cpp](app.cpp), [access.h](access.h) | The window, and what screen readers see. |

The window draws in software. The graphics card took up to 30 ms a frame, because each frame waited for the display, and used about 90 MB more memory.

Still to check on real hardware: an Intel or AMD PC, setup and removal from this window, switching between real devices, a full screen reader, and moving between monitors at different scales.
