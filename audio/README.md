# Native engine

[Phase EQ](../README.md) uses a Windows Audio Processing Object (APO). The editor prepares a curve and writes settings for the selected output. The [APO](apo.cpp) prepares filter coefficients outside the audio callback. The [DSP](engine.h) skips zero-gain filters, blends changes over 20 ms and catches peaks that would distort.

## Run the lab

Use Windows, PowerShell 7, the .NET 8 Desktop SDK and [Zig 0.15.2](https://ziglang.org/download/). Supply a directory containing Microsoft's [Windows SDK headers](https://github.com/microsoft/win32metadata/tree/main/generation/WinSDK/RecompiledIdlHeaders/um) for `audioenginebaseapo.h`, `audiomediatype.h`, `audioengineextensionapo.h` and `mmdeviceapi.h`.

From the repository root, set the two example paths to match your toolchain.

```powershell
$compiler = 'C:\tools\zig\zig.exe'
$headers = 'C:\tools\aposdk'
./audio/Check.ps1 -Compiler $compiler -Headers $headers -X64
```

Omit `-X64` for native ARM64. The command builds the editor, effect and test hosts. It exercises simulated devices, temporary settings and generated audio. It does not install the engine or start playback. [TestGuest.ps1](TestGuest.ps1) also runs separately without a guest.

The tests check a 1 kHz adjustment against a higher reference tone. If the whole signal gets quieter, the reference moves too. This catches a gain change masquerading as a working filter.

## The limiter

A boost can push loud music past full scale, where Windows cuts the tops off. The limiter in [engine.h](engine.h) turns the sound down just enough instead, on all channels together. It holds for 25 ms, then recovers over about 150 ms. It adds no delay, so the first instant of a peak is still bent.

It only works after a curve. Flat sound passes through bit for bit, even if an app sends it too loud.

On a made-up loud mix with +6 dB of bass, the limiter's distortion was 35 dB below the music. Plain clipping was 17 dB below. **It can't make loud music louder.** That mix came out about 4 dB quieter on average than the full boost would be. With 6 dB of space left in the music, almost the whole boost came through.

The volume goes up to +12 dB from 0.7.2. Another made-up loud mix, with a drum, came out 3.4 dB louder at +6 and only 3.5 dB louder at +12. The change to its sound stayed 25 dB below the music, against 10 dB for plain clipping at +12. Quiet sound gets the whole boost. [check.cpp](check.cpp) prints these figures. Nobody has judged +12 by ear yet.

## The sound it reads

Phase stores a sound as bytes on the output: `PEQ1`, the number of dots, the volume, then pitch, loudness and sharpness for each dot. If any dot is a shelf, the bytes start with `PEQ2` and end with one more byte per dot for its kind. **An engine from before 0.7 ignores `PEQ2` and keeps its last sound**, so the app has to update the engine first. An engine from before 0.7.2 does the same with a volume above +6 dB. Shelves use the standard cookbook formulas and are half-way up at their own pitch, which Equalizer APO's text format calls `LSC` and `HSC`.

## System integration is experimental

The Windows Driver Kit is optional for the offline engine tests. Packaging uses [PackageLab.ps1](PackageLab.ps1) and a WDK tree under `obj/wdk/c`. See the [isolated virtual speaker trial](Guest.md) for the unsigned test packages.

**Keep the device experiments off everyday machines.** `Listen.ps1` and `Attach.ps1` are development tools. They can replace system effects, interrupt playback and leave persistent changes. They require administrator approval. Do not weaken Windows audio protection to run them.

`Attach.ps1` does not need Equalizer APO. It puts Phase in the output's stream effect slot and leaves the maker's later effects alone. If Equalizer APO already runs on that output, Phase takes its place and the maker's last effect returns to its own slot. That slot is emptied if Equalizer APO recorded it as empty. Undo restores the earlier values, or empties a slot that was empty. If Equalizer APO has been uninstalled since, Undo leaves the maker's effects there instead and says so. [TestAttach.ps1](TestAttach.ps1) rehearses all three cases on a made-up output.

`-Stage Attach` starts with one output. `-Stage Add -RestartAudio` then covers every other output that can take Phase, connected or not, with one break in the sound. It skips the hands-free half of Bluetooth headsets. Name one with `-Endpoint` if it must succeed. An output that fails is put back and the others carry on. One undo record lists every output and is written before each one changes, so Undo recovers a crash at any step. Switching outputs afterwards changes no setup. The editor runs only the copy of this script beside the engine, where administrators alone can change it. Adding has registered Phase on several real outputs of one ARM64 laptop, all previously set up with Equalizer APO. Undo has put them all back on that laptop, with Equalizer APO still installed.

Setup without Equalizer APO has run on one ARM64 laptop. On its speakers, Phase matched the same steps made in the test sound within 0.03 dB. **Headphones and x64 hardware have not been tried that way.**

`-Stage Setup` is what the [installed app](../native/README.md#the-installer) runs. It attaches, adds the other outputs, or updates the engine, whichever is needed. `-AllowUnsigned` lets it turn on the Windows setting for unsigned effects. The app passes that only after asking. Undo puts the old value back, unless something else changed it or another unsigned effect needs it. `-Forget` also removes Phase's own notes.

Undo acts as an administrator on its record in `%ProgramData%\Phase EQ`. Windows lets anyone create files there, so setup closes that folder to everyone else, and refuses a folder or record that an administrator didn't make.

Setup refuses an output, without changing it, when:

- Windows does not accept unsigned audio effects and `-AllowUnsigned` is missing, or enhancements are off.
- The output chains several effects per slot, uses only the older effect slots or has no effect settings.
- Equalizer APO is only partly set up there, or did not record the maker's last effect.
