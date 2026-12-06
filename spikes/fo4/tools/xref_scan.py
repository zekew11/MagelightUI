"""Find code that references a string, and the calls that follow each reference.

usage: python -I xref_scan.py <exe> <address-library.bin> <string> [<string> ...] [--window N] [--wide]

For each string (ASCII, NUL-terminated; --wide also tries UTF-16): every RIP-relative `lea`/`mov`
in .text that points at it, then the direct `call rel32` targets in the next N bytes (default 48),
each with its Address Library id when the bin has one. A target called after many different
strings (e.g. UI::RegisterMenu after every menu name) shows up in the summary at the end.
No disassembler: it matches `[REX] 8D|8B modrm(mod=00,rm=101) disp32` and `E8 rel32` only, so a
hit is a lead to check, not a proof.
"""
import collections
import struct
import sys

sys.path.insert(0, __file__.rsplit("\\", 1)[0].rsplit("/", 1)[0])
from rtti_scan import load_pe, off_to_rva, rva_to_off  # noqa: E402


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
    window = 48
    if "--window" in args:
        i = args.index("--window")
        window = int(args[i + 1])
        del args[i:i + 2]
    wide = "--wide" in args
    args = [a for a in args if a != "--wide"]
    exe, binpath, strings = args[0], args[1], args[2:]
    data, _, secs = load_pe(exe)
    off2id = load_bin(binpath)
    text = next(s for s in secs if s[0] == ".text")
    t_rva, t_vsize, t_raw, t_rawsize = text[1], text[2], text[3], text[4]
    tdata = data[t_raw:t_raw + t_rawsize]

    # index every RIP-relative lea/mov target once
    refs = collections.defaultdict(list)  # target rva -> [instr rva]
    for i in range(len(tdata) - 7):
        b0 = tdata[i]
        if b0 in (0x48, 0x4C) and tdata[i + 1] in (0x8D, 0x8B) and (tdata[i + 2] & 0xC7) == 0x05:
            disp = struct.unpack_from("<i", tdata, i + 3)[0]
            rva = t_rva + i
            refs[rva + 7 + disp].append(rva)

    def calls_after(rva):
        out = []
        o = rva - t_rva
        for j in range(o + 7, min(o + 7 + window, len(tdata) - 5)):
            if tdata[j] == 0xE8:
                tgt = t_rva + j + 5 + struct.unpack_from("<i", tdata, j + 1)[0]
                if t_rva <= tgt < t_rva + t_vsize:
                    out.append(tgt)
        return out

    seen_targets = collections.Counter()
    for s in strings:
        pats = [s.encode() + b"\0"]
        if wide:
            pats.append(s.encode("utf-16-le") + b"\0\0")
        for pat in pats:
            start = 0
            while True:
                off = data.find(pat, start)
                if off < 0:
                    break
                start = off + 1
                if off > 0 and data[off - 1] != 0:
                    continue  # a suffix of a longer string
                srva = off_to_rva(secs, off)
                if srva is None:
                    continue
                print(f"'{s}' at 0x{srva:07X}: {len(refs.get(srva, []))} refs")
                for r in refs.get(srva, []):
                    cs = calls_after(r)
                    seen_targets.update(set(cs))
                    desc = ", ".join(f"0x{c:07X}" + (f"(id {off2id[c]})" if c in off2id else "") for c in cs[:4])
                    print(f"    ref 0x{r:07X}: calls {desc}")
    print("\ncall targets seen after more than one string:")
    for tgt, n in seen_targets.most_common(15):
        if n > 1:
            print(f"  0x{tgt:07X} x{n}" + (f" id {off2id[tgt]}" if tgt in off2id else " (no id)"))


if __name__ == "__main__":
    main()
