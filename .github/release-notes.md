**A small, free equaliser for all sound on Windows.** No Equalizer APO or .NET needed.

## What's new

- **Your sound comes back with your device.** Windows can take headphones for new ones after you pair them again or use another USB port. Phase EQ now recognises them by name and puts their old sound back.
- **New devices are easier to set up.** When Windows switches to a device Phase EQ hasn't seen, the window goes there too and shows **Set up**.
- **Clearer device names.** A laptop's own speakers are now called **Laptop speakers**, Bluetooth devices go by their product name, and the list marks the one that's playing.

Installing 0.7.4 replaces older versions and keeps your sounds.

## Download

| Your PC | Installer |
| --- | --- |
| Most PCs (Intel or AMD) | **[PhaseEQ-0.7.4-x64.msi](https://github.com/zero-entropy-dev/phase-eq/releases/download/0.7.4/PhaseEQ-0.7.4-x64.msi)** |
| Windows on ARM (Snapdragon) | **[PhaseEQ-0.7.4-arm64.msi](https://github.com/zero-entropy-dev/phase-eq/releases/download/0.7.4/PhaseEQ-0.7.4-arm64.msi)** |

Not sure? Look under **Settings › System › About › System type**.

## Install

1. The installer isn't signed, so Windows warns about it. Choose **More info**, then **Run anyway**. If Smart App Control is on, Windows blocks it.
2. Phase EQ opens and offers to set up your devices.
3. Its audio effect isn't signed either, so it asks to let Windows load unsigned audio effects. This applies to every audio effect on the PC, not just Phase EQ. Saying no changes nothing.

Phase EQ takes over from Equalizer APO on the devices it uses. Uninstalling puts back your original sound, Equalizer APO and the Windows setting.

## Beta

Tested every day on an ARM64 laptop, through speakers and Bluetooth headphones. Not yet tried on Intel or AMD sound hardware. If you try it, [tell me how it went](https://github.com/zero-entropy-dev/phase-eq/issues/new?template=feedback.yml), good or bad.

`SHA256SUMS.txt` lists the installers' fingerprints. Free software under the GNU GPL, version 3. Source: this repository at tag `0.7.4`.
