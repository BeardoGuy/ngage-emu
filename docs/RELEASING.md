# Releases and profiles

## Pre-release downloads

The [CI pre-release](https://github.com/ngagesdk/ngage-emu/releases/tag/continuous-integration) provides the latest successful Windows x64 profile-guided build from `main`. It is not an official release and contains no firmware or games.

Extract the binary zip and run `ngage-emu.exe`. The Visual C++ x64 Redistributable may be required.

The source zip contains the project source and the patched AaruFormat source used for that build. Build it with the source-directory override described in [BUILD.md](BUILD.md). SDL3 and SDL3_net are fetched separately at pinned versions.
