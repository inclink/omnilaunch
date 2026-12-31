# Third-Party Notices and Component Licenses

OmniLaunch is an open-source custom HOME menu replacement for Nintendo Switch.
This distribution bundles and links components under distinct open-source licenses as described below.

---

## 1. Component-Specific Licensing Architecture

OmniLaunch combines software licensed under GNU General Public License version 3.0 (GPL-3.0-or-later) and GNU General Public License version 2.0 (GPL-2.0-only). Both full license texts are included in this distribution: `switch/OmniLaunch/LICENSE.txt` / `LICENSE` (GPLv3) and `switch/OmniLaunch/LICENSE-GPLv2.txt` / `LICENSE-GPLv2.txt` (GPLv2).

### Menu Application (`switch/OmniLaunch/bin/menu/main`)
- **Primary License:** GNU General Public License version 3.0 (GPL-3.0-or-later).
- **Scope:** The user-facing interactive launcher menu running as a Horizon OS application/applet (`010000000000100d`).
- **Bundled Subcomponents:** Includes the vendored `haze` USB MTP responder (`lib/haze`), licensed under GNU General Public License version 2.0 (GPL-2.0-only) from Atmosphère-NX.

### Prisma Overlay Applet (`switch/OmniLaunch/bin/overlay`)
- **License:** GNU General Public License version 3.0 (GPL-3.0-or-later).
- **Scope:** Prisma HOME's own overlay applet (`010000000000100c`): the volume bar and the power menu. Installed in `atmosphere/contents/010000000000100c` only when turned on in Settings.
- **Bundled Subcomponents:** stb_truetype and stb_image (Public Domain / MIT).

### Background Daemon Sysmodule (`atmosphere/contents/0100000000001000/exefs.nsp`)
- **License:** GNU General Public License version 2.0 (GPL-2.0-only).
- **Scope:** The persistent background system module managing process lifecycle, overrides, and hardware events.
- **Lineage:** Links statically against Atmosphère-libs (`libstratosphere.a`, GPL-2.0-only) and derives its Event Content Service (ECS) sysmodule architecture from uLaunch (Xortroll, GPL-2.0-only).

### Process Separation & Aggregation
- Under Horizon OS, the Menu application and the background Daemon sysmodule execute as separate, independent processes in distinct memory spaces, communicating exclusively through operating system Inter-Process Communication (IPC) services.
- Co-distribution of these independent components within this release package constitutes lawful aggregation under GPLv3 Section 5 and GPLv2 Section 2.
- Full corresponding source code and build recipes for all components are provided.

---

## 2. Upstream Projects and Core Lineage

### SwitchU
- **Author:** PoloNX and contributors
- **License:** GNU General Public License v3.0
- **Source:** https://github.com/PoloNX/SwitchU
- **Description:** OmniLaunch is based on SwitchU, retaining its daemon architecture, GridModel, lifecycle authority, and nxui UI engine.

### sLaunch
- **Author:** etonedemid
- **License:** GNU General Public License v3.0 / MIT
- **Source:** https://github.com/etonedemid/slaunch
- **Description:** 3D animated views (Flow, Shelf, XMB geometry) adapted into nxui with native Horizon OS event loop.

### HomeNX (CardsNX)
- **Author:** ad3333m and contributors
- **License:** GNU General Public License v3.0
- **Source:** https://github.com/ad3333m/homenx
- **Description:** Cards view concept, layout mathematics, and associated card icons (`romfs/icons/cards/`).

### uLaunch
- **Author:** Xortroll and contributors
- **License:** GNU General Public License v2.0 (GPL-2.0-only)
- **Source:** https://github.com/Xortroll/uLaunch
- **Description:** Upstream origin of the Atmosphère sysmodule and ECS content-serving architecture inherited via SwitchU.

---

## 3. Bundled Libraries and Toolchain

### Haze MTP Responder (`lib/haze`)
- **Copyright:** (c) 2020-2026 Atmosphère-NX (SciresM and contributors)
- **License:** GNU General Public License version 2.0 (GPL-2.0-only)
- **Source:** https://github.com/Atmosphere-NX/Atmosphere (adapted from `troposphere/haze`, tag 1.11.2)
- **Description:** USB MTP responder vendored for in-menu USB file transfer (`projects/sMenu/source/sl/menu/usb`).

