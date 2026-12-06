"""Writes ../MagelightScriptDemo.esp: a light plugin (ESL flag) holding one start-game-enabled, run-once quest
(local form 0x800, EditorID MagelightScriptDemoQuest) carrying the script MagelightScriptDemoQuest. That quest is
the demo's script object: only an object, not a global script, can RegisterForExternalEvent, which is how
Magelight's events reach Papyrus on Fallout 4 (docs/PAPYRUS.md). The .esp is committed; re-run after a change here.

usage: python -I make_esp.py

Fallout 4 record layout: a 24-byte record header (type, data size, flags, form id, version-control info, form version
131, unknown), then subrecords (type, uint16 size, data). A quest's VMAD (version 6, object format 2) is the script
list (count; per script: name as uint16 length + bytes, status byte, property count) followed by the quest's fragment
block, here empty: version byte 3, fragment count 0, an empty script name, alias count 0. DNAM's first uint16 holds
the quest flags: 0x0001 start game enabled, 0x0100 run once. All of it matches quests the Creation Kit wrote.
"""
import os
import struct

FORM_VERSION = 131
TES4_LIGHT = 0x200


def sub(typ, data):
    return typ.encode('ascii') + struct.pack('<H', len(data)) + data


def record(typ, form_id, body, flags=0):
    return typ.encode('ascii') + struct.pack('<IIIIHH', len(body), flags, form_id, 0, FORM_VERSION, 0) + body


def group(label, records):
    body = b''.join(records)
    return b'GRUP' + struct.pack('<I', 24 + len(body)) + label.encode('ascii') + struct.pack('<iHHI', 0, 0, 0, 0) + body


def zstr(s):
    return s.encode('cp1252') + b'\0'


def wstr(s):
    raw = s.encode('ascii')
    return struct.pack('<H', len(raw)) + raw


def quest_vmad(script):
    scripts = struct.pack('<hhH', 6, 2, 1) + wstr(script) + struct.pack('<BH', 0, 0)
    fragments = struct.pack('<BH', 3, 0) + wstr('') + struct.pack('<H', 0)
    return scripts + fragments


def main():
    name = 'MagelightScriptDemoQuest'
    qust = record('QUST', 0x01000800,
                  sub('EDID', zstr(name)) +
                  sub('VMAD', quest_vmad(name)) +
                  sub('FULL', zstr('Magelight script demo')) +
                  sub('DNAM', struct.pack('<H', 0x0101) + b'\0' * 10))
    header = record('TES4', 0,
                    sub('HEDR', struct.pack('<fiI', 1.0, 2, 0x801)) +
                    sub('CNAM', zstr('Magelight UI')) +
                    sub('SNAM', zstr('Magelight script demo: the quest that hears Magelight events')) +
                    sub('MAST', zstr('Fallout4.esm')) +
                    sub('DATA', b'\0' * 8),
                    flags=TES4_LIGHT)
    out = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'MagelightScriptDemo.esp')
    with open(out, 'wb') as f:
        f.write(header + group('QUST', [qust]))
    print(f'wrote {out} ({os.path.getsize(out)} bytes)')


if __name__ == '__main__':
    main()
