5D2 OpenGate
============

Open gate (full-sensor 3:2) video in Canon's own H.264 on the **Canon EOS 5D
Mark II, firmware 2.1.2**. A minimal, single-purpose build based on
[Magic Lantern](https://www.magiclantern.fm/).

No raw video: the camera records normal 8-bit H.264 .MOV files.

![Menu screen (captured in the emulator)](doc/opengate-menu.png)

> **Use at your own risk.** This is a personal, experimental project that
> patches how the camera processes video. It can crash the camera and could in
> principle damage it. No warranty. It is not an official Magic Lantern build:
> please do not ask the Magic Lantern team for support with it.

What it does
------------

In 1080p movie mode the 5D2 already reads its sensor at 1872x1240 (3:2), then
crops it to 16:9 before encoding. This build keeps all 1240 rows and scales
them into the 1920x1080 frame.

- **Open Gate** (on by default): records the whole 3:2 area.
- **3:2 LiveView guide** (always on with Open Gate): removes Canon's 16:9 mask
  and marks the corners of the recorded frame. Built-in LCD only.
- **Bitrate** fixed at CBR 1.5x Canon's default. Use a fast card.
- **One-button menu**: press TRASH to open it, SET to turn Open Gate on or off,
  TRASH to close. Leave and re-enter LiveView to apply a change.

Only the 1920x1080 modes are affected.

### Desqueeze in post

The file is **1920x1080, squeezed vertically**, with no aspect ratio metadata.
Stretch the height by **1240/1053 = 1.178**, which gives about 1920x1272.
In DaVinci Resolve, set the clip's Y scale to 1.178 (and use a taller timeline
if you want to keep the extra rows).

Status
------

| Feature | Tested on |
|---|---|
| Open Gate recording | camera |
| 3:2 LiveView guide | camera (top bar flickers briefly when recording starts) |
| Fixed CBR 1.5x and one-button menu, as built here | emulator only |

The emulator has no LiveView or recording. Long takes, audio at the higher
bitrate and external monitors have not been tested systematically.

Build
-----

Needs the [Arm GNU toolchain](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads)
(`arm-none-eabi`, tested with 13.3), Python 3 with `docutils`, and `make`.
The helper script was written for macOS:

    ARM_BINPATH=/path/to/arm-gnu-toolchain/bin ./build-5d2.sh

The result is `platform/5D2.212/build/magiclantern.zip`.

Install
-----

These are the usual Magic Lantern steps. Check that the camera runs Canon
firmware **2.1.2** first.

1. Format the card in the camera.
2. Unzip `magiclantern.zip` into the root of the card.
3. If the camera has never run Magic Lantern: set the mode dial to M and run
   "Firmware Ver." in Canon's menu to load `ML-SETUP.FIR`, then follow the
   on-screen instructions.
4. Restart the camera. A "5D2 OpenGate" splash screen confirms it loaded.

Emulator and research notes
---------------------------

- [qemu/README.md](qemu/README.md): running the build in qemu-eos on Apple
  Silicon (in Spanish). You need ROM dumps from your own camera; they are not
  included and must not be shared.
- [research/NOTES.md](research/NOTES.md): the image path registers and how the
  patch was derived (in Spanish).
- The patch itself is in [src/opengate.c](src/opengate.c).

Credits and license
-------------------

All the groundwork is Magic Lantern's. This fork comes from
[reticulatedpines/magiclantern_simplified](https://github.com/reticulatedpines/magiclantern_simplified);
its history is preserved here. Licensed under the GPL, like Magic Lantern: see
[COPYING](COPYING).

The changes in this fork were developed with AI assistance (Claude). Magic
Lantern has its own [LLM policy](LLM_POLICY.md) for contributions; this code is
not submitted upstream.
