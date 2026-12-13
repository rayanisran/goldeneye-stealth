/*
 * GoldenEye Stealth (see stealth.h).
 *
 * "Seen" = an enemy has spotted Bond and has a clear line to him right now.
 * Spotting is the game's own: a guard notices Bond by its field of view, its
 * range and a chance roll, and keeps him in mind for 10 seconds after the last
 * clear look (chrSawTargetRecently). Only the line is tested here, every
 * frame, because the guards' scripts test it at odd moments. The test must not
 * touch the guard: chrCanSeeBond also renews its memory, which would change
 * how the guards behave.
 */

#include <ultra64.h>
#include <bondconstants.h>
#include <bondtypes.h>
#include <PR/gbi.h>
#include <gbi_extension.h>
#include "stealth.h"

#ifdef GE_STEALTH

#include <string.h>
#include "bondview.h"
#include "boss.h"
#include "chr.h"
#include "chraction.h"
#include "file.h"
#include "fr.h"
#include "front.h"
#include "joy.h"
#include "lv.h"
#include "mpmenu.h"
#include "player.h"
#include "ramromreplay.h"
#include "stan.h"
#include "textrelated.h"

#ifdef PORT
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#define MAKE_DIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MAKE_DIR(p) mkdir(p, 0777)
#endif
#include "system.h"
#include "fs.h"
#endif

#define LEVELS          20      /* SP_LEVEL_* */
#define DIFFS           4
#define LINES_PER_FRAME 8       /* guards tested per frame after the last one that saw Bond (N64 speed) */
#define FAIL_HOLD       30      /* ticks at 0 before the fade */
#define FAIL_FADE       90.0f   /* ticks the fade to black takes */
#define SILVER          500
#define GOLD            800

#define INK_HIDDEN      0xF4F4F4FF
#define INK_ALERT       0xFFD040FF   /* out of sight, but a guard still has Bond in mind */
#define INK_SEEN        0xFF4030FF

static s32 s_level = -1;        /* SP_LEVEL_* in play, -1 = none */
static s32 s_diff;
static s32 s_started;           /* play has begun (after the intro) */
static s32 s_points;
static s32 s_ticks;             /* time in play, 60ths */
static s32 s_clock;             /* the game's mission time at the last tick */
static s32 s_seenNow;           /* seen this frame */
static s32 s_alert;             /* a guard has Bond in mind */
static s32 s_prop;              /* bits: STEALTH_BY_CAMERA, STEALTH_BY_TURRET since the last tick */
static s32 s_lastSeer;          /* guard slot that saw Bond last */
static s32 s_next;              /* where the next frame's search starts */
static s32 s_failed;            /* 0 points: kept until the next level, for the report */
static s32 s_failTicks;
static s32 s_fading, s_ended;

/* the last completed level, for the statistics page */
static s32 s_resLevel = -1, s_resDiff, s_resPoints, s_resTicks, s_resBest;

/* ------------------------------------------------------------ best scores */

typedef struct
{
    char magic[4];              /* "GEIF" */
    u32  version;
    u32  best[LEVELS][DIFFS];   /* 0 = none, else (points + 1) << 20 | (0xFFFFF - time in 1/10 s) */
} StealthScores;                  /* bigger = better: points first, then the shorter time */

static StealthScores s_scores;
static s32 s_scoresLoaded;

static u32 scorePack(s32 points, s32 ticks)
{
    s32 t = ticks / 6;

    return ((u32)(points + 1) << 20) | (u32)(0xFFFFF - (t > 0xFFFFE ? 0xFFFFE : t));
}

static s32 scorePoints(u32 score)
{
    return (s32)(score >> 20) - 1;
}

#ifdef PORT

static void stealthLog(const char *fmt, ...)
{
    char line[256], stamp[32];
    time_t now = time(NULL);
    va_list ap;
    FILE *f;

    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (getenv("GE_STEALTH_DEBUG"))
    {
        osSyncPrintf("STEALTH: %s", line);
    }
    MAKE_DIR(sysResolvePath("$S/stealth"));
    f = fopen(sysResolvePath("$S/stealth/log.txt"), "a");
    if (f != NULL)
    {
        strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", localtime(&now));
        fprintf(f, "%s  %s", stamp, line);
        fclose(f);
    }
}

#endif

#ifndef STEALTH_EEPROM

static void scoresRead(void)
{
    FILE *f = fopen(sysResolvePath("$S/stealth/scores.bin"), "rb");

    if (f != NULL)
    {
        if (fread(&s_scores, sizeof(s_scores), 1, f) != 1)
        {
            s_scores.magic[0] = 0;
        }
        fclose(f);
    }
}

