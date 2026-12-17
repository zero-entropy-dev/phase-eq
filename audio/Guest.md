# Phase EQ · unsigned Windows test kit

This kit is for an isolated, disposable Windows 11 guest with PowerShell 7.2 or later. No setup program runs automatically. The two driver catalogs are unsigned. Never install this kit on a working PC. It contains no Windows image, certificate or SYSVAD base driver.

## Before a device trial

Use a clean [Microsoft SYSVAD](https://github.com/microsoft/Windows-driver-samples/tree/main/audio/sysvad) componentized base with its internal speaker active. Omit the sample extension and APO. Use the kit matching the guest OS architecture. Disable host audio redirection in the guest configuration and take a recoverable checkpoint. Keep the guest isolated from host files.

For an optional private COM and synthetic audio check from the extracted kit, run these commands only in the guest. They do not play a sound or install a driver.

```powershell
Push-Location ./activation
try {
    ./CheckAudio.exe --activation
    if ($LASTEXITCODE) { throw 'Private activation failed' }
    ./CheckAudio.exe ./eq-check.peq
    if ($LASTEXITCODE) { throw 'Audio checks failed' }
    ./Trial.exe --offline
    if ($LASTEXITCODE) { throw 'Offline audio meter failed' }
} finally { Pop-Location }
```

## Read-only device checks

The following commands are separate checkpoints. None installs or removes anything. Run them at the indicated stages from the kit directory.

1. Before staging, run `$before = ./Guest.ps1 -Stage Before`. Keep it across guest restarts with `$before | Export-Clixml -Depth 8 -Path ./before.xml`. A baseline only identifies a test target. It does not authorize installation or establish catalog trust.
2. Stop until both matching packages have been signed and verified for the guest. If any INF or DLL changes, rebuild and recapture the baseline. The component and extension are separate packages.
3. After an authorized test installation, run `./Guest.ps1 -Stage Attached -Baseline (Import-Clixml ./before.xml)`. Record both published INF names. This compares package and endpoint registration. Separately verify audio engine loading, real notification delivery, bypass, restart and reconnect.
4. After removing the recorded Phase extension and then its component, run `./Guest.ps1 -Stage Removed -Baseline (Import-Clixml ./before.xml)`. Check normal operation of the base device as well. If anything differs, preserve the report and restore the guest checkpoint.

Capture a fresh baseline with this kit. The trial requires a clean test speaker first, then Phase alone in the mode effect slot with both Default and Media modes. An explicit enhancements block, a second effect or Phase on a different output stops the test. The comparison covers render endpoint states and effect settings, plus published OEM INF names and hashes. Only the recorded signal can verify processing.

## Optional rendering between steps 3 and 4

Only in the checkpointed guest with host audio redirection off, enable SYSVAD host render file saving in the base sample and locate its `Audio_Samples\Sysvad` directory. [SYSVAD loopback](https://learn.microsoft.com/en-us/samples/microsoft/windows-driver-samples/sysvad-virtual-audio-device-driver-sample/) synthesizes its own tone. Use the [driver's host stream file](https://github.com/microsoft/Windows-driver-samples/blob/main/audio/sysvad/savedata.cpp) instead. Stop other guest audio. Require a clean flat Phase profile and enabled audio enhancements.

Run `./Guest.ps1 -Stage Attached -Baseline (Import-Clixml ./before.xml) -RenderFolder $folder` with that directory. This opt-in test sends six seconds of audio to the checked virtual speaker and changes its Phase profile. It requires exactly one new or updated STREAM_HOST WAV. The driver may overwrite an earlier recording, so preserve evidence between trials. If anything fails, check for a flat profile and restore the guest checkpoint if uncertain.

Look for 0, −3, −9, −3 and 0 dB at 1 kHz relative to the run’s reference tone on both front channels. Keep each WAV and reported hash before the next run. A pass establishes the measured response during one stream, not the identity of the loaded DLL or the behavior of the Windows master switch.

## Editor and persistence trial

Only between steps 3 and 4 in the same isolated guest, with the same SYSVAD recording setup. The editor needs the matching architecture’s .NET 8 Desktop Runtime. Use the script, not the DLL directly. Stop on any failure. These commands opt into changes on the checked speaker; no default-output fallback.

1. From flat, run `./Guest.ps1 -Stage Attached -Baseline (Import-Clixml ./before.xml) -Editor -RenderFolder $folder`. This time the standalone editor’s A/B and power handlers drive the stream offscreen. Require the same five measured levels as the direct trial and a return to flat.
2. Run `./Guest.ps1 -Stage Attached -Baseline (Import-Clixml ./before.xml) -Editor` for interactive editing. It opens without writing, checks the stored profile against the endpoint-specific draft and leaves the selected profile in place on exit. Start with Flat and Auto preamp. Change only the 1 kHz point to −9 dB and Q 4. Leave EQ on. Close normally. A matching profile on exit is a settings check only.
3. With the editor closed, run `./Guest.ps1 -Stage Attached -Baseline (Import-Clixml ./before.xml) -AfterExit -RenderFolder $folder`. This opens a new stream without writing any profile. Require the exact ten-band profile before and after playback and a sustained −9 dB relative cut in both front channels. Preserve the capture, restart the guest, restore `$folder` and repeat **before** opening any editor.
4. Reopen with `-Editor` alone. Confirm the same curve, bypass it, close and reopen to confirm bypass. Select Flat, close and verify the direct trial again. Separately verify the loaded effect, Windows enhancements switch and removal. If a profile or draft is inconsistent, stop and restore the guest checkpoint; do not overwrite an unknown curve.
