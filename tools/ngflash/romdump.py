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
    py romdump.py files flash.bin OUTDIR --mcu nem434.7c5 --ppm nem434.740
    py romdump.py assemble E:\\ngromdump flash.bin --mcu nem434.7c5 --ppm nem434.740 --files OUTDIR

files turns a complete image into an MCU file and a language pack, in the
layout of released files of the same layout (their C8 areas, header
fields, D3 and Bluetooth block are reused), coded as the flash holds it.

The image is 24 MB, three 8 MB chips (chip select k at flash k * 0x02000000
is image offset k * 0x800000), FF where nothing was read, like the
emulator's FLASH.BIN. It holds the phone's own sector 0 security record and
PM if they were readable: keep it private.
"""
import argparse
import binascii
import hashlib
import json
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
    if args.files:
        if problems:
            print("no files made: the dump has problems (above)")
            return 1
        if not (args.mcu and args.ppm):
            raise RomDumpError("--files needs --mcu and --ppm: released files of the same layout as the pattern")
        print()
        return cmd_files(argparse.Namespace(image=args.out, out=args.files, mcu=args.mcu, ppm=args.ppm))
    return 1 if problems else 0


def grow_areas(man, covered, img, others):
    """Where the ROM checks cover data past the end of one of the released
    file's areas (a longer language pack, say), make that area longer: its
    C8 end and more 4 KB blocks, up to the last page that is not blank and
    not past the start of an area of either file (others: the other's)."""
    areas = [list(x) for x in man["areas"]]
    for lo, hi in covered:
        for ar in areas:
            a, e = ar
            if not a <= lo <= e or hi - 1 <= e:
                continue
            nxt = min([b for b, _ in areas + others if b > e] + [hi])
            last = e
            for p in range(e + 1, min(hi, nxt), PAGE):
                if img[image_offset(p):image_offset(p) + PAGE].strip(b"\xff"):
                    last = p + PAGE - 1
            if last == e:
                continue
            at = max(i for i, it in enumerate(man["layout"]) if it[0] == "14" and a <= it[1] <= e) + 1
            new = [["14", x, PAGE] for x in range(e + 1, last + 1, PAGE)]
            man["layout"][at:at] = new
            print("%s: area 0x%08X-0x%08X made longer, to 0x%08X (%d blocks of 4 KB more)"
                  % (man["source"], a, e, last, len(new)))
            ar[1] = last
    grown = {a: e for a, e in areas if [a, e] not in [list(x) for x in man["areas"]]}
    man["areas"] = [tuple(x) for x in areas]
    if grown:
        # only the grown areas get a new C8 end; the others keep theirs
        # (some end one byte before their last block)
        old = bytes.fromhex(dict((t, v) for t, v in man["fields"])[0xC8])
        c8 = b""
        for i in range(0, len(old), 8):
            a = int.from_bytes(old[i:i + 4], "big")
            c8 += old[i:i + 4] + (grown[a].to_bytes(4, "big") if a in grown else old[i + 4:i + 8])
        man["fields"] = [[t, c8.hex() if t == 0xC8 else v] for t, v in man["fields"]]


# Sector 0's security record: the phone's own. Released files have no block
# for it (docs/FLASHING.md, 2.3), and neither do the files made here; the
# released file's bytes stand in for it in the areas all the same.
SECURITY = (0x12C, 0x164)


def cmd_files(args):
    import argparse as ap
    import shutil
    import tempfile

    img = open(args.image, "rb").read()
    if len(img) != 3 * CHIP:
        raise RomDumpError("%s is not a 24 MB flash image" % args.image)

    def get(addr, n):
        o = image_offset(addr)
        return img[o:o + n]

    for at in fwtool.MD5_TABLE:
        start, end = (int.from_bytes(img[at + k:at + k + 4], "little") for k in (0, 4))
        if start != 0xFFFFFFFF and hashlib.md5(fwtool.rom_bytes(get, start, end)).digest() != img[at + 8:at + 24]:
            raise RomDumpError("the ROM check MD5 at 0x%X does not match the image: it is not complete or not exact" % at)
    # The flash the ROM checks cover, as (start, end) pieces.
    covered = []
    for at in fwtool.MD5_TABLE:
        start, stop = (int.from_bytes(img[at + k:at + k + 4], "little") for k in (0, 4))
        if start != 0xFFFFFFFF:
            fwtool.rom_bytes(lambda a, n: covered.append((a, a + n)) or get(a, n), start, stop)
    end = fwtool.coded_end(img[:0x10000])
    if end is None:
        raise RomDumpError("the image's coded area header (0x174) is not one fwtool knows")
    tmp = tempfile.mkdtemp(prefix="romdump-")
    try:
        dirs = {}
        for kind, path in (("mcu", args.mcu), ("ppm", args.ppm)):
            dirs[kind] = os.path.join(tmp, kind)
            fwtool.cmd_unpack(ap.Namespace(file=path, dir=dirs[kind], raw=False))
        mans = {k: json.load(open(os.path.join(dirs[k], "manifest.json"))) for k in dirs}
        for kind, path in (("mcu", args.mcu), ("ppm", args.ppm)):
            d = dirs[kind]
            man = mans[kind]
            other = mans["ppm" if kind == "mcu" else "mcu"]["areas"]
            if not man["coded_area_decoded"]:
                raise RomDumpError("%s has no coded area fwtool can decode" % path)
            grow_areas(man, covered, img, [list(x) for x in other])
            json.dump(man, open(os.path.join(d, "manifest.json"), "w"), indent=1)
            for a, e in man["areas"]:
                if a <= PM[1] and e >= PM[0]:
                    raise RomDumpError("%s has an area in the PM (0x%08X-0x%08X)" % (path, a, e))
                name = os.path.join(d, fwtool.area_name(a))
                old = bytearray(open(name, "rb").read()) if os.path.exists(name) else bytearray()
                if a == 0:
                    if fwtool.coded_end(old) != end:
                        raise RomDumpError("%s's coded area ends elsewhere than the image's: not the same layout" % path)
                    sec = old[SECURITY[0]:SECURITY[1]]
                new = bytearray(get(a, e - a + 1))
                if a == 0:
                    new[SECURITY[0]:SECURITY[1]] = sec  # the released file's, not the phone's
                open(name, "wb").write(new)
        os.makedirs(args.out, exist_ok=True)
        outs = {}
        for kind, other in (("mcu", "ppm"), ("ppm", "mcu")):
            outs[kind] = os.path.join(args.out, os.path.basename(getattr(args, kind)))
            fwtool.cmd_pack(ap.Namespace(dir=dirs[kind], out=outs[kind], with_dirs=[dirs[other]]))
        # Like released files, no block may write the security record.
        for kind in outs:
            _, _, items = fwtool.parse(open(outs[kind], "rb").read())
            if any(it[0] == "14" and it[1] < SECURITY[1] and it[1] + len(it[2]) > SECURITY[0] for it in items):
                raise RomDumpError("%s would write sector 0's security record" % outs[kind])
        print("no block writes 0x%X-0x%X (the security record), as in released files" % (SECURITY[0], SECURITY[1] - 1))
        # Round trip: unpack what was written and compare with the image.
        back = []
        for kind in ("mcu", "ppm"):
            d = os.path.join(tmp, "back-" + kind)
            fwtool.cmd_unpack(ap.Namespace(file=outs[kind], dir=d, raw=False))
            back.append(d)
        view = fwtool.flash_view(back)
        bad = 0
        for d in back:
            for a, e in json.load(open(os.path.join(d, "manifest.json")))["areas"]:
                got, want = bytearray(view(a, e - a + 1)), bytearray(get(a, e - a + 1))
                if a == 0:
                    got[SECURITY[0]:SECURITY[1]] = want[SECURITY[0]:SECURITY[1]]
                bad += sum(1 for i in range(0, len(got), PAGE) if got[i:i + PAGE] != want[i:i + PAGE])
        print("round trip: %s" % ("every page of both files' areas equals the image (but the security record)"
                                  if not bad else "%d pages differ from the image" % bad))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print("keep these private if the image came from a phone whose firmware has no other copy;")
    print("D3 is the released files': one of the same layout did on a phone (docs/FLASHING.md, section 13)")
    return 1 if bad else 0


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
    a.add_argument("--files", metavar="OUTDIR", help="then make the flashable pair as the files command does, with --mcu and --ppm as the pattern")
    f = sub.add_parser("files", help="make an MCU file and a language pack from a complete image (offline)")
    f.add_argument("image", help="a complete flash image from assemble")
    f.add_argument("out", help="folder for the two files")
    f.add_argument("--mcu", required=True, help="a released MCU file of the same layout, whose C8 areas, fields, D3 and Bluetooth block are reused")
    f.add_argument("--ppm", required=True, help="a released language pack of the same layout, likewise; its security record goes into sector 0")
    args = p.parse_args()
    try:
        sys.exit({"assemble": cmd_assemble, "files": cmd_files}[args.cmd](args))
    except (RomDumpError, fwtool.FwError) as e:
        print("FAIL:", e)
        sys.exit(1)


if __name__ == "__main__":
    main()
