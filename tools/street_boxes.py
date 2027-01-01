"""The game's own 3D map of each place, read from your ROM: street_boxes.py ROM [PLACE in hex]

Every place has a list of boxes at PRG $10000 + ($A822 + 2 * place), ten bytes each, which the game tests
people and objects against ($A379). Depth counts away from the viewer, height up from the ground; on the
console's picture a point is on line 237 - depth - height. See docs/HD2D.md."""
import sys

PLACES = 35


def boxes(prg, place):
    byte = lambda a: prg[0x10000 + (a & 0x3FFF)]
    word = lambda a: byte(a) | byte(a + 1) << 8
    signed = lambda v: v - 65536 if v > 32767 else v
    lean = lambda v: 0.0 if v == 0 else (-1.0 if v & 0x80 else 1.0) * (0.5 if v & 1 else 1.0)
    at, out = word(0xA822 + place * 2), []
    while byte(at) & byte(at + 1) != 0xFF:
        low, high = byte(at), byte(at + 1)
        kind, top = ('solid', low | high << 8)
        if high == 0x7F:
            kind, top = 'building', None                 # no top: nobody gets over it
        elif high == 0x10:
            kind, top = 'end', None                      # the sides of the place
        elif high == 0x81:
            kind, top = 'sloping', low                   # one lower for every step of depth
        elif high & 0xF0 == 0x80:
            kind, top = 'ledge', low                     # carries you from above, open from below
        elif low == high == 0:
            kind = 'ground'
        out.append({'kind': kind, 'top': top, 'near': byte(at + 2), 'far': byte(at + 3),
                    'left': signed(word(at + 4)), 'left_lean': lean(byte(at + 6)),
                    'right': signed(word(at + 7)), 'right_lean': lean(byte(at + 9))})
        at += 10
    return out


if __name__ == '__main__':
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    prg = open(sys.argv[1], 'rb').read()[16:16 + 0x20000]
    for place in [int(sys.argv[2], 16)] if len(sys.argv) > 2 else range(PLACES):
        print(f'place {place:02X}')
        for b in boxes(prg, place):
            edge = lambda s: f"{b[s]:5d}" + (f" {b[s + '_lean']:+.1f}/step" if b[s + '_lean'] else '')
            print(f"  {b['kind']:9} top {'-' if b['top'] is None else b['top']:>3}  depth {b['near']:3d}-{b['far']:3d}"
                  f"  x {edge('left')} to {edge('right')}")
