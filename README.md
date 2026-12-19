# ngage-emu

[![Continuous Integration](https://github.com/ngagesdk/ngage-emu/actions/workflows/continuous-integration.yml/badge.svg)](https://github.com/ngagesdk/ngage-emu/actions/workflows/continuous-integration.yml)

A Nokia N-Gage emulator for the NEM-4 model, running Symbian OS 6.1 / Series 60 v1. It boots the genuine system ROM on an emulated ARM processor and emulates the phone hardware underneath.

[![Screenshot PTG](https://raw.githubusercontent.com/ngagesdk/ngage-emu/main/media/screenshot-ptg.png)](https://raw.githubusercontent.com/ngagesdk/ngage-emu/main/media/screenshot-ptg.png?raw=true "Screenshot PTG")

## Download

Download the [CI pre-release](https://github.com/ngagesdk/ngage-emu/releases/tag/continuous-integration) for the latest Windows x64 build. Extract the archive and run `ngage-emu.exe`.

The Windows Visual C++ Redistributable may be required.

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
ngage-emu run                         # empty temporary memory card
ngage-emu run <folder-or-zip>         # memory card made from a folder or zip
ngage-emu run <card.aaruf>            # AaruFormat memory card image
```

See [Running and using ngage-emu](docs/USAGE.md) for command-line options, controls, applications, memory cards, sound, GDB, and troubleshooting.

## Documentation

- [Build guide](docs/BUILD.md)
- [Usage guide](docs/USAGE.md)
- [Releases](docs/RELEASING.md)
- [Architecture](docs/ARCHITECTURE.md)
- [Accuracy and limitations](docs/ACCURACY.md)
- [NEM-4 hardware facts](docs/HARDWARE.md)
- [Known issues](docs/KNOWN-ISSUES.md)
- [Pulse analysis](docs/PULSE.md)

## License

Copyright 2026 Michael Fitzmayer. Released under the MIT license. See [LICENSE.md](LICENSE.md).

[![Co-created with AI](https://madebyhuman.iamjarl.com/badges/co-created-white.svg)](https://madebyhuman.iamjarl.com)
