# Shared PGO profile

`windows-clang-x64.profdata` is a profile for the Windows x64 clang-cl
release build, generated with clang-cl 22.1.3 from one instrumented run on
19 December 2026. The exact source revision and workload were not recorded.
The profile has not been benchmarked across representative games; it may not
improve every workload. Do not include firmware, game files, save data, or raw
profiles in this repository.

To refresh the Windows x64 shared profile, start with an empty
`out/build/x64-release-pgo/pgo` directory, build the training preset, and run
several representative games and scenarios. Quit normally after each run, then:

```
cmake --build --preset x64-release-pgo-update-shared
```

In Visual Studio, select the training configuration, choose **Update shared
profile** from the build-preset dropdown, and select **Build All**. Select
**Build training executable** again before subsequent training builds.

This explicit target replaces `windows-clang-x64.profdata`; it requires a
Windows x64 training build with clang-cl 22.1.3, the version pinned in CI. It
finds `llvm-profdata` using the training compiler and reports errors if there
are no profiles or the merge fails. Review the profile for sensitive information
before committing it. Record the source commit, compiler and version, target,
workload mix, and collection date here. CI uses the profile from the checked-out
commit, so no checksum needs updating.

For other Clang platforms, the portable target below writes an indexed profile
into the training build directory without changing the shared Windows profile:

```
cmake --build <training-build-directory> --target pgo-export
```

The result is `<training-build-directory>/pgo/ngage-emu.profdata`. Profiles are
not guaranteed to be interchangeable between compilers or targets. Runs are
weighted by their counts, so avoid allowing one long run to dominate;
`llvm-profdata merge --weighted-input` can adjust weights if needed. Compare
the profile-guided and plain release builds on representative workloads not
used for training, and record results before claiming a performance improvement.

Raw profiles have no LLVM version compatibility guarantee. The indexed
`.profdata` format is more portable, but compiler versions, target and source
changes still need validation. CI pins clang-cl 22.1.3 and reports outdated
profile warnings; refresh the profile when those warnings or measurements
indicate it is stale. The indexed profile is committed so each source revision
and pull request uses the exact profile associated with it.
