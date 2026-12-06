"""Writes data/MgSpikeD7.esp: one activator (local form 0x800, EditorID MgSpikeD7Receiver) carrying the script
MgSpikeD7Receiver, so a placed copy is a script instance that can RegisterForExternalEvent (D7 spike).

usage: python -I make_esp.py

Fallout 4 record layout: a 24-byte record header (type, data size, flags, form id, version-control info, form version
131, unknown), then subrecords (type, uint16 size, data). VMAD version 6, object format 2: script count, then each
script's name (uint16 length + bytes), status byte and property count.
"""
import os
import struct

FORM_VERSION = 131


def sub(typ, data):
    return typ.encode('ascii') + struct.pack('<H', len(data)) + data


def record(typ, form_id, body, flags=0):
    return typ.encode('ascii') + struct.pack('<IIIIHH', len(body), flags, form_id, 0, FORM_VERSION, 0) + body


def group(label, records):
    body = b''.join(records)
    return b'GRUP' + struct.pack('<I', 24 + len(body)) + label.encode('ascii') + struct.pack('<iHHI', 0, 0, 0, 0) + body


def zstr(s):
    return s.encode('cp1252') + b'\0'


def vmad(scripts):
    out = struct.pack('<hhH', 6, 2, len(scripts))
    for name in scripts:
        raw = name.encode('ascii')
        out += struct.pack('<H', len(raw)) + raw + struct.pack('<BH', 0, 0)
    return out


def main():
    acti = record('ACTI', 0x01000800,
                  sub('EDID', zstr('MgSpikeD7Receiver')) +
                  sub('VMAD', vmad(['MgSpikeD7Receiver'])) +
                  sub('OBND', b'\0' * 12))
    header = record('TES4', 0,
                    sub('HEDR', struct.pack('<fiI', 1.0, 1, 0x801)) +
                    sub('CNAM', zstr('Magelight FO4 port')) +
                    sub('SNAM', zstr('D7 spike: one activator carrying MgSpikeD7Receiver')) +
                    sub('MAST', zstr('Fallout4.esm')) +
                    sub('DATA', b'\0' * 8))
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'data', 'MgSpikeD7.esp')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, 'wb') as f:
        f.write(header + group('ACTI', [acti]))
    print(f'wrote {out} ({os.path.getsize(out)} bytes)')


if __name__ == '__main__':
    main()