static void scoresWrite(void)
{
    FILE *f = fopen(sysResolvePath("$S/stealth/scores.bin"), "wb");

    if (f == NULL)
    {
        stealthLog("can't write scores.bin\n");
        return;
    }
    fwrite(&s_scores, sizeof(s_scores), 1, f);
    fclose(f);
}

#else

/*
 * GoldenEye's own chip, a 4K EEPROM: 64 blocks of 8 bytes. (Flash carts pick
 * the chip by the game's ID, so the ROM can't count on a bigger one.) The game
 * fills it all, mostly with best times: 76 bytes in each of 5 folder slots.
 * Here the folders share one set of times, which leaves room for the scores:
 *
 *   blocks 0-3     the game's own header
 *   blocks 4-18    5 folder slots, 3 blocks each: all but the times
 *   blocks 19-62   EepScores
 */
#define EEP_FOLDERS      4
#define EEP_FOLDER_SIZE  24
#define EEP_SCORES       19
#define SCORE_BITS       27     /* points + 1: 10, time in 1/10 s: 17 (3.6 hours) */
#define TIME_MAX         0x1FFFF

typedef struct
{
    char magic[4];              /* "GES1" */
    u8   scores[LEVELS * DIFFS * SCORE_BITS / 8];
    u8   times[sizeof(((save_data *)0)->times)];
    u8   unused[2];
} EepScores;

#define EEP_BLOCKS (sizeof(EepScores) / 8)
typedef char eepFits[EEP_SCORES + EEP_BLOCKS <= 64 && sizeof(EepScores) % 8 == 0 ? 1 : -1];

void fileGenerateCRC(u8 *addressA, u8 *addressB, save_data *retval);   /* crc.c */

static u64 s_eep[EEP_BLOCKS], s_shadow[EEP_BLOCKS];   /* s_shadow: what the EEPROM holds */
static s32 s_eepOk;
static save_data s_times;       /* only its times are used */

static u32 bitsGet(u8 *p, s32 bit, s32 n)
{
    u32 v = 0;

    for (; n > 0; n--, bit++)
    {
        v = v << 1 | (p[bit >> 3] >> (7 - (bit & 7)) & 1);
    }
    return v;
}

static void bitsPut(u8 *p, s32 bit, s32 n, u32 v)
{
    for (bit += n - 1; n > 0; n--, bit--, v >>= 1)
    {
        p[bit >> 3] = (p[bit >> 3] & ~(0x80 >> (bit & 7))) | ((v & 1) << (7 - (bit & 7)));
    }
}

static void scoresRead(void)
{
    EepScores *e = (EepScores *)s_eep;
    s32 i, points;

    /* one bad answer must not cost the scores: the next save would write over them */
    for (i = 0; i < 8 && !s_eepOk; i++)
    {
        s_eepOk = joyGamePakProbe() != 0
            && joyGamePakLongRead(EEP_SCORES, (u8 *)s_shadow, sizeof(s_shadow)) == 0;
    }
    if (!s_eepOk)
    {
        return;                 /* no chip: kept until power-off */
    }
    memcpy(s_eep, s_shadow, sizeof(s_eep));
    if (memcmp(e->magic, "GES1", 4) != 0)
    {
        return;
    }
    for (i = 0; i < LEVELS * DIFFS; i++)
    {
        points = (s32)bitsGet(e->scores, i * SCORE_BITS, 10) - 1;
        if (points >= 0 && points <= STEALTH_POINTS)
        {
            s_scores.best[i / DIFFS][i % DIFFS] =
                (u32)(points + 1) << 20 | (0xFFFFF - bitsGet(e->scores, i * SCORE_BITS + 10, 17));
        }
    }
    memcpy(s_times.times, e->times, sizeof(e->times));
    memcpy(s_scores.magic, "GEIF", 4);
    s_scores.version = 1;
}

static void scoresWrite(void)
{
    EepScores *e = (EepScores *)s_eep;
    u32 best, t;
    s32 i;

    if (!s_eepOk)
    {
        return;
    }
    bzero(s_eep, sizeof(s_eep));
    memcpy(e->magic, "GES1", 4);
    for (i = 0; i < LEVELS * DIFFS; i++)
    {
        best = s_scores.best[i / DIFFS][i % DIFFS];
        if (best != 0)
        {
            t = 0xFFFFF - (best & 0xFFFFF);
            bitsPut(e->scores, i * SCORE_BITS, 10, best >> 20);
            bitsPut(e->scores, i * SCORE_BITS + 10, 17, t > TIME_MAX ? TIME_MAX : t);
        }
    }
    memcpy(e->times, s_times.times, sizeof(e->times));
    for (i = 0; i < (s32)EEP_BLOCKS; i++)
    {
        if (s_eep[i] != s_shadow[i])
        {
            /* a failed write leaves the shadow as it was: the next save tries again */
            if (joyGamePakLongWrite(EEP_SCORES + i, (u8 *)&s_eep[i], 8) == 0)
            {
                s_shadow[i] = s_eep[i];
            }
        }
    }
}

