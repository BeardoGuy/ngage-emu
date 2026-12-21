# ngflash

Our own flasher for the N-Gage (NEM-4) on a SarasSoft UFS3 / Twister box. It does
not use UFS: it talks to the box through the FTDI driver that is already
installed for it (or through WinUSB) and needs only Nokia's own files. Written from a USB capture of UFS DCTxBB5 2.0.3
and UFS's unpacked code; the protocol is described in
[docs/FLASHING.md](../../docs/FLASHING.md), sections 8 and 9.

## Status

- `probe` (tested on the real box, 2026-12-21): switches the phone on in
  service mode, boot ROM hello, uploads Nokia's secondary loader (w2_2nd.fia
  or w3_2nd.fia with the MCU file's CB block; byte for byte what UFS sends)
  and reads the flash chip report. Writes nothing.
- `msid` (tested 2026-12-21): probe, then uploads s2_amd_b.fia with a correct
  chip table, sends the MCU file's D3 signature (message 17), reads the
  phone's MSID (message 16) and prints the decoded MSID and the FAID. Writes
  nothing.
- `faid` (offline, no box): prints the FAID for one or more MSIDs.
- `erase` (tested on a dead phone 2026-12-21, all 143 steps OK including chip
  2): msid, then the FAID (message 1B) and the erase of the image's flash
  areas (message 12, in UFS's 128 KB steps). It destroys the firmware: for
  dead phones only. Without --yes-erase it only lists the steps.
- `flash` (block format decoded from UFS; a dead phone, MCU + PPM,
  2428 blocks, about 8 minutes, BOOTS again 2026-12-21 after the P_Data step): msid, FAID, then file by file the erase of
  its flash areas and the programming of its 0x14 blocks (box command 7D).
  Then the P_Data step (message 18) that UFS sends after the last block;
  without it the phone stays dark. For dead phones only. Asks yes first.
- `finish`: only the P_Data step, for a phone flashed without it.
- `progtest`: the experiment used to find the block format.

## MSID and FAID

The FAID is no longer taken from a UFS log: faid.py computes it from the
MSID the phone reports, ported from UFS's own routine (a 96-bit, 11-round
block cipher, run twice). It reproduces UFS for both known phones and
for random MSIDs (checked by running UFS's code in an emulator). So erase,
flash and progtest need no --msid or --faid. If they are given anyway, they
are checked against the phone and against each other before anything is
written, and the command stops on any mismatch.

## One-time setup (Windows 11)

1. Python 3 from python.org (64-bit is fine).
2. For WinUSB (the box after Zadig): `py -m pip install pyftdi libusb-package`.
   With the box's own FTDI driver nothing is needed. The box is opened by its
   name "UFS3 SarasSoft", so other FTDI devices are not touched. Close UFS
   first: only one program can open the box.
3. Nokia files: nothing to do if UFS and the NEM-4 files are in their usual
   folders (see Run). Otherwise copy w2_2nd.fia, w3_2nd.fia, s2_amd_b.fia
   (from UFS's Phoenix\FLASH), nem440.3c1 and the PPM files into a NEM-4
   folder next to ngflash.py, or name any folder with --dir.

## Run

Phone on the flash cable, UFS closed, then from the ngflash folder:

    py ngflash.py msid
    py ngflash.py flash --ppm nem440.303

No paths are needed. ngflash looks for the Nokia files itself, in this order:
the folder given with --dir, the NEM-4 folder next to ngflash.py, then the
Phoenix folders (FLASH and Products\NEM-4) of UFS in
Downloads\SarasSoft\UFS\Phoenix, C:\Phoenix and Program Files\Nokia\Phoenix.
It prints which files it uses. --files, --mcu and --ppm still take full
paths for a single file from elsewhere.

The box is opened with the FTDI driver if it is installed, otherwise with
WinUSB (after Zadig), so --backend is not needed either.

erase and flash ask you to type yes before anything is written. --yes-erase
and --yes-flash skip the question (for scripts).

`py ngflash.py faid <MSID>` prints the FAID for an MSID without the box.

Every command prints and logs every byte sent and received
(ngflash-<command>-<date>-<time>.log in the current folder).

If Windows has no ftd2xx.dll: give the DLL with `--dll <path>` (UFS2XX.dll
from UFS_USB_Driver works too, but only with 32-bit Python, `py -3-32`).

WinUSB instead of the FTDI driver: `py -m pip install pyftdi libusb-package`, then
in Zadig (zadig.akeo.ie) Options > List All Devices, pick "UFS3 SarasSoft"
(USB ID 0888 5508), choose WinUSB, Replace Driver. This replaces the box's driver, so UFS will not see the
box until you put its driver back (Device Manager > the box > Update driver >
Browse > the UFS_USB_Driver folder).

## Box identification

ngflash connects exactly as UFS does: line reset at 9600 baud, the box
identification commands, then 115200 baud. Two captures of UFS connecting gave
identical answers (except one byte of a status block), so there is no fresh
challenge to answer: the sequence is replayed, and any answer that differs from
what UFS saw is logged as a note. Checked offline: replayed against the first
capture, ngflash sends the same bytes in the same order as UFS up to the boot
ROM hello.

## Known gaps

- No read-back verify after programming yet.
- Bluetooth blocks (0x25, 0x20) are skipped, as UFS does by default.
