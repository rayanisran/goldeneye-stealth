"""Turn build_n64.sh's output into a ROM for a flash cart or an emulator:
16 MB, the 16K EEPROM header (scores), the default controller settings.

  python infiltration/finish_rom.py IN.z64 OUT.z64 [--tokens=-level_33]"""
import argparse
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent))
from randomizer import n64rom as n  # noqa: E402

ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
ap.add_argument("base")
ap.add_argument("out")
ap.add_argument("--tokens", default="", help="test: the game's debug tokens, e.g. -level_33")
a = ap.parse_args()

base = pathlib.Path(a.base).read_bytes()
if base[:4] != b"\x80\x37\x12\x40" or len(base) > n.SEED_ROM or len(a.tokens) >= n.TOKEN_LEN:
    sys.exit("not a .z64 from build_n64.sh, or too many tokens")
rom = bytearray(base) + bytes(n.ROM_SIZE - len(base))
rom[n.TOKEN_ROM:n.TOKEN_ROM + n.TOKEN_LEN] = a.tokens.encode("ascii").ljust(n.TOKEN_LEN, b"\0")
block = n.defaults_block({"timer": False})
rom[n.DEFAULTS_ROM:n.DEFAULTS_ROM + len(block)] = block
rom[0x3C:0x3E] = b"ED"
rom[0x3F] = 0x20                # 16K EEPROM
crc = n.cic6102_crc(rom)
rom[0x10:0x14], rom[0x14:0x18] = crc[0].to_bytes(4, "big"), crc[1].to_bytes(4, "big")
bad = [b for b in n.check(bytes(rom)) if b != "no seed"]   # no seed = the randomizer stays off
if bad:
    sys.exit("; ".join(bad))
pathlib.Path(a.out).write_bytes(rom)
print(a.out, "ok")
