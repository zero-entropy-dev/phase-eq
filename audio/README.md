# The audio engine

[Phase EQ](../README.md)'s sound runs inside Windows as an audio effect (an APO), so it keeps working with the window closed. [apo.cpp](apo.cpp) talks to Windows. [engine.h](engine.h) has the filters: up to 16 bells and shelves, the volume, a limiter and 20 ms fades between sounds.

## Building and testing

Use PowerShell 7, the .NET 8 SDK, [Zig 0.15.2](https://ziglang.org/download/), and these four of [Microsoft's Windows headers](https://github.com/microsoft/win32metadata/tree/main/generation/WinSDK/RecompiledIdlHeaders/um) in one folder: `audioenginebaseapo.h`, `audiomediatype.h`, `audioengineextensionapo.h` and `mmdeviceapi.h`.

```powershell
./audio/Check.ps1 -Compiler 'C:\tools\zig\zig.exe' -Headers 'C:\tools\aposdk'
```

Add `-X64` for Intel and AMD. The tests use made-up devices and generated sound, and install and play nothing. Each filter is measured against a second tone outside it, so a plain drop in volume can't pass as EQ.

## The limiter

When a boost pushes loud music past full scale, the limiter turns it down just enough instead of letting it distort. It works on all channels together and adds no delay. Flat sound passes through untouched.

On a made-up loud mix at +12 dB, its distortion stayed 25 dB below the music, against 10 dB for plain clipping. Loud music can't get much louder: that mix gained only 3.5 dB. Quiet music gets the whole boost. [check.cpp](check.cpp) prints these figures.

## The saved sound

Each device stores its sound as bytes: `PEQ1`, the number of dots, the volume, then pitch, loudness and width for each dot. If any dot is a shelf, it starts `PEQ2` and ends with one byte per dot for its kind. Engines before 0.7 ignore `PEQ2`, and engines before 0.7.2 ignore a volume above +6 dB, so the app updates the engine first.

## Setup

The app runs [Attach.ps1](Attach.ps1) as administrator, from a folder only administrators can change. It puts Phase in each device's stream effect slot and leaves the maker's other effects alone. Where Equalizer APO runs, Phase takes its place. One undo record in `%ProgramData%\Phase EQ` is written before anything changes, so undo can recover from a crash at any step. It puts Equalizer APO back, or the maker's effect if Equalizer APO has since gone. `-AllowUnsigned` turns on the Windows setting for unsigned effects, and the app passes it only after asking. Undo turns the setting off again unless it was already on or something else needs it. [TestAttach.ps1](TestAttach.ps1) rehearses all of this on a made-up device.

Setup leaves a device unchanged if enhancements are off, it has no effect settings, its effects are chained in a way setup doesn't handle, or Equalizer APO is only partly set up there.

Real sound has been checked on one ARM64 laptop's speakers and Bluetooth headphones. Run `Attach.ps1` and `Listen.ps1` by hand only on a test PC.
