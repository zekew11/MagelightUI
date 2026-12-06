"""Write Fallout 4's magelightfocus.swf: a blank ActionScript 3 movie for Magelight's engine menus.

usage: python -I make_magelightfocus.py <out.swf>

Fallout 4's Scaleform (GFx 4) plays only ActionScript 3 movies; Skyrim's interface/magelightfocus.swf is ActionScript 2.
A SWF whose FileAttributes sets the AS3 bit and has no DoABC gets a plain MovieClip as its root ("root1" to GFx), which
is all the menus need: they exist for their engine semantics (the cursor, the menu input context, the pause) and draw
nothing. Built from spikes/fo4/0.4-menus/swf/make_swf.py, which loaded and drew in game (docs/FO4_RESEARCH.md 0.4),
less its marker shape. This script is the movie's source: interface/fo4/magelightfocus.swf is generated, never edited
by hand, and build.ps1 stages it to Data/Interface/.
"""
import struct
import sys

STAGE_W, STAGE_H = 1280, 720  # pixels; SWF units are twips (1/20 px)
TW = 20


def rect(xmin, xmax, ymin, ymax):
    n = 1
    for v in (xmin, xmax, ymin, ymax):
        while not (-(1 << (n - 1)) <= v < (1 << (n - 1))):
            n += 1
    bits = format(n, "05b") + "".join(format(v & ((1 << n) - 1), f"0{n}b") for v in (xmin, xmax, ymin, ymax))
    bits += "0" * (-len(bits) % 8)
    return bytes(int(bits[i:i + 8], 2) for i in range(0, len(bits), 8))


def tag(code, body):
    return struct.pack("<H", (code << 6) | len(body)) + body


def main():
    out = sys.argv[1]
    tags = tag(69, struct.pack("<I", 0x08))   # FileAttributes: ActionScript 3
    tags += tag(9, bytes([0, 0, 0]))           # SetBackgroundColor (unused: the menu has no background)
    tags += tag(1, b"")                        # ShowFrame
    tags += tag(0, b"")                        # End
    header = rect(0, STAGE_W * TW, 0, STAGE_H * TW) + struct.pack("<HH", 30 << 8, 1)  # 30 fps, 1 frame
    body = header + tags
    data = b"FWS" + bytes([15]) + struct.pack("<I", 8 + len(body)) + body
    with open(out, "wb") as f:
        f.write(data)
    print(f"wrote {out} ({len(data)} bytes)")


if __name__ == "__main__":
    main()
