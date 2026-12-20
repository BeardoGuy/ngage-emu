# Releases and profiles

## Pre-release downloads

The [CI pre-release](https://github.com/ngagesdk/ngage-emu/releases/tag/continuous-integration) provides the latest successful Windows x64 profile-guided build from `main`. It is not an official release and contains no firmware or games.

Extract the binary zip and run `ngage-emu.exe`. The Visual C++ x64 Redistributable may be required.

The source zip contains the project source and the patched AaruFormat source used for that build. Build it with the source-directory override described in [BUILD.md](BUILD.md). SDL3 and SDL3_net are fetched separately at pinned versions.

The N-Gage programs from `device/` come one zip each: `ngbench.zip`, `ngfill.zip`, `ngpeek.zip` and `ngrescue.zip`. `ngrescue.zip` is laid out as the memory card: extract it to the card's root, which puts `ngrescue.mdl` in `\system\recogs\` and its README and `BUILD-INFO.txt` in `\ngrescue\`. The others, which run through ngage-link, each hold the program's folder as it is in the repository, with the built files in `out/build/ngage-release/`, where its README expects them, and a `BUILD-INFO.txt`. CI builds them with the Linux package of the ngage-toolchain release named by `NGAGESDK_RELEASE` in the workflow, checked against `NGAGESDK_SHA256`. To move to a newer toolchain release, update both values.
