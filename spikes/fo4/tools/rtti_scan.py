"""Scan an x64 MSVC executable's RTTI: type name -> vtable RVA(s), mapped to Address Library ids.

usage: python -I rtti_scan.py <exe> <address-library.bin> <regex> [--slots N]

Finds TypeDescriptors (".?AV...@@" / ".?AU...@@"), the CompleteObjectLocators that point at them
(x64: signature 1, pSelf == own RVA), and the vtables that follow a pointer to each COL. With
--slots it also prints the first N vtable slots as RVAs (and their ids, when the bin has one).
The address-library bin (F4SE "V0") is: u64 count, then count x {u64 id, u64 offset}.
"""
import re
import struct
import sys


def load_pe(path):
    data = open(path, "rb").read()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    optsize = struct.unpack_from("<H", data, pe + 20)[0]
    imagebase = struct.unpack_from("<Q", data, pe + 24 + 24)[0]
    secs = []
    off = pe + 24 + optsize
    for i in range(nsec):
        name = data[off:off + 8].rstrip(b"\0").decode("ascii", "replace")
        vsize, va, rawsize, rawptr = struct.unpack_from("<IIII", data, off + 8)
        secs.append((name, va, vsize, rawptr, rawsize))
        off += 40
    return data, imagebase, secs


def rva_to_off(secs, rva):
    for _, va, vsize, rawptr, rawsize in secs:
        if va <= rva < va + max(vsize, rawsize):
            return rawptr + (rva - va) if rva - va < rawsize else None
    return None


def off_to_rva(secs, off):
    for _, va, vsize, rawptr, rawsize in secs:
        if rawptr <= off < rawptr + rawsize:
            return va + (off - rawptr)
    return None


def main():
    exe, binpath, pattern = sys.argv[1], sys.argv[2], sys.argv[3]
    slots = int(sys.argv[sys.argv.index("--slots") + 1]) if "--slots" in sys.argv else 0
    rx = re.compile(pattern)
    data, imagebase, secs = load_pe(exe)
    sec = {s[0]: s for s in secs}

    # address library: offset -> id
    b = open(binpath, "rb").read()
    count = struct.unpack_from("<Q", b, 0)[0]
    off2id = {}
    for i in range(count):
        idv, offv = struct.unpack_from("<QQ", b, 8 + i * 16)
        off2id.setdefault(offv, idv)

    # TypeDescriptors: name at TD+0x10
    tds = {}
    for m in re.finditer(rb"\.\?A[VU][A-Za-z0-9_@?$<>,: ]+?@@\x00", data):
        name = m.group(0)[:-1].decode("ascii", "replace")
        short = name[4:-2]
        if not rx.search(short):
            continue
        td_off = m.start() - 0x10
        td_rva = off_to_rva(secs, td_off)
        if td_rva is not None:
            tds[td_rva] = short

    # COLs in .rdata: sig 1, pTypeDescriptor in tds, pSelf == own rva
    name, va, vsize, rawptr, rawsize = sec[".rdata"]
    rdata = data[rawptr:rawptr + rawsize]
    cols = {}
    for i in range(0, len(rdata) - 0x18, 4):
        sig, objoff, cdoff, tdrva = struct.unpack_from("<IIII", rdata, i)
        if sig != 1 or tdrva not in tds:
            continue
        pself = struct.unpack_from("<I", rdata, i + 0x14)[0]
        if pself != va + i:
            continue
        cols[imagebase + va + i] = (tds[tdrva], objoff)

    # vtables: a qword equal to a COL VA; the vtable starts right after it
    results = []
    for i in range(0, len(rdata) - 8, 8):
        q = struct.unpack_from("<Q", rdata, i)[0]
        if q in cols:
            vt_rva = va + i + 8
            tname, objoff = cols[q]
            results.append((tname, objoff, vt_rva))

    for tname, objoff, vt_rva in sorted(results):
        idv = off2id.get(vt_rva)
        print(f"{tname:<60} subobj+0x{objoff:<4X} vtable +0x{vt_rva:08X}  id {idv if idv is not None else '-'}")
        for s in range(slots):
            o = rva_to_off(secs, vt_rva + s * 8)
            fn = struct.unpack_from("<Q", data, o)[0] - imagebase
            print(f"      [{s:2}] +0x{fn:08X}  id {off2id.get(fn, '-')}")


if __name__ == "__main__":
    main()
