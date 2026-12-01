# kaiHEN改変

kaiHEN改変 is a homebrew environment and minimal custom firmware for Switch 2.

This is the [SeanHeuc/kaihen](https://github.com/SeanHeuc/kaihen) fork used by [Civ-Autoloader](https://github.com/SeanHeuc/civ-autoloader). My fork should bring cutting-edge and proven features to people.

## What this fork changes

Compared with upstream kaiHEN:

- **Also supports Switch 1 / Switch 2 Edition hbmenu launch:** holding R on a 64-bit Switch 1 game, or on a Switch 2 Edition that runs as one, opens hbmenu through nx-hbloader as the game's `rtld`. No donor package is built and no game code is copied to the SD card. A 32-bit Switch 1 game cannot start homebrew menu.
- **Whole RomFS, for better gaming:** LayeredFS can use a whole `romfs.bin` and an optional layer, for tools that run a game from SD card files such as nx2-layered and nx2-flow.

## Upstream sources

- Included the rtld Switch 1 R launch from unmerged PR [ouncebrew/kaihen#36](https://github.com/ouncebrew/kaihen/pull/36). This fork fixed and tested it.
- Whole RomFS enhancements from [Olmectron's fork](https://github.com/Olmectron/kaihen).

## Whole RomFS (nx2 fork)

In `sdmc:/kaihen/contents/<folder-id>/`:

| File | Effect |
| --- | --- |
| `romfs.whole` | Empty. `romfs.bin` becomes the game's whole RomFS, in place of the installed one. A folder without it is unchanged. |
| `romfs.layer.bin` | Optional, with `romfs.whole`: a second RomFS image laid over `romfs.bin`. |
| `romfs/` | Loose files, as always; with `romfs.whole` they lie over both images. |
| `exefs/main.npdm.srs.<8 hex digits>` | Empty. The title's own `main.npdm` is served with its system resource size (the word at 0x14 of its META header) set to that hexadecimal value, in bytes. |

A normal LayeredFS view keeps one range per overlaid file; a whole game of many files (186,808 in one case) did not fit the 6 MiB of view space. The whole-RomFS view maps every read of the installed RomFS to `romfs.bin`, so it needs one range. The system resource size fixes a game that asks for more than the title keeps (16 MiB asked, none kept).

Olmectron tested the whole RomFS on a Switch 2 with kaiHEN 20261128.1: a version-0 game loaded a version-2 RomFS of 186,808 files through `romfs.whole`, and R still opened hbmenu. The layer passed the host check; the system resource size was tried on the autoloader branch. The changes are marked `(nx2 fork)` in the code; the host check is `make -C layeredfs whole-test`.

## Installing and going back

Only HEN changes: replace `sdmc:/kaihen/bin/hen/main` with `hen/build/main` (keep a copy of the original), update `sdmc:/kaihen/system.json` to the same version, and restart the console. To go back, put the original back and restart. The bootstrap writes HEN's package from `main` at each start; nothing is installed to the system.

Use the HEN of the branch whose base matches the card's RO and bootstrap. This branch is built for 20261130.1; a HEN from another base can start and run games but R may not open hbmenu.

## Building

HEN, against the libounce of the release it replaces (20261130.1 lists libounce `20261127-1`):

```sh
make -C hen LIBOUNCE=/path/to/libounce-20261127
```

The fork keeps HEN's segments where its base has them (text from 0, read-only data from `0x3b000`, data from `0x4d000`). Two changed objects are built with `-Os` (`FORK_SIZE_FLAGS` / `FORK_OBJECTS` in `hen/Makefile`); the build stops if the segments move (`make -C hen check-layout`; `FORK_LAYOUT=any` skips it).

Full project, with the Switch 2 devkit installed:

```sh
make
```

This builds RO (`ro/build/main`), HEN (`hen/build/main`), the bootstrap (`bootstrap/build/bootstrap.bin`) and libkaihen (`libkaihen/build/`). `make LIBOUNCE=DIR` builds against another libounce.

With Docker (or Podman), in the devkit's image:

```sh
docker build --output out .
docker build --build-arg RELEASE=1 --output out .
```

The release writes `out/kaiHEN.zip`; its `sdcard/` folder is the SD card. `bootstrap.bin` is read by the acquisition tool and does not go on the SD card. The host tests are `sh hen/test.sh` and `sh ro/test.sh`.

## Warning

It's still a work in progress, and might have bugs.

We allow full access to the system, including the system NAND. A malicious homebrew might write to your Switch 2 and brick it forever, so be warned.

## Components

- `ro/`: an `ldr:ro` service. It maps NROs into its clients' processes, publishes JIT code for them, and gives initialized clients a session with HEN.
- `bootstrap/`: the startup program. It starts HEN and the plugins, hands them the sessions they keep, and connects RO to HEN.
- `hen/`: HEN service. It starts the homebrew loader when a native game is opened with R held, gives each program its own session on an SM proxy, and serves the homebrew interface. See `hen/README.md`.
- `layeredfs/`: game mods from the SD card. HEN installs it into the FS process when it starts. See `layeredfs/README.md`.
- `libkaihen/`: kaiHEN's homebrew API, with added JIT support.
- `common/`: code and protocol definitions.

## Starting Homebrew Menu/HEN

HEN is started from various acquisition tools available for Switch 2. Run a native game by holding R. The second launch and onwards will open hbmenu. Holding R on a 64-bit Switch 1 game, a Switch 2 Edition (Switch 1 + 2 bundled) game, or a Switch 2 native game opens hbmenu. A 32-bit Switch 1 game cannot start homebrew menu.

## Mods

kaiHEN loads game mods from the SD card, in a layout like Atmosphère's LayeredFS. See [`layeredfs/README.md`](layeredfs/README.md).

## Developing homebrew

See the devkit repository, [ouncebrew/ounce-devkit](https://github.com/ouncebrew/ounce-devkit), to build homebrew. Existing Switch 1 homebrew that uses libnx and OpenGL or Vulkan can be compiled for Switch 2 with it.

Homebrew and plugins are allowed access to all system modules fs can access, so a large number of them.

## License

Copyright (c) 2026 kaiHEN contributors.

kaiHEN is licensed under the GNU General Public License, version 2 only (GPL-2.0-only, `LICENSE`), with the exemption below. `libkaihen/` is ISC.

Each file names its license in an SPDX header.

Exemptions:

- [Nintendo](https://github.com/Nintendo) is exempt from GPLv2 licensing and may (at its option) instead license any source code authored for the kaiHEN project under the Zero-Clause BSD license.

Contributions to kaiHEN are accepted under these terms: GPL-2.0-only with this exemption, or the permissive license of the part they change.

Thanks to

- Olmectron for the whole-RomFS work and the nx2 integration.
- All kaiHEN改変 private beta testers.
- r/switch2hacks discord for a place to do and share research.