#endif

static void scoresLoad(void)
{
    if (s_scoresLoaded)
    {
        return;
    }
    s_scoresLoaded = TRUE;
    scoresRead();
    if (memcmp(s_scores.magic, "GEIF", 4) != 0 || s_scores.version != 1)
    {
        bzero(&s_scores, sizeof(s_scores));
        memcpy(s_scores.magic, "GEIF", 4);
        s_scores.version = 1;
    }
}

#ifdef STEALTH_EEPROM

save_data *stealthTimes(void)
{
    scoresLoad();
    return &s_times;
}

void stealthFoldersRead(save_data *saves)
{
    u64 buf[EEP_FOLDER_SIZE / 8];
    s32 i;

    for (i = 0; i < 5; i++)
    {
        joyGamePakLongRead(EEP_FOLDERS + i * (EEP_FOLDER_SIZE / 8), (u8 *)buf, sizeof(buf));
        bzero(&saves[i], sizeof(save_data));
        memcpy(&saves[i], buf, sizeof(buf));
    }
}

/* the folder, then its new time if it has one */
void stealthFolderWrite(save_data *save, s32 slot)
{
    s32 head = (s32)(save->times - (u8 *)save);
    u64 buf[EEP_FOLDER_SIZE / 8];

    bzero(save->times, sizeof(save_data) - head);
    fileGenerateCRC(&save->completion_bitflags, (u8 *)(save + 1), save);
    memcpy(buf, save, sizeof(buf));
    joyGamePakLongWrite(EEP_FOLDERS + slot * (EEP_FOLDER_SIZE / 8), (u8 *)buf, sizeof(buf));
    scoresLoad();
    scoresWrite();
}

#endif

/* ------------------------------------------------------------ who sees Bond */

static s32 isAlly(ChrRecord *chr)
{
    switch (chr->bodynum)
    {
        case BODY_Trevelyan_006:
        case BODY_Valentin_:
        case BODY_Natalya_Skirt:
        case BODY_Natalya_Jungle_Fatigues:
        case BODY_Naval_Officer:
            return TRUE;
    }
    return FALSE;
}

/* armed, on his feet, against Bond, and has noticed him in the last 10 s */
static s32 isWatching(ChrRecord *chr)
{
    return chr->model != NULL && chr->prop != NULL
        && chr->actiontype != ACT_DIE && chr->actiontype != ACT_DEAD && chr->actiontype != ACT_SURRENDER
        && (chr->weapons_held[0] != NULL || chr->weapons_held[1] != NULL)
        && chrSawTargetRecently(chr) && !isAlly(chr);
}

/* chrCanSeeBond's line test without its side effect on the guard */
static s32 lineToBond(ChrRecord *chr)
{
    PropRecord *bond = getCurrentPlayerProp();
    StandTile *stan = chr->prop->stan;
    f32 height = chr->chrheight - 20.0f;
    s32 was = chr->hidden & CHRHIDDEN_MOVING;
    s32 clear;

    chr->hidden |= CHRHIDDEN_MOVING;            /* he doesn't block his own view */
    bondviewUpdateGuardTankFlagsRelated(bond, 0);
    clear = stanTestLineUnobstructed(&stan, chr->prop->pos.x, chr->prop->pos.z, bond->pos.x, bond->pos.z,
                                     CDTYPE_OBJS | CDTYPE_DOORS | CDTYPE_CHRS | CDTYPE_PATHBLOCKER | CDTYPE_AIOPAQUE,
                                     height, height, 0.0f, 1.0f)
            && stan == bond->stan;
    bondviewUpdateGuardTankFlagsRelated(bond, 1);
    if (!was)
    {
        chr->hidden &= ~CHRHIDDEN_MOVING;
    }
    return clear;
}

