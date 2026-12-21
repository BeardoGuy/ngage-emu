"""FAID from MSID, as UFS 2.0.3 computes it.

Ported from the unpacked UFS code (routine 0x48C6C8 with the block cipher at
0x48C51C and its tables at 0x559680-0x55974B). The cipher is a 96-bit,
11-round 3-Way-like design: key and round-constant add, a linear mix (theta),
word rotations, a non-linear step (gamma), and a final byte reverse with bit
reversal.

  1. k = msid[0] - 0x81 picks one of 4 keys; msid[1..12] is decrypted with it
     (round constants _RC_DEC). This is the "decoded MSID".
  2. j = decoded[8] - 0xA5 picks one of 11 mix values; bytes 4..7 of the
     decoded MSID are XORed into its first 4 bytes. That is the second key.
  3. Decoded bytes 0..3 are XORed with 17 CA 60 89, bytes 4..11 set to 0, and
     the result is encrypted with the second key (round constants _RC_FAID).
     The output is the FAID that message 1B sends.

Checked against UFS (unicorn emulation of the dumped code) for two real
phones, 15 random MSIDs and 300 random cipher calls.
"""

_THETA = ((3, 4, 5, 7, 8), (0, 2, 4, 5, 9), (5, 6, 7, 9, 10), (2, 4, 6, 7, 11),
          (0, 7, 8, 9, 11), (1, 4, 6, 8, 9), (1, 2, 9, 10, 11), (3, 6, 8, 10, 11),
          (0, 1, 3, 4, 11), (0, 1, 5, 8, 10), (1, 2, 3, 5, 6), (0, 2, 3, 7, 10))
_MIX = bytes.fromhex(
    "2c036f345d23c658030952c4" "e503b704a92366580d790274" "255367a459d306c854799674"
    "4fb96c2702dd77dd06e3e2df" "0baefc8cc7fc792ac194c237" "d1a25feb4ff02d7b0f4ce1c3"
    "7bb4d0ef9eb20abe73dad335" "b8338004b848851a2dcea128" "ca635ae719faa64c0d78fc16"
    "71cd215bbdb382f5e0a87c2c" "16fb52d4d3e9a6a6abe637ae")
_RC_FAID = bytes.fromhex("b173e65aab478e0d1a34680b")
_RC_DEC = bytes.fromhex("d0162c58b071e2d55a67ce8d")
_KEYS = bytes.fromhex("83cb7424dff1e9976871db44" "9f7aad34e77927734e410d26"
                      "50f36525d2b1c1b609aeff4c" "56734440f484bd60fdb8c06d")

def _theta(s):
    a = 0
    for b in s:
        a ^= b
    return [(s[i0] ^ s[i1] ^ s[i2] ^ s[i3] ^ s[i4] ^ a) for i0, i1, i2, i3, i4 in _THETA]

def _rotr(s, off, n):
    w = int.from_bytes(bytes(s[off:off + 4]), "big")
    w = ((w >> n) | (w << (32 - n))) & 0xFFFFFFFF
    s[off:off + 4] = w.to_bytes(4, "big")

def _gamma(s):
    return [s[i] ^ ((~s[(i + 8) % 12] & 0xFF) | s[(i + 4) % 12]) for i in range(12)]

def _addkey(s, key, rc, r):
    s = [s[i] ^ key[i] for i in range(12)]
    for i in (2, 3, 8, 9):
        s[i] ^= rc[r]
    return s

def _bitrev(b):
    return int("{:08b}".format(b)[::-1], 2)

def _cipher(state, key, rc):
    s = list(state)
    for r in range(11):
        s = _theta(_addkey(s, key, rc, r))
        _rotr(s, 0, 10)
        _rotr(s, 8, 31)
        s = _gamma(s)
        _rotr(s, 8, 10)
        _rotr(s, 0, 31)
    s = _theta(_addkey(s, key, rc, 11))
    return bytes(_bitrev(s[11 - i]) for i in range(12))

def faid_from_msid(msid):
    """Return (decoded MSID, FAID), 12 bytes each, for a 13-byte MSID."""
    msid = bytes(msid)
    if len(msid) != 13:
        raise ValueError("MSID must be 13 bytes")
    k = msid[0] - 0x81
    if not 0 <= k < 4:
        raise ValueError("unknown MSID type %02x" % msid[0])
    # UFS checks this range more loosely and would read past its key table.
    t = _cipher(msid[1:13], _KEYS[k * 12:k * 12 + 12], _RC_DEC)
    j = t[8] - 0xA5
    if not 0 <= j < 11:
        raise ValueError("unexpected decoded MSID %s" % t.hex())
    u = bytearray(_MIX[j * 12:j * 12 + 12])
    for i in range(4):
        u[i] ^= t[4 + i]
    x = bytes([t[0] ^ 0x17, t[1] ^ 0xCA, t[2] ^ 0x60, t[3] ^ 0x89]) + bytes(8)
    return t, _cipher(x, u, _RC_FAID)


# Made-up MSIDs with the FAIDs that UFS's own code (run in an emulator)
# computes for them. Real phones' IDs are kept out of the source.
KNOWN = (("84256C9B3E4FBB498146EF7030", "53707B78F25353D8BC7F87E3"),
         ("84999B772B4FC7A6FD4C914A16", "DDD30054E21B6C504EE97E76"))


def self_test():
    for m, f in KNOWN:
        if faid_from_msid(bytes.fromhex(m))[1] != bytes.fromhex(f):
            raise AssertionError("FAID self test failed for MSID %s" % m)


def format_faid(f):
    h = f.hex().upper()
    return "%s-%s-%s" % (h[0:8], h[8:16], h[16:24])


if __name__ == "__main__":
    import sys
    self_test()
    for arg in sys.argv[1:]:
        dec, f = faid_from_msid(bytes.fromhex(arg))
        print("MSID %s  decoded %s  FAID %s" % (arg.upper(), dec.hex().upper(), format_faid(f)))