### Hekate (`switch/OmniLaunch/bin/prisma-off.bin`, `prisma-on.bin`)
- **Copyright:** (c) 2018 naehrwert, (c) 2018-2026 CTCaer and contributors
- **License:** GNU General Public License version 2.0 (GPL-2.0-only)
- **Source:** https://github.com/CTCaer/hekate (commit 9bd664520bfb9a82c49924168b3120cf83678780), with the files of `projects/rescue` in this repository, also under GPL-2.0
- **Description:** Start-up, display and card code of two small separate programs that Hekate opens to start the console without Prisma HOME, or to put it back. Not linked with the menu.

### Atmosphère Libraries (libstratosphere, libvapours)
- **Copyright:** (c) 2018-2026 Atmosphère-NX (SciresM, TuxSH, and contributors)
- **License:** GNU General Public License version 2.0 (GPL-2.0-only)
- **Pinned Revision:** `82f1553c4c7e68364f7e630b1c68f2aee8681dee`
- **Source:** https://github.com/Atmosphere-NX/Atmosphere

### stb_image
- **Author:** Sean Barrett and contributors
- **License:** Public Domain / MIT
- **Source:** https://github.com/nothings/stb

### stb_truetype (Prisma overlay, `projects/overlay/src/third_party`)
- **Author:** Sean Barrett / RAD Game Tools and contributors
- **Version:** v1.28
- **License:** Public Domain / MIT
- **Source:** https://github.com/nothings/stb

### deko3d
- **Author:** FinCS, devkitPro contributors
- **Version:** v0.5.0
- **License:** zlib/libpng license
- **Source:** https://github.com/devkitPro/deko3d

### libnx
- **Author:** devkitPro contributors (WinterMute, fincs, yellows8, plutoo, et al.)
- **License:** ISC License / Public Domain / zlib
- **Source:** https://github.com/switchbrew/libnx

### Nagare, `ps3xmbwave` (the PS3 waves)
- **Path:** `projects/menu/src/cards/Ps3Wave.{hpp,cpp}`, `Ps3Flakes.cpp`, `Ps3WaveData.inc`, `Ps3Background.{hpp,cpp}`, `shaders/ps3_*.glsl`
- **Source:** https://github.com/bungholesurfers/Nagare, folder `ps3xmbwave/`, ported to C++ and deko3d. Nothing else of that project is used, and no file of the console's firmware is included.
- **Copyright:** (c) 2025 Mart, (c) 2026 Fran
- **License:** MIT License:

  Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

  The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

---

## 4. Fonts

### DejaVu Sans
- **Copyright:** (c) 2003 Bitstream, Inc. All Rights Reserved. Bitstream Vera is a trademark of Bitstream, Inc.
- **Glyphs Copyright:** (c) 2006 Tavmjong Bah (Arev Fonts). All Rights Reserved.
- **DejaVu Changes:** Public Domain.
- **License:** Bitstream Vera License + Arev License (reproduced in `fonts/DejaVu-LICENSE.txt`).
- **Official site:** https://dejavu-fonts.github.io/

### Noto Emoji
- **Copyright:** (c) 2013 Google LLC
- **License:** SIL Open Font License, Version 1.1 (reproduced in `fonts/NotoEmoji-OFL.txt`).
- **Official site:** https://github.com/googlefonts/noto-emoji

### Switch Icons
- **Copyright:** (c) 2026 PoloNX / SwitchU contributors
- **License:** GNU General Public License v3.0

---

## 5. Data and External Services

