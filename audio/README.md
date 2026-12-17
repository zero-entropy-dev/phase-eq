# Native engine

[Phase EQ](../README.md) uses a Windows Audio Processing Object (APO). The editor prepares a curve and writes settings for the selected output. The [APO](apo.cpp) prepares filter coefficients outside the audio callback. The [DSP](engine.h) skips zero-gain filters and blends changes over 20 ms.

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

## System integration is experimental

The Windows Driver Kit is optional for the offline engine tests. Packaging uses [PackageLab.ps1](PackageLab.ps1) and a WDK tree under `obj/wdk/c`. See the [isolated virtual speaker trial](Guest.md) for the unsigned test packages.

**Keep the device experiments off everyday machines.** `Listen.ps1` and `Attach.ps1` are development tools for a specific existing audio configuration. They can replace system effects, interrupt playback and leave persistent changes. They require administrator approval. Do not weaken Windows audio protection to run them.
