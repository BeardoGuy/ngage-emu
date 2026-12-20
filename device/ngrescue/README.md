# ngrescue

A memory card that frees the phone's internal memory (C:) at boot, for a
phone that shows a white screen because C: is full. Nothing has to be
installed on the phone: the card alone is enough.

## How it works

S60 1st edition's application architecture server (apparc) loads every
recognizer in `?:\system\recogs\` on every drive at each boot, the memory
card's too, before the phone's own applications start. `ngrescue.mdl` is
such a recognizer. It recognises no data. When apparc creates it, it:

1. checks C:'s free space and logs it to `E:\ngrescue\log.txt`; with
   128 KB or more free it moves nothing, so the card can stay in the
   phone (a card with no log was never loaded);
2. otherwise lists every file on C: except `C:\System\Data\` (the phone's
   own settings) and read-only files, and keeps the 256 largest;
3. moves them, largest first, to `E:\ngrescue\C\` with their paths kept
   (copy, compare the size, then delete from C:), until 512 KB are free;
4. lists every move in `E:\ngrescue\log.txt`.

The work runs in a thread of its own with a 64 KB stack: apparc's own
stack is too small for the directory scan, and a recognizer that faults
restarts the phone. apparc waits for the thread, so C: has room again
before the rest of the phone starts.

Moved files are not lost. Copy them back from `E:\ngrescue\C\` with a file
manager or ngage-link once there is room, or leave them on the card.

## Build and use

```
cmake --preset ngage-release
cmake --build out/build/ngage-release
```

Copy `out/build/ngage-release/ngrescue.mdl` to `\system\recogs\` on a
FAT-formatted memory card, put the card in the phone and switch it on.

In the emulator, with a full C: from `device/ngfill`:

```
mkdir card\system\recogs
copy out\build\ngage-release\ngrescue.mdl card\system\recogs\
ngage-emu run card --mmc-writable
```

## Tested

Emulator only (December 2026), NEM-4 V4.03, C: filled by ngfill to 0
bytes free. At boot the phone had 2266 bytes free; ngrescue moved two
256 KB files and left 558042 bytes free, so a delete on the full LFFS
drive works. The next boot reached the idle screen, where without the
card it stays white. It also ends the restart loop of a C: filled with 2 KB files (see
docs/KNOWN-ISSUES.md): it moved 154 files, the phone's sample pictures
first, left 524972 bytes free, and the phone stopped restarting. Not yet
shown to work on a real phone.
