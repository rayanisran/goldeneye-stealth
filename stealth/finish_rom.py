"""Turn build_n64.sh's output into a ROM for a flash cart or an emulator:
16 MB, the default controller settings. The game ID stays GoldenEye's own: flash
carts pick the save chip by it, and the scores fit in that chip (stealth.c).

  python stealth/finish_rom.py IN.z64 OUT.z64 [--tokens=-level_33]"""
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
if rom[0x3B:0x3F] != b"NGEE":
    sys.exit("the game ID isn't GoldenEye's: flash carts wouldn't save the scores")
crc = n.cic6102_crc(rom)
rom[0x10:0x14], rom[0x14:0x18] = crc[0].to_bytes(4, "big"), crc[1].to_bytes(4, "big")
# no seed = the randomizer stays off, so its 16K EEPROM isn't needed either
bad = [b for b in n.check(bytes(rom)) if b != "no seed" and "EEPROM" not in b]
if bad:
    sys.exit("; ".join(bad))
pathlib.Path(a.out).write_bytes(rom)
print(a.out, "ok")
