# ngromdump

Copies the firmware an N-Gage maps for reading to files on its memory card,
**in user mode and from the card alone**: nothing is installed on the
phone and nothing is written to its flash, so it can read a phone whose
firmware has no other copy. `tools/ngflash/romdump.py` turns the files into
a flash image and says how much of the MCU and language pack areas they
cover.

## How it works

1. `ngromdump.mdl` is a recognizer: apparc loads every
   `?:\system\recogs\*.mdl` at boot, the card's too. It recognises nothing;
   it starts `E:\ngromdump\ngromdump.exe` in a process of its own and
   returns, so the phone starts as usual. It starts nothing once
   `E:\ngromdump\done.txt` (written at the end) or `started.txt` (written
   first) exists, so a dump that a restart cut short does not start
   again by itself; delete `started.txt` to retry.
2. `ngromdump.exe` copies three windows to `E:\ngromdump\<address>.bin`,
   64 KB at a time ([ROM] docs/HARDWARE.md, "Bootstrap sequence"):
   - 0x50000000, 0x011C0000 bytes: the main ROM (flash 0-0x9FFF,
     0x50A000-0x816FFF as the bootstrap moved it, 0x317000-0x6FFFFF, then
     0x02000000-0x023FFFFF and 0x04000000-0x046BFFFF);
   - 0x51230000, 0x00140000 bytes: the language pack (flash
     0x04730000-0x047FFFFF, then 0x00700000 on);
   - 0x51400000, 0x00500000 bytes: ENOS's window on flash 0-0x4FFFFF,
     the only view of 0x17000-0x316FFF (most of the coded DSP area, plain
     on a phone). It is supervisor only: on a phone its first 64 pages
     fault and the window stops, so a dump lacks that range.
   A page user mode may not read would fault, so a helper thread does the
   copying and reports how far it got. If it dies (KERN-EXEC 3; only that
   thread ends), the page is filled with FF and listed in the log, and a
   new helper goes on. A window stops after 64 such pages: in the
   emulator about 770 dying helpers in a row ended in a restart of the
   phone (reason 26, the kernel's restart).
3. `E:\ngromdump\log.txt` lists the windows, the unreadable pages and a
   CRC-32 of every 64 KB written (appended to, one section per run);
   `E:\ngromdump\versions\` gets the
   firmware's own `Z:\System\Versions\` files. `E:\ngromdump\ranges.txt`
   (lines `start size` in hex) replaces the three windows.

About 25 MB go to the card; it needs that much free plus 1 MB.

With `E:\ngpeek\ngpeek.exe` on the card (device/ngpeek), ngromdump.exe
leaves ENOS's window out and, after the other two, runs ngpeek and waits
for it: ngpeek copies the window in supervisor mode to
`E:\ngpeek\dumpNN.bin`, its driver loaded from the card. ngromdump
writes `E:\ngpeek\ranges.txt` (`card`, `dump 51400000 500000`) when there
is none, and does not start ngpeek with one that lacks `card`. The log
says how ngpeek ended. Without ngromdump.exe on the card, the recognizer
starts ngpeek alone (device/ngpeek/README.md, "From the memory card").

## Build and use

```
cmake --preset ngage-release
cmake --build out/build/ngage-release
```

On a FAT-formatted card: `out/build/ngage-release/ngromdump.mdl` to
`\system\recogs\`, `ngromdump.exe` to `\ngromdump\` (the CI release's
`ngromdump.zip` is laid out that way). Switch the phone on with the card
in, leave it on for 10 minutes, switch it off before taking the card out,
and check that `done.txt` is on the card. Then copy the card's
`ngromdump` folder to the PC (more in tools/ngflash/README.md, "romdump"):

```
py tools/ngflash/romdump.py assemble <card>\ngromdump flash.bin --mcu nem440.3c1 --ppm nem440.326
```

The image and the dump hold the phone's own data (the security record in
sector 0, the PM at 0x7F0000): keep them private.

## Tested in the emulator

A V4.03 phone, card folder with `--mmc-writable`, recognizer as above:

- With ngpeek.exe on the card: the two user-mode windows, then ngpeek
  (result 0, 20 files, 5 MB), all in one boot. romdump had every page of
  the V4.03 MCU and language pack areas, all views agree, and the ROM
  check MD5s in sector 0 match the image.

- The default windows: as on a phone, ENOS's window faults (since the
  emulator checks user-mode permissions) and stops after 64 pages; the
  rest is read, about 5 minutes. romdump found every page of the V4.03
  MCU and language pack areas but flash 0x17000-0x316FFF, the two views
  of chip 0 agree, and the pages match the installed image except the
  PM, which the emulated phone had changed.
- ENOS's window to 8 MB, while the emulator still let user code read it:
  flash 5-8 MB (0x51900000 on) is not mapped there. Its 768 unreadable pages were logged and filled with FF, but
  near the end the phone restarted (reason 26), the dump started again on
  the next boot and replaced its log. Hence the 64-page limit, the
  appended log and `started.txt`.
- An unmapped test window (0x30000000, 1 MB): stopped after 64 pages, and
  the next window was dumped. With `started.txt` on the card and no
  `done.txt`, the next boot did not start the dump again.

Reading ROM 0x50300000-0x50316FFF stopped the emulator until it mapped
chip 0's mirror at 0x00800000 (docs/HARDWARE.md, step 9).
