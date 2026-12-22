#!/usr/bin/env python3
"""romdump: turn what device/ngromdump copied to a memory card into a flash
image, and say how much of a firmware's flash areas it covers.

ngromdump (a Symbian program started from the card, user mode, writes only
to E:) copies the windows the phone maps for reading: the main ROM at
0x50000000, the language pack at 0x51230000 and ENOS's window at
0x51400000. This tool checks every 64 KB against the CRC-32 the phone
logged, places each 4 KB page at its flash address and reports, for the
MCU and language pack areas, how much is covered, from which views, and
whether views of the same flash agree.

    py romdump.py assemble E:\\ngromdump flash.bin [--mcu nem440.3c1 --ppm nem440.326]

The image is 24 MB, three 8 MB chips (chip select k at flash k * 0x02000000
is image offset k * 0x800000), FF where nothing was read, like the
emulator's FLASH.BIN. It holds the phone's own sector 0 security record and
PM if they were readable: keep it private.
"""
import argparse
import binascii
import hashlib
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fwtool  # noqa: E402

PAGE = 0x1000
CHUNK = 0x10000
CHIP = 0x800000
STRIDE = 0x02000000

# Virtual windows and the flash behind them [DEV: a phone's page tables,
# docs/HARDWARE.md "Bootstrap sequence"; checked page by page against the
# installed image in the emulator]. Chip 0 does not decode A23, so flash
# 0x800000 is flash 0 again.
# The end of the part that the bootstrap moves to flash +0x500000: V4.03's
# value. Other versions differ; bootstrap_split() reads it from the dumped
# bootstrap's layout table.
SPLIT_403 = 0x317000

VIEWS = [
    # (virtual start, virtual end, flash start)
    (0x50000000, 0x5000A000, 0x00000000),
    (0x5000A000, 0x50000000 + SPLIT_403, 0x0050A000),  # moved by the bootstrap (step 9)
    (0x50000000 + SPLIT_403, 0x50700000, SPLIT_403),
    (0x50700000, 0x50B00000, 0x02000000),
    (0x50B00000, 0x511C0000, 0x04000000),
    (0x51230000, 0x51300000, 0x04730000),  # language pack
    (0x51300000, 0x51400000, 0x00700000),
    (0x51400000, 0x51C00000, 0x00000000),  # ENOS's window on chip 0
]

# V4.03's files, when no --mcu/--ppm is given (fwtool info)
AREAS_403 = {
    "MCU": [(0x00000000, 0x0000FFFF), (0x00010000, 0x006FFFFF), (0x02000000, 0x023FFFFF), (0x04000000, 0x046B4FFF)],
    "PPM": [(0x00000000, 0x0000FFFF), (0x04730000, 0x047FFFFF), (0x00700000, 0x0076BFFE)],
}
SECURITY = (0x0000012C, 0x00000163)  # the phone's own record in sector 0 [ROM]
PM = (0x007F0000, 0x007FFFFF)


class RomDumpError(Exception):
    pass


# The coded area (sector 0 at 0x174: start, end): [DEV] the phone keeps it
# coded in flash as in the MCU file and reads it plain below 8 MB; chip
# 0's alias at 0x00800000 (ROM 0x50300000 on) shows it coded. Set from
# the dump by assemble.
CODED = (0, 0)


def through_alias(va):
    """Whether va reaches flash through chip 0's alias at 0x00800000."""
    for s, e, f in VIEWS:
        if s <= va < e:
            return CHIP <= f + (va - s) < STRIDE
    return False


def flash_of(va):
    for s, e, f in VIEWS:
        if s <= va < e:
            a = f + (va - s)
            if a < STRIDE and a >= CHIP:
                a -= CHIP  # chip 0's mirror
            return a
    return None