static s32 guardsSeeBond(void)
{
    s32 n = get_numguards(), i, slot, lines = 0;

    s_alert = FALSE;
    if (n <= 0 || !bondviewGetVisibleToGuardsFlag())
    {
        return FALSE;
    }
    if (s_lastSeer < n && isWatching(&g_ChrSlots[s_lastSeer]))
    {
        s_alert = TRUE;
        if (lineToBond(&g_ChrSlots[s_lastSeer]))
        {
            return TRUE;
        }
    }
    for (i = 0; i < n; i++)
    {
        slot = (s_next + i) % n;
        if (slot == s_lastSeer || !isWatching(&g_ChrSlots[slot]))
        {
            continue;
        }
        s_alert = TRUE;
        if (lines++ >= LINES_PER_FRAME)
        {
            break;              /* the rest next frame */
        }
        if (lineToBond(&g_ChrSlots[slot]))
        {
            s_lastSeer = slot;
            s_next = 0;
            return TRUE;
        }
    }
    s_next = (s_next + i) % n;
    return FALSE;
}

void stealthSeen(s32 by)
{
    s_prop |= 1 << by;
}

/* ------------------------------------------------------------ the level */

#ifdef PORT
static s32 s_byBody[64], s_byCamera, s_byTurret, s_spotted;

static void logSummary(const char *how)
{
    s32 i;

    stealthLog("level %d difficulty %d %s: %d points, %d.%d s, spotted %d times\n", s_level, s_diff, how, s_points,
             s_ticks / 60, s_ticks % 60 / 6, s_spotted);
    if (s_byCamera || s_byTurret)
    {
        stealthLog("    ticks lost to cameras %d, turrets %d\n", s_byCamera, s_byTurret);
    }
    for (i = 0; i < 64; i++)
    {
        if (s_byBody[i] != 0)
        {
            stealthLog("    ticks lost to body %d: %d\n", i, s_byBody[i]);
        }
    }
}
#endif

void stealthStageLoad(s32 stage)
{
    s32 i;

#ifdef PORT
    if (s_level >= 0 && s_started && s_resLevel < 0)
    {
        logSummary(s_failed ? "DETECTED" : "left");
    }
#endif
    s_level = -1;
    s_started = FALSE;
    s_seenNow = FALSE;
    s_alert = FALSE;
    s_prop = 0;
    if (getPlayerCount() != 1 || check_ramrom_flags() != 0)
    {
        return;
    }
    for (i = 0; mission_folder_setup_entries[i].string_ptr != NULL; i++)
    {
        if (mission_folder_setup_entries[i].stage_id == stage && mission_folder_setup_entries[i].mission_num >= 0)
        {
            break;
        }
    }
    if (mission_folder_setup_entries[i].string_ptr == NULL)
    {
        return;                 /* the title, the credits: the last result stays for the report */
    }
    s_level = mission_folder_setup_entries[i].mission_num;
    s_points = STEALTH_POINTS;
    s_ticks = 0;
    s_clock = -1;
    s_lastSeer = 0;
    s_next = 0;
    s_failed = FALSE;
    s_failTicks = 0;
    s_fading = FALSE;
    s_ended = FALSE;
    s_resLevel = -1;
#ifdef PORT
    if (getenv("GE_STARTMENU_ONCE"))
    {
        extern s32 prev_keypresses;

        prev_keypresses = FALSE;   /* test: set by GE_STARTMENU, it would skip the report */
    }
    bzero(s_byBody, sizeof(s_byBody));
    s_byCamera = s_byTurret = s_spotted = 0;
#endif
}

#if defined(PORT) || defined(STEALTH_TEST_PAD)
static void testWarp(f32 x, f32 z, StandTile *tile)
{
    f32 h = stanGetPositionYValue(tile, x, z);
    coord3d pos;

    pos.f[0] = x;
    pos.f[1] = h + g_CurrentPlayer->eyeheight;
    pos.f[2] = z;
    g_CurrentPlayer->field_70 = h;
    g_CurrentPlayer->stanHeight = h;
    g_CurrentPlayer->field_6C = h / 0.170000016689f;
    change_player_pos_to_target(&g_CurrentPlayer->field_488, &pos, tile);
}
#endif

#ifdef PORT
extern void exit(int);

