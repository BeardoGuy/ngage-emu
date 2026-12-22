# ngage-emu

[![Continuous Integration](https://github.com/ngagesdk/ngage-emu/actions/workflows/continuous-integration.yml/badge.svg)](https://github.com/ngagesdk/ngage-emu/actions/workflows/continuous-integration.yml)

A Nokia N-Gage emulator for the NEM-4 model, running Symbian OS 6.1 / Series 60 v1. It boots the genuine system ROM on an emulated ARM processor and emulates the phone hardware underneath.

[![Screenshot PTG](https://raw.githubusercontent.com/ngagesdk/ngage-emu/main/media/screenshot-ptg.png)](https://raw.githubusercontent.com/ngagesdk/ngage-emu/main/media/screenshot-ptg.png?raw=true "Screenshot PTG")

## Status

It boots to the home screen and runs games from a memory card.

| Part | Status |
| --- | --- |
| ARM9 processor (ARM, Thumb, MMU) | Done; cycle counts measured on a real N-Gage |
| Caches, write buffer, RAM and flash timing | Done; measured on a real N-Gage |
| Timers and interrupts | Done |
| Screen | Works |
| Keypad | Works |
| Memory card (MMC) | Works |
| Audio DSP and sound | Works; ring tone volume is a guess |
| SIM card | A made-up test card |
| Phone network (cellular DSP) | Simulated cell: signal shows, data connections work and can reach the Internet; no calls or SMS |
| Bluetooth | Stand-in, or a host Bluetooth controller passed through; the module's own firmware is being brought up |
| Battery, charger, power sensors | Fixed values |

Details: [Accuracy and limitations](docs/ACCURACY.md) and [Known issues](docs/KNOWN-ISSUES.md).

## Download

Download the [CI pre-release](https://github.com/ngagesdk/ngage-emu/releases/tag/continuous-integration) for the latest build:

- Windows x64: extract `ngage-emu-windows-x64-pgo.zip` and run `ngage-emu.exe`. The Visual C++ Redistributable may be required.
- macOS 11 or newer, Apple silicon and Intel: extract `ngage-emu-macos-universal.zip` and open `ngage-emu.app`. The application is not notarized by Apple, so macOS refuses the first start: go to System Settings, Privacy & Security, and choose Open Anyway.

The same pre-release has the N-Gage programs from `device/` built for the phone, one zip each: `ngbench.zip`, `ngfill.zip`, `ngpeek.zip`, `ngrescue.zip` and `ngromdump.zip`.

## Build

Requirements:

- CMake 3.16 or newer (3.21 or newer for presets)
- A C99 compiler
- Git
- Ninja, or Visual Studio's CMake generator

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build
```

For a Visual Studio Release build:

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release
```

See [Building the project](docs/BUILD.md) for presets, Windows clang-cl builds, dependencies, and profile-guided builds.

## Install firmware

Obtain the official firmware package for the device you want to emulate:

| File | Role | MD5 |
|---|---|---|
| `nem440.3c1` | MCU | `90c1f921fd833c45a3c8434dd4fbd14b` |
| `nem440.326` | Language pack | `ca1d2e809b2eced4fb2ebfabdc006563` |
| `E403A400H450.USB` | Audio DSP firmware | `fdc81bed746245621f1e4cb677aac589` |

```sh
ngage-emu install <folder-containing-firmware>
ngage-emu info
```

This project does not include firmware or games.

## Run

```sh
ngage-emu                             # install firmware if needed, then run
ngage-emu run                         # empty temporary memory card
ngage-emu run <folder-or-zip>         # memory card made from a folder or zip
ngage-emu run <card.aaruf>            # AaruFormat memory card image
```

See [Running and using ngage-emu](docs/USAGE.md) for command-line options (on macOS, the command is `ngage-emu.app/Contents/MacOS/ngage-emu`), controls, applications, memory cards, sound, GDB, and troubleshooting.

## Phone tools

Python tools in [tools/ngflash](tools/ngflash/README.md) for a real NEM-4 on a Twister (UFS3) box:

| Tool | Does |
|---|---|
| `ngflash.py` | flash firmware, `format` drive C:, read `msid`/`faid`, restart in `normal` mode, `diag` how far the phone starts |
| `ngdump.py` | read the phone's PM and drive C:; `cdrive` makes a clean C: from the emulator |
| `fwtool.py` | unpack and repack firmware files, extract and rebuild drive Z: |
| `romdump.py` | rebuild a phone's firmware from what [ngromdump](device/ngromdump/README.md) copied to its memory card, with no flash writes and no box |

ngflash and ngdump show short steps and progress on screen; `-v` shows every detail, which their log files always keep. See [Flashing](docs/FLASHING.md).

A phone stuck at a white screen because its drive C: will not mount can be revived with a clean C: that the emulator formats: see [A phone with a white screen](tools/ngflash/README.md#a-phone-with-a-white-screen).

## Documentation

- [Build guide](docs/BUILD.md)
- [Usage guide](docs/USAGE.md)
- [Keypad codes](docs/CODES.md)
- [Releases](docs/RELEASING.md)
- [Architecture](docs/ARCHITECTURE.md)
- [Accuracy and limitations](docs/ACCURACY.md)
- [NEM-4 hardware facts](docs/HARDWARE.md)
- [Flashing and the ngflash recovery tool](docs/FLASHING.md)
- [Known issues](docs/KNOWN-ISSUES.md)
- [Pulse analysis](docs/PULSE.md)

## Credits

- **RazvanG** did the initial research into how the ECP, the copy protection of some N-Gage games, works. The FeatureLab research note, "N-Gage FeatureLab: ECP MMC ID Token Recovery", showed how a game's memory card token is recovered from the game's own files, and RazvanG's review of the integration here explained how a game reads and checks that token. The emulator's support for ECP-protected games is built on this work.

## License

Copyright 2026 Michael Fitzmayer. Released under the MIT license. See [LICENSE.md](LICENSE.md).

[![Co-created with AI](https://madebyhuman.iamjarl.com/badges/co-created-white.svg)](https://madebyhuman.iamjarl.com)
