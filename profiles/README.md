# Shared PGO profile

`windows-clang-x64.profdata` is an initial, best-effort profile for the
Windows x64 clang-cl release build. It was generated with clang-cl 22.1.3
from an existing instrumented emulator run on 18 December 2026. The exact
source revision and workload were not recorded; the closest preceding commit
was `32f849c311d33c7afc188c0ef4a6379824f2472a`. The current build reports
outdated-profile warnings for some functions, whose counts are ignored. It is
not evidence that the profile improves every game or the current revision.
Do not include firmware, game files, save data, or raw profiles in this repository.

To refresh it, build the current revision with the training preset and run
several representative games and scenarios, then quit normally after each
run. From PowerShell, use the `llvm-profdata` that comes with the training
compiler (put its directory on PATH):

```powershell
$raw = Get-ChildItem out\build\x64-release-pgo\pgo\*.profraw | ForEach-Object { $_.FullName }
if (-not $raw) { throw 'No training profiles found' }
llvm-profdata merge -o profiles\windows-clang-x64.profdata $raw
Get-FileHash profiles\windows-clang-x64.profdata -Algorithm SHA256
```

Start with an empty `pgo` directory when collecting a new profile. Runs are
weighted by their counts, so avoid allowing one long run to dominate;
`llvm-profdata merge --weighted-input` can adjust weights. Inspect the resulting
profile for sensitive information before sharing it. Record the source commit,
compiler and version, target, workload mix, and collection date here. Compare
the profile-guided and plain release builds on representative workloads not
used for training, and record results before claiming a performance improvement.
Update the SHA-256 in the CI workflow with the profile.

Raw profiles have no LLVM version compatibility guarantee. The indexed
`.profdata` format is more portable, but compiler versions, target and source
changes still need validation. CI pins clang-cl 22.1.3 and reports outdated
profile warnings; refresh the profile when those warnings or measurements
indicate it is stale. The indexed profile is committed so each source revision
and pull request uses the exact profile associated with it.