def bootstrap_split(folder):
    """The moved part's end, from the layout table at flash 0x830 (a count,
    a word, then 16-byte entries: flash start, size, attributes, 0): the
    end of the entry that starts at 0x300000. The bootstrap's code holds
    the same value (at 0x3438 in V4.03)."""
    path = os.path.join(folder, "50000000.bin")
    if not os.path.exists(path):
        return None
    d = open(path, "rb").read(0xA000)
    if len(d) < 0x1000:
        return None
    n = int.from_bytes(d[0x830:0x834], "little")
    for i in range(min(n, 64)):
        start, size = (int.from_bytes(d[0x838 + i * 16 + k:0x83C + i * 16 + k], "little") for k in (0, 4))
        if start == 0x300000 and 0 < size < 0x100000:
            return start + size
    return None


def set_split(split):
    VIEWS[1] = (0x5000A000, 0x50000000 + split, 0x0050A000)
    VIEWS[2] = (0x50000000 + split, 0x50700000, split)


def image_offset(a):
    return (a // STRIDE) * CHIP + (a % STRIDE)


def read_log(folder):
    path = os.path.join(folder, "log.txt")
    if not os.path.isfile(path):
        raise RomDumpError("%s not found" % path)
    crcs, bad = {}, []
    lines = open(path, encoding="latin-1").read().splitlines()
    # the log is appended to: use the last run (from its "N windows" line)
    starts = [i for i, l in enumerate(lines) if re.match(r"ngromdump: \d+ windows", l)]
    if starts:
        lines = lines[starts[-1]:]
    if not any(l.startswith("all done") for l in lines):
        print("WARNING: the last run in the log did not finish (no \"all done\"): the phone restarted or was switched off")
    for line in lines:
        m = re.match(r"\s*([0-9a-f]{8}) crc ([0-9a-f]{8})", line)
        if m:
            crcs[int(m.group(1), 16)] = int(m.group(2), 16)
        m = re.match(r"\s*not readable: ([0-9a-f]{8})-([0-9a-f]{8})", line)
        if m:
            bad.append((int(m.group(1), 16), int(m.group(2), 16)))
    return crcs, bad


def unreadable(va, bad):
    return any(s <= va <= e for s, e in bad)


def gaps(have, lo, hi):
    """The flash ranges in lo-hi with no page read."""
    out, start = [], None
    for a in range(lo // PAGE * PAGE, hi + 1, PAGE):
        if a not in have:
            start = a if start is None else start
        elif start is not None:
            out.append((start, a - 1))
            start = None
    if start is not None:
        out.append((start, hi))
    return out


PEEK_PIECE = 0x40000  # ngpeek's dump files: 256 KB each


def read_peek(folder, problems):
    """device/ngpeek's supervisor-mode dumps: (address, bytes) per piece,
    from the "dump ADDRESS +LENGTH" lines of ngpeek.txt and dumpNN.bin.
    ngpeek fills its buffer with A5 before each copy, so a piece that is
    all A5 was not copied. ngpeek logs no CRCs: the pieces are checked
    only against other views of the same flash."""
    log = open(os.path.join(folder, "ngpeek.txt"), encoding="latin-1").read()
    if not re.search(r"^result 0\s*$", log, re.M):
        problems.append("ngpeek.txt has no \"result 0\": ngpeek did not finish")
    out, piece = [], 0
    for m in re.finditer(r"^dump ([0-9a-f]{8}) \+([0-9a-f]+) ", log, re.M):
        addr, n = int(m.group(1), 16), int(m.group(2), 16)
        for done in range(0, n, PEEK_PIECE):
            path = os.path.join(folder, "dump%02d.bin" % piece)
            piece += 1
            if not os.path.exists(path):
                problems.append("%s missing" % os.path.basename(path))
                continue
            data = open(path, "rb").read()
            if data.count(0xA5) == len(data):
                problems.append("%s: still the fill pattern, not copied" % os.path.basename(path))
                continue
            out.append((addr + done, data))
    return out


def assemble(folder, peek=None):
    crcs, bad = read_log(folder)
    split = bootstrap_split(folder)
    if split is None:
        print("WARNING: no layout table in the dump: V4.03's 0x%06X assumed for the end of the moved part" % SPLIT_403)
    else:
        if split != SPLIT_403:
            print("the bootstrap moves ROM 0x5000A000-0x%08X (V4.03: 0x%08X)" % (0x50000000 + split - 1, 0x50000000 + SPLIT_403 - 1))
        set_split(split)
    global CODED
    hdr = os.path.join(folder, "50000000.bin")
    if os.path.exists(hdr):
        h = open(hdr, "rb").read(0x188)
        if len(h) == 0x188:
            CODED = (int.from_bytes(h[0x174:0x178], "little"), int.from_bytes(h[0x178:0x17C], "little"))
    coded = {}  # flash page -> its coded form, read through the alias
    img = bytearray(b"\xff" * (3 * CHIP))
    have = {}  # flash page -> list of (va, bytes)
    problems = []
    for name in sorted(os.listdir(folder)):
        m = re.fullmatch(r"([0-9a-f]{8})\.bin", name)
        if not m:
            continue
        base = int(m.group(1), 16)
        data = open(os.path.join(folder, name), "rb").read()
        for off in range(0, len(data), CHUNK):
            want = crcs.get(base + off)
            got = binascii.crc32(data[off:off + CHUNK]) & 0xFFFFFFFF
            if want is None:
                problems.append("%08x: no CRC in the log (the dump stopped?)" % (base + off))
                continue
            if want != got:
                problems.append("%08x: CRC %08x, the phone logged %08x" % (base + off, got, want))
                continue
            for p in range(off, min(off + CHUNK, len(data)), PAGE):
                va = base + p
                a = flash_of(va)
                if a is None or unreadable(va, bad):
                    continue
                if CODED[0] <= a < CODED[1] and through_alias(va):
                    coded[a] = data[p:p + PAGE]
                    continue
                have.setdefault(a, []).append((va, data[p:p + PAGE]))
    for base, data in read_peek(peek, problems) if peek else []:
        for p in range(0, len(data) - PAGE + 1, PAGE):
            a = flash_of(base + p)
            if a is not None:
                have.setdefault(a, []).append((base + p, data[p:p + PAGE]))
    disagree = []
    for a, views in sorted(have.items()):
        first = views[0][1]
        for va, d in views[1:]:
            if d != first:
                disagree.append((a, views[0][0], va))
        o = image_offset(a)
        img[o:o + PAGE] = first
    if coded:
        plain = sum(1 for a in coded if a in have and have[a][0][1] != coded[a])
        print("coded area 0x%X-0x%X: %d pages also read through chip 0's alias, in coded form "
              "(%d of them differ from the plain read, as they should); the image holds the plain form"
              % (CODED[0], CODED[1] - 1, len(coded), plain))
    return img, have, problems, disagree


def covered(have, lo, hi):
    n = tot = 0
    a = lo - lo % PAGE
    while a <= hi:
        tot += 1
        n += a in have
        a += PAGE
    return n, tot


def area_list(path, kind):
    if not path:
        return AREAS_403[kind], "V4.03 (built in)"
    _, fields, _ = fwtool.parse(open(path, "rb").read())
    return fwtool.areas_of(fields), os.path.basename(path)


def cmd_assemble(args):
    peek = args.peek
    sibling = os.path.join(os.path.dirname(os.path.abspath(args.folder)), "ngpeek")
    if peek is None and os.path.exists(os.path.join(sibling, "ngpeek.txt")):
        peek = sibling
        print("using ngpeek's dump in %s" % peek)
    img, have, problems, disagree = assemble(args.folder, peek)
    open(args.out, "wb").write(img)
    for p in problems[:10]:
        print("PROBLEM:", p)
    if len(problems) > 10:
        print("PROBLEM: ... %d more (%d in all)" % (len(problems) - 10, len(problems)))
    print("wrote %s: %d of %d flash pages read (keep it private: it may hold the phone's own data)"
          % (args.out, len(have), 3 * CHIP // PAGE))
    for kind, path in (("MCU", args.mcu), ("PPM", args.ppm)):
        areas, src = area_list(path, kind)
        print("%s areas (%s):" % (kind, src))
        for lo, hi in areas:
            n, tot = covered(have, lo, hi)
            print("  0x%08X-0x%08X: %d of %d pages%s" % (lo, hi, n, tot, "" if n == tot else "  <- missing"))
            for a, b in gaps(have, lo, hi):
                print("    not read: 0x%08X-0x%08X" % (a, b))
    if image_offset(0x90) // PAGE * PAGE in have or 0 in have:
        size = int.from_bytes(img[0x90:0x94], "little")
        print("main ROM header: base 0x%08X, size 0x%08X (the windows cover 0x%08X)"
              % (int.from_bytes(img[0x8C:0x90], "little"), size, 0x511C0000 - 0x50000000))
    x = image_offset(0x04730000)
    if 0x04730000 in have:
        print("language pack header: base 0x%08X, size 0x%08X (the window covers 0x%08X)"
              % (int.from_bytes(img[x + 0x0C:x + 0x10], "little"), int.from_bytes(img[x + 0x10:x + 0x14], "little"), 0x00140000))
    n, tot = covered(have, *PM)
    print("PM 0x%08X-0x%08X (not part of the files): %d of %d pages" % (PM[0], PM[1], n, tot))
    # The bootstrap's ROM check: the phone's own MD5s in sector 0 against
    # the assembled image. Both match only if every byte they cover was
    # read right (the coded DSP area in its plain form).
    if 0 in have:
        def get(addr, n):
            o = image_offset(addr)
            return bytes(img[o:o + n])
        for at in fwtool.MD5_TABLE:
            start, end = (int.from_bytes(img[at + k:at + k + 4], "little") for k in (0, 4))
            if start == 0xFFFFFFFF:
                continue
            md5 = hashlib.md5(fwtool.rom_bytes(get, start, end)).digest()
            print("ROM check MD5 at 0x%X (ROM 0x%08X-0x%08X): %s" % (
                at, start, end, "matches" if md5 == bytes(img[at + 8:at + 24]) else "DIFFERS (pages missing or read wrong)"))
    if disagree:
        print("%d pages differ between two views of the same flash, e.g. flash 0x%08X at %08x and %08x"
              % (len(disagree), *disagree[0]))
    else:
        print("every page read through two views agrees")
    if args.compare:
        ref = open(args.compare, "rb").read()
        diff = [a for a in sorted(have) if have[a][0][1] != ref[image_offset(a):image_offset(a) + PAGE]]
        print("compared with %s: %d of %d pages differ%s" % (args.compare, len(diff), len(have),
              (", first at flash 0x%08X" % diff[0]) if diff else ""))
    return 1 if problems else 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)
    a = sub.add_parser("assemble", help="check the dump and build a flash image (offline)")
    a.add_argument("folder", help="the card's ngromdump folder, copied to the PC")
    a.add_argument("out", help="flash image to write (24 MB)")
    a.add_argument("--mcu", help="MCU file whose areas to check (default: V4.03's)")
    a.add_argument("--ppm", help="language pack whose areas to check (default: V4.03's)")
    a.add_argument("--peek", help="a folder of device/ngpeek's supervisor-mode dumps (ngpeek.txt, dumpNN.bin), e.g. of ENOS's window, added as one more view (default: an ngpeek folder next to FOLDER, as on the card)")
    a.add_argument("--compare", help="a flash image to compare with, e.g. the emulator's FLASH.BIN")
    args = p.parse_args()
    try:
        sys.exit({"assemble": cmd_assemble}[args.cmd](args))
    except RomDumpError as e:
        print("FAIL:", e)
        sys.exit(1)


if __name__ == "__main__":
    main()
