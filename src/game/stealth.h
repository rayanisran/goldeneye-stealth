#ifndef _STEALTH_H_
#define _STEALTH_H_

/*
 * GoldenEye Stealth: every solo level, every difficulty, with 1000
 * stealth points. One goes for every 1/60 s an enemy sees Bond; at 0 the
 * mission fails. Shared by the PC port and the N64 ROM.
 */

#include <ultra64.h>
#include <bondtypes.h>

struct save_data;

#ifdef GE_STEALTH

#define STEALTH_POINTS 1000

/* The N64 keeps everything in GoldenEye's own 4K EEPROM (stealth.c). */
#if !defined(PORT) || defined(STEALTH_TEST_EEPROM)
#define STEALTH_EEPROM
#endif

/* who is looking (stealthSeen, and the log) */
#define STEALTH_BY_GUARD   0
#define STEALTH_BY_CAMERA  1
#define STEALTH_BY_TURRET  2

/* lv.c lvlStageLoad / lvlManageMpGame: a stage loads; once per frame. */
void stealthStageLoad(s32 stage);
void stealthTick(void);
/* lv.c, last thing in a frame: the counter, top left. */
Gfx *stealthRender(Gfx *gdl);

/* propobj.c: a camera or turret has Bond in view this frame. */
void stealthSeen(s32 by);

/* objective_status.c, front.c: TRUE = the points ran out, the mission failed. */
s32  stealthDetected(void);
/* file.c end_of_mission_briefing: the level was completed. */
void stealthStageCompleted(void);
/* file2.c: every level and difficulty is open; completed = has a score. */
s32  stealthStageStatus(s32 levelid, s32 difficulty);
#ifdef STEALTH_EEPROM
/* file2.c: the folders without their times, and the one set of times they share. */
void stealthFoldersRead(struct save_data *saves);
void stealthFolderWrite(struct save_data *save, s32 slot);
struct save_data *stealthTimes(void);
#endif

/* front.c: the score on the statistics page, and each difficulty's best. */
s32  stealthNewBest(void);              /* the end screen plays the new cheat sound */
Gfx *stealthReportRender(Gfx *gdl, s32 bestY);
Gfx *stealthDifficultyRender(Gfx *gdl, s32 levelid);

#endif /* GE_STEALTH */

#endif /* _STEALTH_H_ */
