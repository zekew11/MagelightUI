"""Disassemble a range of the executable, annotating RIP-relative targets with strings and Address Library ids.

usage: python -I disasm.py <exe> <address-library.bin> <rva-hex> [--len N] [--back N]

Needs capstone (pip install capstone; a venv outside the repo is fine). Starts --back bytes before
the RVA (default 0; a start mid-instruction decodes garbage for a few lines) and decodes --len bytes
(default 160). Each RIP-relative operand and each call/jmp target is annotated with the
Address Library id at that RVA and, when it points at a printable NUL-terminated string, the string.
"""
import struct
import sys

import capstone

sys.path.insert(0, __file__.rsplit("\\", 1)[0].rsplit("/", 1)[0])
from rtti_scan import load_pe, rva_to_off  # noqa: E402


def load_bin(path):
    b = open(path, "rb").read()
    count = struct.unpack_from("<Q", b, 0)[0]
    off2id = {}
    for i in range(count):
        idv, offv = struct.unpack_from("<QQ", b, 8 + i * 16)
        off2id.setdefault(offv, idv)
    return off2id


def main():
    args = sys.argv[1:]
    def opt(name, default):
        if name in args:
            i = args.index(name)
            v = int(args[i + 1], 0)
            del args[i:i + 2]
            return v
        return default
    length = opt("--len", 160)
    back = opt("--back", 0)
    exe, binpath, rva = args[0], args[1], int(args[2], 16)
    data, _, secs = load_pe(exe)
    off2id = load_bin(binpath)
    start = rva - back
    off = rva_to_off(secs, start)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    md.detail = True

    def note(t):
        s = []
        if t in off2id:
            s.append(f"id {off2id[t]}")
        o = rva_to_off(secs, t)
        if o is not None:
            end = data.find(b"\0", o, o + 80)
            if end > o + 2:
                raw = data[o:end]
                if all(32 <= c < 127 for c in raw):
                    s.append(repr(raw.decode()))
        return ("  ; " + ", ".join(s)) if s else ""

    for ins in md.disasm(data[off:off + length], start):
        extra = ""
        for op in ins.operands:
            if op.type == capstone.x86.X86_OP_MEM and op.mem.base == capstone.x86.X86_REG_RIP:
                t = ins.address + ins.size + op.mem.disp
                extra = f"  [0x{t:07X}]" + note(t)
            elif op.type == capstone.x86.X86_OP_IMM and ins.mnemonic in ("call", "jmp") or (
                    op.type == capstone.x86.X86_OP_IMM and ins.mnemonic.startswith("j")):
                extra = note(op.imm)
        mark = ">>" if ins.address == rva else "  "
        print(f"{mark}0x{ins.address:07X}  {ins.bytes.hex():<24} {ins.mnemonic} {ins.op_str}{extra}")


if __name__ == "__main__":
    main()