/* test (GE_STEALTH_TOUR): stand in front of every camera and turret, guards ignored */
static void tourTick(void)
{
    static s32 last = -1;
    s32 step = s_ticks / 50, n = 0, k;
    PropRecord *p;

    g_CurrentPlayer->bondhealth = 1.0f;
    if (step == last || step < 1)
    {
        return;
    }
    last = step;
    k = (step - 1) / 24;
    for (p = g_ActivePropsTail; p != NULL; p = p->prev)
    {
        ObjectRecord *obj = p->obj;

        if (p->type != PROP_TYPE_OBJ || (obj->type != PROPDEF_CCTV && obj->type != PROPDEF_AUTOGUN) || n++ != k)
        {
            continue;
        }
        {
            s32 a = (step - 1) % 24;
            f32 d = a < 8 ? 450.0f : a < 16 ? 900.0f : 200.0f;
            coord3d pos;
            StandTile *tile = p->stan;

            if (a == 0)
            {
                stealthLog("  tour: %s %d at %d %d\n", obj->type == PROPDEF_CCTV ? "camera" : "turret", k,
                         (s32)p->pos.x, (s32)p->pos.z);
            }
            pos.f[0] = p->pos.x + cosf(a * 0.785398f) * d;
            pos.f[2] = p->pos.z + sinf(a * 0.785398f) * d;
            if (tile != NULL && stanTestLineUnobstructed(&tile, p->pos.x, p->pos.z, pos.f[0], pos.f[2], 0, 0.0f, 1.0f, 0.0f, 1.0f)
                && tile != NULL)
            {
                testWarp(pos.f[0], pos.f[2], tile);
            }
        }
        return;
    }
    stealthLog("  tour: done, %d devices\n", n);
    exit(0);
}
#endif

static void failTick(void)
{
    s_failTicks += g_ClockTimer;
    if (!s_fading && s_failTicks >= FAIL_HOLD)
    {
        s_fading = TRUE;
        currentPlayerSetFadeColour(0, 0, 0, 0);
        currentPlayerSetFadeFrac(FAIL_FADE, 1);
    }
    else if (s_fading && !s_ended && s_failTicks >= FAIL_HOLD + (s32)FAIL_FADE)
    {
        s_ended = TRUE;
        bossReturnTitleStage();
    }
}

void stealthTick(void)
{
    s32 prop = s_prop, before = s_seenNow, guard;

    s_prop = 0;
    if (s_level < 0 || g_CurrentPlayer == NULL || g_CurrentPlayer->prop == NULL || g_ClockTimer <= 0)
    {
        return;                 /* no level, or the game is paused */
    }
    if (s_failed)
    {
        failTick();
        return;
    }
    if (g_CameraMode != CAMERAMODE_FP || g_CurrentPlayer->bonddead)
    {
        s_seenNow = FALSE;      /* the intro, the ending, Bond's death */
        s_alert = FALSE;
        return;
    }
    if (!s_started)
    {
        s_started = TRUE;
        s_diff = lvlGetSelectedDifficulty();
#ifdef PORT
        if (getenv("GE_STEALTH_POINTS"))
        {
            s_points = atoi(getenv("GE_STEALTH_POINTS"));   /* test: start with fewer */
        }
        stealthLog("level %d difficulty %d: play starts\n", s_level, s_diff);
#endif
    }
    if (getMissiontimer() == s_clock)
    {
        s_seenNow = FALSE;      /* the level's script stopped the clock: the ending */
        s_alert = FALSE;
        return;
    }
    s_clock = getMissiontimer();
    s_ticks += g_ClockTimer;
#ifdef PORT
    if (getenv("GE_STEALTH_WIN") && s_ticks / 60 >= atoi(getenv("GE_STEALTH_WIN")))
    {
        stealthStageCompleted();   /* test: completed after this many seconds */
        bossReturnTitleStage();
        s_level = -1;
        return;
    }
#endif
    guard = guardsSeeBond();
#ifdef PORT
    if (getenv("GE_STEALTH_GOTO") && s_ticks >= 180 && s_ticks < 180 + g_ClockTimer)
    {
        PadRecord *pad = &g_CurrentSetup.pads[atoi(getenv("GE_STEALTH_GOTO"))];   /* test: go to this pad */

        stealthLog("  goto %d %d\n", (s32)pad->pos.x, (s32)pad->pos.z);
        testWarp(pad->pos.x, pad->pos.z, pad->stan);
    }
    if (getenv("GE_STEALTH_TOUR"))
    {
        guard = FALSE;
        tourTick();
    }
#endif
#ifdef STEALTH_TEST_PAD
    if (s_ticks >= 180 && s_ticks < 180 + g_ClockTimer)
    {
        PadRecord *pad = &g_CurrentSetup.pads[STEALTH_TEST_PAD];   /* test ROM: go to this pad */

        testWarp(pad->pos.x, pad->pos.z, pad->stan);
    }
#endif
    s_seenNow = guard || prop != 0;
    if (!s_seenNow)
    {
        return;
    }
#ifdef PORT
    if (!before)
    {
        s_spotted++;
        stealthLog("    seen at %d.%d s by %s %d, %d points\n", s_ticks / 60, s_ticks % 60 / 6,
                 guard ? "body" : prop & (1 << STEALTH_BY_CAMERA) ? "camera" : "turret",
                 guard ? g_ChrSlots[s_lastSeer].bodynum : 0, s_points);
    }
    if (guard)
    {
        s_byBody[g_ChrSlots[s_lastSeer].bodynum & 63] += g_ClockTimer;
    }
    else if (prop & (1 << STEALTH_BY_CAMERA))
    {
        s_byCamera += g_ClockTimer;
    }
    else
    {
        s_byTurret += g_ClockTimer;
    }
#else
    (void)before;
#endif
    s_points -= g_ClockTimer;
    if (s_points <= 0)
    {
        s_points = 0;
        s_failed = TRUE;
    }
}

