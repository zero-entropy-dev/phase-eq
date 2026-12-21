# The app

[Phase EQ](../README.md) as one small program, without .NET. **It changes your sound** on any output where the Phase engine is already set up. Elsewhere it is a preview until you choose **Set up**.

```powershell
./native/Check.ps1 -Compiler 'C:\tools\zig\zig.exe' -Headers 'C:\tools\aposdk' -Editor 'bin/eq/PhaseEQ.dll'
./bin/native/PhaseEQ.Native.exe
```

Use [Zig 0.15.2](https://ziglang.org/download/) and the [Windows headers](../audio/README.md#run-the-lab) the engine needs. Add `-X64` for Intel and AMD, which builds into `bin/native-x64`. `-Editor` is optional: it swaps files with a built C# editor and compares every byte. The checks use pretend devices and open a window briefly. Add `-Measure` to time drawing instead.

## Using it

- **Add a dot:** pull the line up or down. Right-click or Insert also works.
- **Remove a dot:** right-click it, or press Delete. Ctrl+Z brings it back.
- **Change a dot:** drag for loudness, Alt-drag for pitch, scroll for sharpness. Shift is finer. Double-click resets loudness. Click a number below the graph to type it.
- **All the bass or treble (shelves):** pull the left or right end of the line. Its dot stays at that end. Hold Alt and drag sideways to change where it starts. Right-clicking a dot can also turn it into one.
- **Volume:** drag the upright slider beside the graph. The whole graph moves with it, dots and all, and each dot keeps its own setting. It goes from −24 dB up to the top of the graph, +12 dB. It catches on 0, and a right-click returns there. Click its number to type. It is the EQ's own volume, not the Windows one.
- **Cancel:** right-click during a drag puts it back. Right-click also closes a menu, a question or a number box without changing anything.
- **See the most useful shortcuts:** point at the **?** in the bottom left corner, or press F1.
- **Boost freely:** the overall volume stays where you put it. [A limiter](../audio/README.md#the-limiter) softens peaks that would distort. **Copy sound as text** still lowers the volume to make room, because other programs may have no limiter.
- **Paste a sound:** copy the text of a headphone correction, such as one from [AutoEq](https://github.com/jaakkopasanen/AutoEq), then press Ctrl+V. Phase reads Equalizer APO's `Preamp` and `Filter` lines for bells and shelves. It refuses text it can't follow exactly and changes nothing. A volume that only made room for the boosts is left out, because the limiter does that here.
- **Rename or delete a saved sound:** right-click it in the list, or press Right on it.
- **Keyboard:** Tab moves between controls. Left and Right pick a dot, Up and Down change its loudness. With Alt held they change pitch and sharpness. Shift is finer. B switches EQ on or off. Ctrl+1 and Ctrl+2 choose A or B.

Phase draws its own menus, questions and tooltips inside the window. Only the title bar, Windows' permission prompt and the installer look like Windows.

It shares saved sounds with the C# editor. Use one of them at a time: each refuses to overwrite a change made by the other. The C# editor has no shelves and no volume above +6 dB, so sounds with either are kept in a second file it never opens. **Don't open a device that uses such a sound there:** the last session of each device is still shared. It does not control Equalizer APO.

## The installer

After the checks pass, `./native/Package.ps1` makes `bin/installer/PhaseEQ-arm64.msi`. Add `-X64` for the other one. Each is about 0.2 MB, works offline and needs nothing else. Building one installs nothing. **Installing, setup and removal pass on clean GitHub machines of both kinds, but those have no real sound device.** Real sound has been checked on one ARM64 laptop only, so 0.7.2 is released as a beta.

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
| [library.h](library.h) | Saved sounds and the last session, in the C# editor's encrypted files. Sounds that editor can't read get a file of their own. |
| [text.h](text.h) | Sounds as text, to copy and paste. |
| [menu.h](menu.h) | What is on a menu, where it goes and what the keys do. |
| [editor.h](editor.h) | Undo, A and B, switching devices and what the status line may claim. |
| [pc.h](pc.h), [pretend.h](pretend.h) | The real PC, and a pretend one that can fail on demand. |
| [setup.h](setup.h) | The engine carried inside, and the step that runs as administrator. |
| [app.cpp](app.cpp), [access.h](access.h) | The window, and what screen readers see. |
| [version.h](version.h) | The version, in one place. Raise it for every package that gets installed. |

## Smoothness

**On one ARM64 laptop, everything but resizing draws faster than 144 times a second, worst frame included.** That covers drags, the volume, menus, tips and the glow on a picked dot. A normal window takes about 1.5 ms a frame and a full screen of 1920 by 1200 about 2.2 ms. At 4K it averages about 200 a second, with a few frames in every hundred too slow for 144. No x64 PC has been timed, and other busy programs can still hold up a frame.

- The processor draws the window. The graphics card was no faster below 4K and used about 90 MB more memory.
- Don't clip text. It took 15 times as long as the words. Only the status line and a question's details need it.
- The glow waits for the display, because a timer stops near 64 a second. It reached every picture of a 60 Hz screen. No faster screen has been tried.
- Windows can take 100 ms to say what is playing, so the window doesn't ask while something moves.
- Timers wait while the mouse is busy. The sound is sent from the mouse's own messages too, or it would fall behind a fast drag.
- Resizing can drop below 60 on a large window. An empty window does the same here.

`-Measure` times all of this. It puts its window behind the others, where Windows saves power, so it asks for full speed first. Without that, every figure is several times worse. Run nothing else meanwhile.

Still to check on real hardware: an Intel or AMD PC, setup and removal from this window, switching between real devices, a full screen reader, and moving between monitors at different scales.
