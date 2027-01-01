"""Write a made-up cartridge for the automatic builds: make_test_rom.py OUT.nes

No game data is in it. It has the size and mapper of the real one, a tiny
original program (colour the screen, count frames), and at each place where
game.toml hooks in only the few bytes that file itself lists. It shows that a
computer can build, link and start RCRness, never that the game plays.
"""
from pathlib import Path
import sys
import tomllib

root = Path(__file__).resolve().parents[1]
prg = bytearray([0xEA]) * 0x20000
for hook in tomllib.loads((root / 'game.toml').read_text(encoding='utf-8')).get('mod_function_hook', []):
    data = bytes.fromhex(hook['bytes'])
    offset = hook['addr'] & 0x3FFF
    for bank in [7] if hook['addr'] >= 0xC000 else range(7):
        prg[bank * 0x4000 + offset:bank * 0x4000 + offset + len(data)] = data
fixed = 7 * 0x4000
program = bytes([
    0x78, 0xD8, 0xA2, 0xFF, 0x9A,                   # SEI, CLD, stack
    0x2C, 0x02, 0x20, 0x10, 0xFB,                   # wait for two vertical blanks
    0x2C, 0x02, 0x20, 0x10, 0xFB,
    0xA9, 0x3F, 0x8D, 0x06, 0x20, 0xA9, 0x00, 0x8D, 0x06, 0x20,     # backdrop colour
    0xA9, 0x21, 0x8D, 0x07, 0x20,
    0xA9, 0x00, 0x8D, 0x06, 0x20, 0x8D, 0x06, 0x20,
    0xA9, 0x80, 0x8D, 0x00, 0x20,                   # NMI on
    0x4C, 0x2B, 0xFF,                               # wait here ($FF2B)
])
nmi = bytes([0xE6, 0x10, 0x40])                     # INC $10, RTI
prg[fixed + 0x3F00:fixed + 0x3F00 + len(program)] = program
assert 0xFF00 + len(program) - 3 == 0xFF2B
prg[fixed + 0x3F40:fixed + 0x3F43] = nmi
prg[fixed + 0x3FFA:fixed + 0x4000] = bytes([0x40, 0xFF, 0x00, 0xFF, 0x42, 0xFF])
Path(sys.argv[1]).write_bytes(b'NES\x1a' + bytes([8, 16, 0x40, 0]) + bytes(8) + prg + bytes(0x20000))