s32 stealthDetected(void)
{
    return s_failed;
}

void stealthStageCompleted(void)
{
    u32 score;

    if (s_level < 0 || !s_started || s_failed || g_CurrentPlayer->bonddead)
    {
        return;
    }
    scoresLoad();
    s_resLevel = s_level;
    s_resDiff = s_diff;
    s_resPoints = s_points;
    s_resTicks = s_ticks;
    score = scorePack(s_points, s_ticks);
    s_resBest = !g_AppendCheatSinglePlayer && score > s_scores.best[s_level][s_diff];
#ifdef PORT
    logSummary("COMPLETED");
#endif
    if (s_resBest)
    {
        s_scores.best[s_level][s_diff] = score;
        scoresWrite();
    }
}

s32 stealthStageStatus(s32 levelid, s32 difficulty)
{
    if (levelid < 0 || levelid >= LEVELS || difficulty < 0 || difficulty >= DIFFS)
    {
        return STAGESTATUS_LOCKED;
    }
    scoresLoad();
    return s_scores.best[levelid][difficulty] != 0 ? STAGESTATUS_COMPLETED : STAGESTATUS_UNLOCKED;
}

/* ------------------------------------------------------------ on screen */

static void putNum(char *out, s32 v)
{
    char d[12];
    s32 n = 0;

    out += strlen(out);
    do
    {
        d[n++] = '0' + v % 10;
        v /= 10;
    } while (v > 0);
    while (n > 0)
    {
        *out++ = d[--n];
    }
    *out = '\0';
}

static void putTime(char *out, s32 tenths)
{
    putNum(out, tenths / 600);
    strcat(out, tenths / 10 % 60 < 10 ? ":0" : ":");
    putNum(out, tenths / 10 % 60);
}

static Gfx *text(Gfx *gdl, s32 x, s32 y, const char *s, u32 ink)
{
    return textRender(gdl, &x, &y, (char *)s, ptrFontZurichBoldChars, ptrFontZurichBold, ink, viGetX(), viGetY(), 0, 0);
}

static Gfx *shadowText(Gfx *gdl, s32 x, s32 y, const char *s, u32 ink)
{
    gdl = text(gdl, x + 1, y + 1, s, 0x000000C0);
    gdl = text(gdl, x - 1, y, s, 0x000000C0);
    return text(gdl, x, y, s, ink);
}

/* the game's rectangle leaves the RDP in fill mode without a pipe sync, which
 * the console (not emulators) shows as blocks over the text */
static Gfx *bar(Gfx *gdl, s32 x0, s32 y0, s32 x1, s32 y1, u32 ink)
{
    gDPPipeSync(gdl++);
    gdl = microcode_constructor_related_to_menus(gdl, x0, y0, x1, y1, ink);
    gDPPipeSync(gdl++);
    gDPSetRenderMode(gdl++, G_RM_AA_XLU_SURF, G_RM_AA_XLU_SURF2);
    return gdl;
}

Gfx *stealthRender(Gfx *gdl)
{
    static char line[32];
    u32 ink;
    s32 x, y, w;

    if (s_level < 0 || !s_started || g_CurrentPlayer == NULL || (g_CameraMode != CAMERAMODE_FP && !s_failed)
        || (!s_failed && checkGamePaused()))
    {
        return gdl;
    }
    x = viGetX() / 16;
    y = viGetY() / 16;
    if (y < viGetViewTop() + 5)
    {
        y = viGetViewTop() + 5;     /* Wide and Cinema: below the black bar */
    }
    w = viGetX() / 5;
    ink = s_seenNow || s_failed ? INK_SEEN : s_alert ? INK_ALERT : INK_HIDDEN;

    gdl = microcode_constructor(gdl);
    gdl = bar(gdl, x - 1, y + 14, x + w + 1, y + 19, 0x000000A0);
    if (s_points > 0)
    {
        gdl = bar(gdl, x, y + 15, x + 1 + s_points * (w - 1) / STEALTH_POINTS, y + 18, ink);
    }
    line[0] = '\0';
    putNum(line, s_points);
    gdl = shadowText(gdl, x, y, line, ink);
    line[0] = '\0';
    putTime(line, s_ticks / 6);
    gdl = shadowText(gdl, x, y + 22, line, INK_HIDDEN);
    gDPPipeSync(gdl++);
    return gdl;
}

