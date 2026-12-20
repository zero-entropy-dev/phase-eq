# Native editor

The [Phase EQ](../README.md) editor without .NET, as one small program. **It changes your sound** on any output where the Phase engine is already set up. Elsewhere it is a preview until you choose **Set up**.

```powershell
./native/Check.ps1 -Compiler 'C:\tools\zig\zig.exe' -Headers 'C:\tools\aposdk' -Editor 'bin/eq/PhaseEQ.dll'
./bin/native/PhaseEQ.Native.exe
```

Use [Zig 0.15.2](https://ziglang.org/download/) and the [Windows headers](../audio/README.md#run-the-lab) the engine needs. Add `-X64` for Intel and AMD, which builds into `bin/native-x64`. `-Editor` is optional: it swaps files with a built C# editor and compares every byte. The checks use pretend devices and open a window briefly. Add `-Measure` to time drawing instead.

## Using it

- **Add a dot:** pull the line up or down. Right-click or Insert also works.
- **Remove a dot:** right-click it, or press Delete. Ctrl+Z brings it back.
- **Change a dot:** drag for loudness, Alt-drag for pitch, scroll for sharpness. Shift is finer. Double-click resets loudness. Click a number below the graph to type it.
- **Boost freely:** the overall volume stays where you put it. [A limiter](../audio/README.md#the-limiter) softens peaks that would distort. **Copy as text** still lowers the volume to make room, because other programs may have no limiter.
- **Keyboard:** Tab moves between controls. Left and Right pick a dot, Up and Down change its loudness. With Alt held they change pitch and sharpness. Shift is finer. B switches EQ on or off. Ctrl+1 and Ctrl+2 choose A or B.

It shares saved sounds with the C# editor. Use one of them at a time: each refuses to overwrite a change made by the other. It does not control Equalizer APO.

## The installer

After the checks pass, `./native/Package.ps1` makes `bin/installer/PhaseEQ-arm64.msi`. Add `-X64` for the other one. Each is about 0.2 MB, works offline and needs nothing else. Building one installs nothing. **Installing, setup and removal pass on clean GitHub machines of both kinds, but those have no real sound device. Don’t give it to anyone yet.**

1. The app installs for one person, without asking for an administrator. Then it opens.
2. The app offers to set up the engine. It says what will change, and Windows asks for permission once.
3. The engine has no paid certificate. If Windows still blocks such effects, the app explains that setting and asks before changing it for the whole PC. Saying no changes nothing.
4. A later version offers to update the engine the same way. Saved sounds stay.
5. Removing another EQ can turn that Windows setting off again. The EQ button then says **Fix**, and asks before turning it back on.

Uninstalling puts the original sound and the Windows setting back first, then removes the app. The setting stays if it was already on or another app needs it. If the sound can’t be put back, or you say no, the app stays so you can try again. Saved sounds stay in `%LOCALAPPDATA%\Phase`. If setup fails, its log is in `%ProgramFiles%\Phase EQ Setup`.

The engine and [its setup script](../audio/Attach.ps1) travel inside the program. The step Windows asks about copies them to a folder only administrators can change and runs them from there.

[TestInstall.ps1](TestInstall.ps1) does all of this for real on a made-up output. It only runs on GitHub’s throwaway machines, through [this workflow](../.github/workflows/installer.yml). Windows forgets the made-up output when its audio restarts, so the test checks the output’s settings before a restart. It can’t show that sound is processed.

## The code

| File | Holds |
| --- | --- |
| [curve.h](curve.h) | The graph, its gestures and the overall volume. Its line comes from the filters in the [audio engine](../audio/engine.h). |
| [library.h](library.h) | Saved sounds and the last session, in the C# editor's encrypted files. |
| [editor.h](editor.h) | Undo, A and B, switching devices and what the status line may claim. |
| [pc.h](pc.h), [pretend.h](pretend.h) | The real PC, and a pretend one that can fail on demand. |
| [setup.h](setup.h) | The engine carried inside, and the step that runs as administrator. |
| [app.cpp](app.cpp), [access.h](access.h) | The window, and what screen readers see. |

The window draws in software. The graphics card took up to 30 ms a frame, because each frame waited for the display, and used about 90 MB more memory.

Still to check on real hardware: an Intel or AMD PC, setup and removal from this window, switching between real devices, a full screen reader, and moving between monitors at different scales.
