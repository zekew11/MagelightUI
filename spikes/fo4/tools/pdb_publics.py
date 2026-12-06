"""Minimal PDB 7.0 reader: print the public and global symbols (name, section, offset).
usage: python -I pdb_publics.py <file.pdb> <out.tsv>"""
import struct, sys
p, out = sys.argv[1], sys.argv[2]
d = open(p, "rb").read()
assert d[:29] == b"Microsoft C/C++ MSF 7.00\r\n\x1aDS", "not an MSF 7 file"
bs, fpm, nblocks, dirbytes, _, dirmap = struct.unpack_from("<IIIIII", d, 32)
def blk(i): return d[i * bs:(i + 1) * bs]
ndirblocks = (dirbytes + bs - 1) // bs
dirblocks = struct.unpack_from(f"<{ndirblocks}I", blk(dirmap))
dirdata = b"".join(blk(b) for b in dirblocks)[:dirbytes]
nstreams = struct.unpack_from("<I", dirdata, 0)[0]
sizes = list(struct.unpack_from(f"<{nstreams}I", dirdata, 4))
pos = 4 + 4 * nstreams; streams = []
for s in sizes:
    n = 0 if s == 0xFFFFFFFF else (s + bs - 1) // bs
    bl = struct.unpack_from(f"<{n}I", dirdata, pos); pos += 4 * n
    streams.append(b"".join(blk(b) for b in bl)[:max(s, 0) if s != 0xFFFFFFFF else 0])
dbi = streams[3]
symrec = struct.unpack_from("<H", dbi, 20)[0]   # SymRecordStream index
sr = streams[symrec]
rows = 0
with open(out, "w", encoding="utf-8") as f:
    i = 0
    while i + 4 <= len(sr):
        reclen, kind = struct.unpack_from("<HH", sr, i)
        if kind in (0x110E, 0x110C, 0x110D, 0x1127, 0x1125):  # S_PUB32, S_LDATA32, S_GDATA32, S_LPROCREF, S_PROCREF
            if kind == 0x110E:
                _, off, seg = struct.unpack_from("<IIH", sr, i + 4); name = sr[i + 14:i + 2 + reclen].split(b"\0")[0]
            elif kind in (0x110C, 0x110D):
                _, off, seg = struct.unpack_from("<IIH", sr, i + 4); name = sr[i + 14:i + 2 + reclen].split(b"\0")[0]
            else:
                i += 2 + reclen; continue
            f.write(f"{seg}\t{off:x}\t{name.decode('utf-8','replace')}\n"); rows += 1
        i += 2 + reclen
print("symbols", rows, "streams", nstreams)