/* the medals: one 32x32 trophy (high nibble = shade, low = alpha), tinted */
static union
{
    u32 px[32 * 32 / 4];
    u64 align;                  /* the RDP loads textures from 8-byte addresses */
} s_trophy = {
    {
        0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
        0x00000000, 0x00000303, 0x03030303, 0x03030303, 0x03030303, 0x03030303, 0x03030000, 0x00000000,
        0x00000000, 0x00001F6F, 0x6F6F6F6F, 0x6F6F6F6F, 0x6F5F5F5F, 0x4F4F4F4F, 0x4F1F0000, 0x00000000,
        0x00000000, 0x00003FDF, 0xDFDFDFDF, 0xDFDFDFDF, 0xDFBFBFAF, 0x9F9F9F9F, 0x9F2F0000, 0x00000000,
        0x00000000, 0x020A4FDF, 0xDFDFDFDF, 0xDFDFDFDF, 0xDFBFBFAF, 0x9F9F9F9F, 0x9F3F0A02, 0x00000000,
        0x00000003, 0x0E7FCFAF, 0xAFAFAFAF, 0xAFAFAFAF, 0xAF9F9F9F, 0x8F8F8F8F, 0x8F9F5F0E, 0x03000000,
        0x0000010D, 0x8FDFDFCF, 0xCFCFDFDF, 0xDFCFCFCF, 0xCFBFBFAF, 0x9F9F9F9F, 0x9F9F9F6F, 0x0D010000,
        0x0000054F, 0xDFDFDF9F, 0x9FDFFFFF, 0xFFDFDFDF, 0xDFBFBFAF, 0x9F9F9F6F, 0x7F9F9F9F, 0x3F050000,
        0x0000089F, 0xDFDF5F0D, 0x2FDFFFFF, 0xFFDFDFDF, 0xDFBFBFAF, 0x9F9F9F2F, 0x0D4F9F9F, 0x6F080000,
        0x000008AF, 0xDFCF0F01, 0x0DCFFFFF, 0xFFDFDFDF, 0xDFBFBFAF, 0x9F9F9F0D, 0x010E8F9F, 0x7F080000,
        0x0000089F, 0xDFDF3F0B, 0x0B8FFFFF, 0xFFDFDFDF, 0xDFBFBFAF, 0x9F9F6F0B, 0x0B2F9F9F, 0x7F080000,
        0x0000065F, 0xDFDFCF7F, 0x3F6FFFFF, 0xFFDFDFDF, 0xDFBFBFAF, 0x9F9F4F2F, 0x5F9F9F9F, 0x4F060000,
        0x0000010E, 0xAFDFDFDF, 0xDFDFFFFF, 0xFFDFDFDF, 0xDFBFBFAF, 0x9F9F9F9F, 0x9F9F9F7F, 0x0E010000,
        0x00000005, 0x1F9FDFDF, 0xDFDFFFFF, 0xFFDFDFDF, 0xDFBFBFAF, 0x9F9F9F9F, 0x9F9F7F1F, 0x05000000,
        0x00000000, 0x040D3F6F, 0x8F7F7FEF, 0xEFDFDFDF, 0xDFBFBFAF, 0x9F5F5F6F, 0x5F2F0D04, 0x00000000,
        0x00000000, 0x00000305, 0x06060EAF, 0xDFDFDFDF, 0xDFBFBFAF, 0x8F0E0606, 0x05030000, 0x00000000,
        0x00000000, 0x00000000, 0x0000074F, 0xDFDFDFDF, 0xDFBFBFAF, 0x3F070000, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x0000000D, 0x6FDFDFDF, 0xDFBFBF5F, 0x0D000000, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x00000002, 0x0B1FBFDF, 0xDF9F1F0B, 0x02000000, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x00000000, 0x0008AFDF, 0xDF8F0800, 0x00000000, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x00000000, 0x0008AFDF, 0xDF8F0800, 0x00000000, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x00000203, 0x0309AFDF, 0xDF8F0903, 0x03020000, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x0000085F, 0x6F6FBFDF, 0xDFAF5F5F, 0x3F080000, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x000008AF, 0xDFDFDFDF, 0xDFBFBFAF, 0x8F080000, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x08080CAF, 0xDFDFDFDF, 0xDFBFBFAF, 0x8F0C0808, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x2F7F7F9F, 0x9F9F9F9F, 0x9F9F9F8F, 0x8F6F6F2F, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x3FDFDFDF, 0xDFDFDFDF, 0xDFBFBFAF, 0x9F9F9F2F, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x3FDFDFDF, 0xDFDFDFDF, 0xDFBFBFAF, 0x9F9F9F2F, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x3FDFDFDF, 0xDFDFDFDF, 0xDFBFBFAF, 0x9F9F9F2F, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x1F3F3F3F, 0x3F3F3F3F, 0x3F3F3F3F, 0x2F2F2F1F, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    }
};