### GameTDB (Titles DataBase)
- **Data:** `romfs/data/gametdb.tsv` (offline index of game title IDs and titles)
- **Terms:** Used in accordance with GameTDB developer terms (https://www.gametdb.com/Main/FAQ).
- **Notice:** OmniLaunch uses an offline index of titles for localized game identification and title matching. OmniLaunch does not redistribute third-party game cover art; cover artwork is retrieved on-demand by users from online services or loaded from local SD storage.

### libretro thumbnails (name index)
- **Data:** `romfs/data/thumbs/*.tsv` (picture names per system) and `romfs/data/arcade_art.tsv` (arcade set names joined to titles and picture names), built by `tools/make_rom_art_index.py` from the file lists of https://github.com/libretro-thumbnails and the game lists of FinalBurn Neo and MAME 2003-Plus.
- **Notice:** Names only. No pictures or ROMs are included; pictures are retrieved on demand from those repositories or loaded from local SD storage.

### Graphics packs (NX-IPS-romfs-compilation)
- **Data:** `romfs/data/patches.tsv`, built by `tools/make_patch_index.py` from the `.ips` patches of https://github.com/ChanseyIsTheBest/NX-IPS-romfs-compilation. It has only the numbers each patch writes; no game code or files.
- **License:** MIT:

```
MIT License

Copyright (c) 2025 cucholix

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### switch-cheats-db (version list)
- **Source:** https://github.com/HamletDuFromage/switch-cheats-db. Read on demand from its page to know the build of each version of a game; not distributed with OmniLaunch.

### Mozilla Root CA Certificates
- **Path:** `romfs/certs/`
- **Notice:** Bundled root CA certificates (ISRG Root X1/X2, Google Trust Services GTS Root R1/R3/R4, GlobalSign Root R3, USERTrust RSA/ECC, Sectigo Public Server Authentication Root R46/E46, DigiCert Global Root G2) sourced from the Mozilla Root Certificate Program and HomeNX. Used only as a fallback for secure HTTPS communication when console system certificates fail.

### USB Loader NX and Atmosphère modules
- **Path:** `romfs/usbmodule/ams_mitm.kip`, `romfs/usbmodule/loader.kip`
- **Sources:** USB Loader NX v1.4.0 (https://github.com/NedcloarBR/USB-Loader-NX), Atmosphère 1.12.2 (https://github.com/Atmosphere-NX/Atmosphere) and Xenosphere (https://github.com/aks796/xenosphere), with the patches and build workflows in branch `usbloader-xenosphere` of this repository (`tools/usbloader/`, `.github/workflows/usbloader-mitm.yml`, `.github/workflows/usbloader-loader.yml`).
- **License:** GNU General Public License v2.0. Separate programs, only distributed together with OmniLaunch.

### Prisma DS (melonDS)
- **Path:** `switch/OmniLaunch/bin/prisma-ds.nro` of each release, built by `projects/ds/build.sh`.
- **Sources:** melonDS for Switch (https://github.com/ArcDelta/melonDS, commit 831b7c7; Arisotura, Hydr8gon, RSDuck, Gheovgos and contributors) with `projects/ds/prisma-ds.patch`. **License:** GNU General Public License v3.0.
- **Open DS BIOS** (inside that patch, `src/FreeBIOS.h`): Copyright (c) 2013, Gilead Kutnick, BSD 2-Clause (reproduced in that file). No Nintendo BIOS or firmware is included.

### Cachalote (not included)
- **Author:** Olmectron
- **License:** European Union Public Licence 1.2 (EUPL-1.2)
- **Source:** https://github.com/Olmectron/cachalote
- **Description:** Plays the owner's own GameCube, Wii and Wii U games. Prisma HOME downloads the author's release the first time one is opened; it is a separate program and is never part of this package.

### Toronja Loader (not included)
- **Author:** Olmectron
- **License:** European Union Public Licence 1.2 (EUPL-1.2)
- **Source:** https://github.com/Olmectron/toronja-loader
- **Description:** Plays the owner's own Nintendo 3DS games. Prisma HOME downloads the author's release the first time one is opened; it is a separate program and is never part of this package.

### Prisma TV (TsVitch)
- **Path:** `switch/PrismaTV/PrismaTV.nro` of each release, built by `projects/tv/build.sh`.
- **Sources:** TsVitch (https://github.com/giovannimirulla/tsvitch, commit 8965bfd) with `projects/tv/prisma-tv.patch`, and FFmpeg 6.1 with the Switch patches of wiliwili and `projects/tv/ffmpeg/`. **License:** GNU General Public License v3.0.

---

## 6. Media and Assets

### Classic Icons
- **Copyright:** (c) 2026 Natã Carvalho (`ncarvalho99`)
- **License:** GNU General Public License v3.0

### Audio Clearance Notice
- Confirmed proprietary Nintendo Wii U sound recordings and background tracks have been excluded from this public distribution.
- Audio playback for UI sound effects and background music is optional and customizable: users may place compatible audio tracks in `sdmc:/config/OmniLaunch/music` or install custom sound presets via themes.
