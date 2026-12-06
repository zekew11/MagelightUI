"""Write the 0.4 spike's menu movie: a minimal ActionScript 3 SWF, no code, one marker shape.

usage: python -I make_swf.py <out.swf>

Fallout 4's Scaleform (GFx 4) plays ActionScript 3 movies. A SWF whose FileAttributes sets the AS3 bit
and has no DoABC gets a plain MovieClip as its root ("root1" to GFx's GetVariable), which is all the
menu needs: Magelight draws its pages at Present, not in the movie. The marker (a translucent bar,
top left) shows that the engine loaded and drew this movie; the product movie will not have one.

This script is the movie's source: the .swf is generated, never edited by hand.
"""
import struct
import sys

STAGE_W, STAGE_H = 1280, 720  # pixels; SWF units are twips (1/20 px)
TW = 20


class Bits:
    def __init__(self):
        self.out = bytearray()
        self.acc = 0
        self.n = 0

    def ub(self, value, nbits):
        for i in range(nbits - 1, -1, -1):
            self.acc = (self.acc << 1) | ((value >> i) & 1)
            self.n += 1
            if self.n == 8:
                self.out.append(self.acc)
                self.acc = 0
                self.n = 0

    def sb(self, value, nbits):
        self.ub(value & ((1 << nbits) - 1), nbits)

    def align(self):
        if self.n:
            self.ub(0, 8 - self.n)
        return bytes(self.out)


def sbits_needed(*values):
    n = 1
    for v in values:
        while not (-(1 << (n - 1)) <= v < (1 << (n - 1))):
            n += 1
    return n


def rect(xmin, xmax, ymin, ymax):
    b = Bits()
    n = sbits_needed(xmin, xmax, ymin, ymax)
    b.ub(n, 5)
    for v in (xmin, xmax, ymin, ymax):
        b.sb(v, n)
    return b.align()


def tag(code, body):
    if len(body) < 0x3F:
        return struct.pack("<H", (code << 6) | len(body)) + body
    return struct.pack("<HI", (code << 6) | 0x3F, len(body)) + body


def define_shape3(shape_id, x, y, w, h, rgba):
    """A filled rectangle (DefineShape3: RGBA fill) from (x, y), w by h, all in twips."""
    body = struct.pack("<H", shape_id) + rect(x, x + w, y, y + h)
    body += bytes([1, 0x00]) + bytes(rgba)  # one solid fill style
    body += bytes([0])                       # no line styles
    b = Bits()
    b.ub(1, 4)  # NumFillBits
    b.ub(0, 4)  # NumLineBits
    # style change: move to (x, y), fill style 0 = 1
    b.ub(0, 1)                      # TypeFlag: non-edge
    b.ub(0, 1); b.ub(0, 1)          # StateNewStyles, StateLineStyle
    b.ub(0, 1); b.ub(1, 1)          # StateFillStyle1, StateFillStyle0
    b.ub(1, 1)                      # StateMoveTo
    mb = sbits_needed(x, y)
    b.ub(mb, 5); b.sb(x, mb); b.sb(y, mb)
    b.ub(1, 1)                      # FillStyle0 = 1 (NumFillBits = 1)
    for dx, dy in ((w, 0), (0, h), (-w, 0), (0, -h)):
        nb = max(sbits_needed(dx, dy), 2)
        b.ub(1, 1); b.ub(1, 1)      # TypeFlag edge, StraightFlag
        b.ub(nb - 2, 4)
        b.ub(1, 1)                  # GeneralLineFlag
        b.sb(dx, nb); b.sb(dy, nb)
    b.ub(0, 6)                      # EndShapeRecord
    return tag(32, body + b.align())


def main():
    out = sys.argv[1]
    tags = b""
    tags += tag(69, struct.pack("<I", 0x08))                       # FileAttributes: ActionScript3
    tags += tag(9, bytes([0, 0, 0]))                               # SetBackgroundColor (unused: alpha 0)
    tags += define_shape3(1, 20 * TW, 20 * TW, 240 * TW, 16 * TW, (0xE0, 0x40, 0xC0, 0xA0))
    tags += tag(26, bytes([0x02]) + struct.pack("<HH", 1, 1))     # PlaceObject2: character 1 at depth 1
    tags += tag(1, b"")                                            # ShowFrame
    tags += tag(0, b"")                                            # End
    header = rect(0, STAGE_W * TW, 0, STAGE_H * TW) + struct.pack("<HH", 30 << 8, 1)  # 30 fps, 1 frame
    body = header + tags
    data = b"FWS" + bytes([15]) + struct.pack("<I", 8 + len(body)) + body
    with open(out, "wb") as f:
        f.write(data)
    print(f"wrote {out} ({len(data)} bytes)")


if __name__ == "__main__":
    main()
