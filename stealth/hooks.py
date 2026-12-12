"""Puts Stealth's calls into the game's source (src/game/*.c).

The PC port and the original decomp (the N64 ROM) have the same code around
every place, so one script serves both trees. Both already carry the
randomizer's hooks, which some of these sit beside.

    python stealth/hooks.py TREE [--n64]
"""
import re
import sys
from pathlib import Path

ON, OFF = "#ifdef GE_STEALTH\n", "#endif\n"


def after(anchor, code):
    return anchor, lambda m: m.group(0) + ON + code + OFF


def before(anchor, code):
    return anchor, lambda m: ON + code + OFF + m.group(0)


def without(anchor):
    return anchor, lambda m: "#ifndef GE_STEALTH\n" + m.group(0) + OFF


def instead(anchor, code):
    return anchor, lambda m: ON + code + "#else\n" + m.group(0) + OFF


def line(text):
    return r"^" + re.escape(text) + r"[^\n]*\n"


INCLUDE = after(line('#include "rando.h"'), '#include "stealth.h"\n')

EEP_ON = "#ifdef STEALTH_EEPROM\n"
TIMES = "        save = stealthTimes();   /* the folders share their times */\n"


def eeprom(anchor, code, keep=""):
    """code at the anchor's place (keep: `anchor` stays, after it)"""
    return anchor, lambda m: EEP_ON + code + (OFF + m.group(0) if keep else "#else\n" + m.group(0) + OFF)


OFFSET = line("        offset = ((difficulty * max_level) + levelid) * 10;")
EEPROM = [   # file2.c: stealth.c's layout of the save chip
    eeprom(r"^            joyGamePakLongWrite\(\(\(\(u32\)\(\(save - &saves[^\n]*\n",
           "            stealthFolderWrite(save, (s32)(save - &saves[SAVESLOT1]));\n"),
    eeprom(line("        joyGamePakLongRead(4, &saves, sizeof(save_data) * 5);"),
           "        stealthFoldersRead(saves);\n"),
    eeprom(OFFSET + r"(?=[^}]*\{[^}]*time = )", TIMES, keep="y"),
    eeprom(OFFSET + r"(?=[^}]*\{[^}]*save->times\[index\] &= )", TIMES, keep="y"),
]

HOOKS = {
    "lv.c": [
        INCLUDE,
        after(line("    randoStageLoad(stage);"), "    stealthStageLoad(stage);\n"),
        after(line("    randoTick();"), "    stealthTick();\n"),
        after(line("    gDPSetScissor(DL++, G_SC_NON_INTERLACE, 0, 0, viGetX(), viGetY());"),
              "    DL = stealthRender(DL);\n"),
    ],
    "file.c": [
        INCLUDE,
        before(line("    if (-1 < briefingpage && randoStageCompleted("), "    stealthStageCompleted();\n"),
    ],
    "file2.c": [
        INCLUDE,
        before(line("        if (randoStageStatus(levelid, difficulty, &randostatus))"),
               "        return stealthStageStatus(levelid, difficulty);   /* every level is open */\n"),
    ] + EEPROM,
    "objective_status.c": [
        INCLUDE,
        after(r"^    int objective;\n(?=\s*\n    for \(objective = 0; objective < objectiveGetCount)",
              "    if (stealthDetected())\n    {\n        return FALSE;   /* the points ran out */\n    }\n"),
    ],
    "propobj.c": [
        INCLUDE,
        before(line("\t\t\t\t\tbottom_pad->timer += g_ClockTimer;"), "\t\t\t\t\tstealthSeen(STEALTH_BY_CAMERA);\n"),
        after(r"playerProp2->pos\.f\[1\]\) != 0\)\)[^\n]*\n\s*\{\n\s*obj->flags \|= PROPFLAG_INMOTION;\n",
              "\t\t\t\t\t\t\tstealthSeen(STEALTH_BY_TURRET);\n"),
    ],
    "front.c": [
        INCLUDE,
        after(line("        num = DIFFICULTY_00;"), "        num = DIFFICULTY_007;\n"),
        before(line("    if (mission_failed_or_aborted || g_isBondKIA)"),
               "    if (stealthDetected())\n    {\n        return 0;\n    }\n"),
        before(line("    else if (mission_failed_or_aborted)"),
               "    else if (stealthDetected())\n    {\n        text = (char *)\" DETECTED\\n\";\n"
               "        phi_v1 = 0x78000000 | 0xFF;\n    }\n"),
        before(line("    text = langGet(getStringID(LTITLE, TITLE_STR_105_TIME));"),
               "    DL = stealthReportRender(DL, y2 + 0xA9);\n"),
        after(line("    targettime = solo_target_time_array["), "    targettime = 0;   /* no Target row */\n"),
        instead(r"^    if \(g_NewCheatUnlocked\)\n", "    if (stealthNewBest())\n"),   # the sound
        without(r"^    if \(g_NewCheatUnlocked\) \{\n(?:        [^\n]*\n)+    \}\n"),   # "[New Cheat Available]"
        before(r"^    /\*\*\n     \* Draw the checkmark for completed difficulties\.\n",
               "    DL = stealthDifficultyRender(DL, mission_folder_setup_entries[briefingpage].mission_num);\n"),
    ],
}


def main():
    tree = Path(sys.argv[1])
    for name, hooks in HOOKS.items():
        path = tree / "src/game" / name
        raw = path.read_bytes()
        crlf = b"\r\n" in raw
        src = raw.decode("utf-8", "surrogateescape").replace("\r\n", "\n")
        if "GE_STEALTH" in src:
            sys.exit(f"{path}: already hooked")
        for anchor, put in hooks:
            src, n = re.subn(anchor, put, src, flags=re.M)
            if n != 1:
                sys.exit(f"{path}: {n} places match {anchor!r}, want 1")
        path.write_bytes(src.replace("\n", "\r\n" if crlf else "\n").encode("utf-8", "surrogateescape"))
    if "--n64" in sys.argv:
        for sec in ("text", "data", "rodata", "bss"):
            path = tree / f"ld/game.{sec}.ld.inc"
            src = path.read_text()
            anchor = f"      build/OUTCODE/src/game/rando.o (.{sec});\n"
            assert src.count(anchor) == 1, path
            path.write_text(src.replace(anchor, anchor + anchor.replace("rando.o", "stealth.o")), newline="\n")
    print("hooks in place")


main()
