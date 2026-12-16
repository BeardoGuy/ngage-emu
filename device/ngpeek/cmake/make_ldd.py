"""Writes ngpeek.ldd: a stub logical device driver in the layout of drivers
built by the original Symbian tools (no text size, import address table at
the start of the code). Its factory function (export 1) passes the request
block that follows it to export 1 of ngpeekk.dll, which it imports.

Usage: make_ldd.py <out.ldd> <ngage-toolchain python dir> <uid3> <dll import name>"""
import struct
import sys

SLOT_MAGIC = 0x544F4C53      # NGPEEK_SLOT_MAGIC
MAX_RANGES = 32


def main(out, pydir, uid3, dll):
    sys.path.insert(0, pydir)
    from ngage import e32image as e

    code = struct.pack(
        "<8I",
        1,              # 0x00 IAT: ngpeekk.dll ordinal 1, resolved by the loader
        0,              # 0x04 IAT terminator
        0xE24F1010,     # 0x08 factory: sub r1, pc, #16   ; r1 = &IAT
        0xE5911000,     # 0x0C          ldr r1, [r1]      ; ngpeek_kernel
        0xE28F0008,     # 0x10          add r0, pc, #8    ; r0 = &request (0x10 + 8 + 8 = 0x20)
        0xE12FFF11,     # 0x14          bx  r1            ; it returns to the kernel
        0x00000008,     # 0x18 export directory: export 1 = factory (code offset)
        0,              # 0x1C (unused)
    )
    # 0x20: the request, found by its magic and filled in by the program
    code += struct.pack("<IIII", SLOT_MAGIC, 0, 0, 0) + b"\0" * (16 * MAX_RANGES)

    img = e.E32Image()
    img.uids = (0x10000079, 0x100000AF, int(uid3, 0))
    img.flags = e.KImageDll | e.KImageNoCallEntryPoint
    img.code = code
    img.text_size = 0
    img.code_base = 0x10000000
    img.data_base = 0
    img.entry = 0x08
    img.imports = [(dll, [1])]
    img.export_dir_offset_in_code = 0x18
    img.export_count = 1
    open(out, "wb").write(img.to_bytes())


if __name__ == "__main__":
    main(*sys.argv[1:])