/* 16x16 in the menus' 440x330 space: every pixel averages 2x2 texels */
static Gfx *trophy(Gfx *gdl, s32 x, s32 y, s32 points)
{
    gDPPipeSync(gdl++);
    gDPSetCombineLERP(gdl++, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, TEXEL0, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, TEXEL0);
    if (points >= STEALTH_POINTS)
    {
        gDPSetPrimColor(gdl++, 0, 0, 0xA8, 0xF0, 0xFF, 0xFF);   /* platinum: never seen */
    }
    else if (points >= GOLD)
    {
        gDPSetPrimColor(gdl++, 0, 0, 0xFF, 0xD0, 0x28, 0xFF);
    }
    else if (points >= SILVER)
    {
        gDPSetPrimColor(gdl++, 0, 0, 0xD4, 0xD4, 0xD8, 0xFF);
    }
    else
    {
        gDPSetPrimColor(gdl++, 0, 0, 0xD8, 0x80, 0x40, 0xFF);
    }
    gDPLoadTextureBlock(gdl++, s_trophy.px, G_IM_FMT_IA, G_IM_SIZ_8b, 32, 32, 0, G_TX_NOMIRROR | G_TX_CLAMP,
                        G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
    gSPTextureRectangle(gdl++, x << 2, y << 2, (x + 16) << 2, (y + 16) << 2, G_TX_RENDERTILE, 16, 16, 2 << 10, 2 << 10);
    return microcode_constructor(gdl);      /* back to the text's own setup */
}

s32 stealthNewBest(void)
{
    return s_resLevel >= 0 && s_resBest;
}

/* Stealth beside Time, Best beside Best Time (bestY) */
Gfx *stealthReportRender(Gfx *gdl, s32 bestY)
{
    static char line[48];
    u32 best;

    if (s_resLevel < 0)
    {
        return gdl;
    }
    best = s_scores.best[s_resLevel][s_resDiff];
    gdl = text(gdl, 0xD2, 0xA7, "Stealth:", 0x000000FF);
    line[0] = '\0';
    putNum(line, s_resPoints);
    gdl = text(gdl, 0x106, 0xA7, line, 0x000000FF);
    gdl = trophy(gdl, 0x128, 0xA5, s_resPoints);
    if (best != 0)
    {
        gdl = text(gdl, 0xD2, bestY, "Best:", 0x000000FF);
        line[0] = '\0';
        putNum(line, scorePoints(best));
        gdl = text(gdl, 0x106, bestY, line, 0x000000FF);
        gdl = trophy(gdl, 0x128, bestY - 2, scorePoints(best));
        if (s_resBest)
        {
            gdl = text(gdl, 0x13B, bestY, "New best", 0xA00000FF);
        }
    }
    return gdl;
}

Gfx *stealthDifficultyRender(Gfx *gdl, s32 levelid)
{
    static char line[48];
    s32 d;

    if (levelid < 0 || levelid >= LEVELS)
    {
        return gdl;
    }
    scoresLoad();
    for (d = 0; d < DIFFS; d++)
    {
        u32 best = s_scores.best[levelid][d];

        if (best != 0)
        {
            line[0] = '\0';
            putNum(line, scorePoints(best));
            gdl = text(gdl, 0x128, d * 0x1E + 0xAE, line, 0x000000FF);
            gdl = trophy(gdl, 0x14A, d * 0x1E + 0xB3, scorePoints(best));
            line[0] = '\0';
            putTime(line, 0xFFFFF - (s32)(best & 0xFFFFF));
            gdl = text(gdl, 0x128, d * 0x1E + 0xBB, line, 0x000000FF);
        }
    }
    return gdl;
}

#endif /* GE_STEALTH */
