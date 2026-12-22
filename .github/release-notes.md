**A small, free equaliser for all sound on Windows.** No Equalizer APO or .NET needed.

## What's new

- **See how wide a dot is.** A shaded strip shows how much of the sound the selected dot moves, and it follows as you scroll. Shift makes it finer.
- **Flat button.** One click sets everything back to zero, and Undo brings your sound back.
- **The window opens where you left it**, at the same size (#1).
- **Devices that are switched off** stay in the menu, greyed out, if you've made a sound for them.
- **Check for updates** in the device menu. It asks GitHub only when you click it. Phase EQ never goes online otherwise.
- **A working light** beside the device name: green while Phase shapes the sound, grey while it waits for something to play, amber when something needs a look.
- **A quieter window.** The line at the bottom only speaks up when something needs attention.
- The EQ button says **EQ off** instead of "EQ flat", and the volume number only shows once you've moved it.

Installing 0.7.3 replaces 0.7.2 and keeps your sounds.

## Download

| Your PC | Installer |
| --- | --- |
| Most PCs (Intel or AMD) | **PhaseEQ-0.7.3-x64.msi** |
| Windows on ARM (Snapdragon) | **PhaseEQ-0.7.3-arm64.msi** |

Not sure? Look under **Settings › System › About › System type**.

## Install

1. The installer isn't signed, so Windows warns about it. Choose **More info**, then **Run anyway**. If Smart App Control is on, Windows blocks it.
2. Phase EQ opens and offers to set up your devices.
3. Its audio effect isn't signed either, so it asks to let Windows load unsigned audio effects. This applies to every audio effect on the PC, not just Phase EQ. Saying no changes nothing.

Phase EQ takes over from Equalizer APO on the devices it uses. Uninstalling puts back your original sound, Equalizer APO and the Windows setting.

## Beta

Tested every day on an ARM64 laptop, through speakers and Bluetooth headphones. Not yet tried on Intel or AMD sound hardware. If you try it, [say how it went](https://github.com/zero-entropy-dev/phase-eq/issues): your PC, your speakers or headphones, and whether the sound changed.

`SHA256SUMS.txt` lists the installers' fingerprints. Free software under the GNU GPL, version 3. Source: this repository at tag `0.7.3`.
