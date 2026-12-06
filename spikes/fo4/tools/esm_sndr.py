"""List the sound descriptors (SNDR) of a Fallout 4 plugin: FormID and EditorID.

usage: python -I esm_sndr.py <Fallout4.esm> [--prefix UI] [--tsv out.tsv]

Reads the top-level SNDR group only (records zlib-compressed when flag 0x40000 is set). The
EditorIDs are what UIUtils::PlayMenuSound takes, and the FormIDs what a sound table keys on.
"""
import struct
import sys
import zlib

def records(data, start, end):
    off = start
    while off < end:
        typ = data[off:off + 4]
        size = struct.unpack_from('<I', data, off + 4)[0]
        if typ == b'GRUP':
            yield 'GRUP', off, size
            off += size
        else:
            yield typ.decode('ascii', 'replace'), off, size
            off += 24 + size

def subrecords(body):
    off = 0
    big = None
    while off + 6 <= len(body):
        typ = body[off:off + 4]
        size = struct.unpack_from('<H', body, off + 4)[0]
        if typ == b'XXXX':
            big = struct.unpack_from('<I', body, off + 6)[0]
            off += 6 + size
            continue
        if big is not None:
            size, big = big, None
        yield typ, body[off + 6:off + 6 + size]
        off += 6 + size

def main():
    args = sys.argv[1:]
    path = args[0]
    prefix = args[args.index('--prefix') + 1] if '--prefix' in args else ''
    tsv = args[args.index('--tsv') + 1] if '--tsv' in args else None
    data = open(path, 'rb').read()
    hdr = struct.unpack_from('<I', data, 4)[0] + 24
    rows = []
    for typ, off, size in records(data, hdr, len(data)):
        if typ != 'GRUP' or data[off + 8:off + 12] != b'SNDR':
            continue
        for rtyp, roff, rsize in records(data, off + 24, off + size):
            if rtyp != 'SNDR':
                continue
            flags, formid = struct.unpack_from('<II', data, roff + 8)
            body = data[roff + 24:roff + 24 + rsize]
            if flags & 0x40000:
                body = zlib.decompress(body[4:])
            edid = next((v.rstrip(b'\0').decode('cp1252') for t, v in subrecords(body) if t == b'EDID'), '')
            if edid.lower().startswith(prefix.lower()):
                rows.append((formid, edid))
    rows.sort(key=lambda r: r[1].lower())
    for formid, edid in rows:
        print(f'{formid:08X}\t{edid}')
    print(f'{len(rows)} SNDR records' + (f" with EditorID prefix '{prefix}'" if prefix else ''), file=sys.stderr)
    if tsv:
        with open(tsv, 'w', encoding='utf-8', newline='\n') as f:
            f.write('formid\teditorid\n')
            for formid, edid in rows:
                f.write(f'{formid:08X}\t{edid}\n')

if __name__ == '__main__':
    main()
