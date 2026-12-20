# Releases and profiles

## Pre-release downloads

The [CI pre-release](https://github.com/ngagesdk/ngage-emu/releases/tag/continuous-integration) provides the latest successful Windows x64 profile-guided build from `main`. It is not an official release and contains no firmware or games.

Extract the binary zip and run `ngage-emu.exe`. The Visual C++ x64 Redistributable may be required.

The source zip contains the project source and the patched AaruFormat source used for that build. Build it with the source-directory override described in [BUILD.md](BUILD.md). SDL3 and SDL3_net are fetched separately at pinned versions.

`ngage-emu-device.zip` contains the N-Gage programs from `device/`, one folder each with its README: `ngbench.exe` with its test files, `ngfill.exe`, `ngpeek.exe` and `ngrescue.mdl`. CI builds them with the Linux package of the ngage-toolchain release named by `NGAGESDK_RELEASE` in the workflow, checked against `NGAGESDK_SHA256`. To move to a newer toolchain release, update both values.
