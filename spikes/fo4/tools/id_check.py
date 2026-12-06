"""Look up Address Library ids in one or more F4SE "V0" bins, and show the code at each AE offset.

usage: python -I id_check.py <exe> <bin-ae> [--also <bin> ...] <id> [<id> ...]

For each id: its offset in each bin (or 'absent'), and for the exe's bin the first 16 bytes at
that RVA plus a guess at what they are (function prologue, pointer-sized data, a jmp thunk).
Used to triage ids taken from an MIT source as hints before a spike checks them in game.
"""
import struct
import sys

sys.path.insert(0, __file__.rsplit("\\", 1)[0].rsplit("/", 1)[0])
from rtti_scan import load_pe, rva_to_off  # noqa: E402


def load_bin(path):
    b = open(path, "rb").read()
    count = struct.unpack_from("<Q", b, 0)[0]
    return {struct.unpack_from("<Q", b, 8 + i * 16)[0]: struct.unpack_from("<Q", b, 16 + i * 16)[0] for i in range(count)}


def guess(code):
    if code[:1] == b"\xe9":
        return "jmp thunk"
    if code[:2] in (b"\x48\x89", b"\x40\x53", b"\x40\x55", b"\x40\x56", b"\x40\x57", b"\x48\x83", b"\x48\x8b",
                    b"\x4c\x89", b"\x41\x56", b"\x41\x57", b"\x55\x48", b"\x53\x48", b"\x56\x48", b"\x57\x48",
                    b"\x48\x81", b"\x41\x54", b"\x41\x55", b"\x48\x8d", b"\x33\xc0", b"\x0f\xb6", b"\xb8\x01"):
        return "code?"
    return "data?"


def main():
    args = sys.argv[1:]
    exe, aebin = args[0], args[1]
    rest = args[2:]
    others = []
    while "--also" in rest:
        i = rest.index("--also")
        others.append(rest[i + 1])
        del rest[i:i + 2]
    ids = [int(x) for x in rest]
    data, _, secs = load_pe(exe)
    ae = load_bin(aebin)
    extra = [(p.replace("\\", "/").rsplit("/", 1)[-1], load_bin(p)) for p in others]
    for idv in ids:
        line = f"{idv:>8}  AE "
        if idv in ae:
            rva = ae[idv]
            off = rva_to_off(secs, rva)
            code = data[off:off + 16] if off is not None else b""
            sec = next((s[0] for s in secs if s[1] <= rva < s[1] + s[2]), "?")
            line += f"0x{rva:07X} {sec:<6} {code.hex(' ')}  {guess(code) if code else 'bss'}"
        else:
            line += "absent"
        for name, tbl in extra:
            line += f" | {name}: " + (f"0x{tbl[idv]:07X}" if idv in tbl else "absent")
        print(line)


if __name__ == "__main__":
    main()
