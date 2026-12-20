# ngfill

Fills the phone's internal memory (C:) with files, to reproduce the white
screen an N-Gage shows when C: is full. Meant for the emulator; on a real
phone it leaves the phone in that state, so only run it there with a way
to delete the files again (ngrescue, or ngage-link while it still starts).

## How it works

`ngfill.exe` writes `C:\ngfill\fillNNNN.bin`, 256 KB per file, in 64 KB
writes, then 16 KB, 4 KB and down to 16 bytes once the file server answers
`KErrDiskFull` (-26), until nothing more fits. It reports C:'s free space
before and after with `RDebug::Print` ("ngfill: ...") and in
`E:\ngfill\log.txt`. A decimal number in `E:\ngfill\leave.txt` makes it stop
that many bytes short of full. A decimal number in `E:\ngfill\small.txt`
makes it first write files of that many bytes, 64 to a folder
(`C:\ngfill\dNNN\`), as a phone's own messages and settings fill C:.
Deleting `C:\ngfill` frees the space again.

## Build and run in the emulator

```
cmake --preset ngage-release
cmake --build out/build/ngage-release
```

Use a private copy of the emulator's data folder, so the run does not
change the saved phone state (`NGAGE_EMU_DATA`, see docs/USAGE.md):

```
mkdir data
copy %APPDATA%\ngage-emu\FLASH.BIN data\
set NGAGE_EMU_DATA=%CD%\data
ngage-emu run --headless --app out/build/ngage-release/ngfill.exe --cycles 14000000000
```

A fresh C: has about 3.7 MB free; ngfill fills it in about 1 minute of host
time. The next boot shows what docs/KNOWN-ISSUES.md describes under
"A full C: drive leaves a white screen".
