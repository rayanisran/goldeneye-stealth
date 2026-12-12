#ifndef _INFILTRATION_H_
#define _INFILTRATION_H_

/*
 * GoldenEye Infiltration: every solo level, every difficulty, with 1000
 * stealth points. One goes for every 1/60 s an enemy sees Bond; at 0 the
 * mission fails. Shared by the PC port and the N64 ROM.
 */

#include <ultra64.h>
#include <bondtypes.h>

#ifdef GE_INFILTRATION

#define INFIL_POINTS 1000

/* who is looking (infilSeen, and the log) */
#define INFIL_BY_GUARD   0
#define INFIL_BY_CAMERA  1
#define INFIL_BY_TURRET  2

/* lv.c lvlStageLoad / lvlManageMpGame: a stage loads; once per frame. */
void infilStageLoad(s32 stage);
void infilTick(void);
/* lv.c, last thing in a frame: the counter, top left. */
Gfx *infilRender(Gfx *gdl);

/* propobj.c: a camera or turret has Bond in view this frame. */
void infilSeen(s32 by);

/* objective_status.c, front.c: TRUE = the points ran out, the mission failed. */
s32  infilDetected(void);
/* file.c end_of_mission_briefing: the level was completed. */
void infilStageCompleted(void);
/* file2.c: every level and difficulty is open; completed = has a score. */
s32  infilStageStatus(s32 levelid, s32 difficulty);

/* front.c: the score on the statistics page, and each difficulty's best. */
Gfx *infilReportRender(Gfx *gdl);
Gfx *infilDifficultyRender(Gfx *gdl, s32 levelid);

#endif /* GE_INFILTRATION */

#endif /* _INFILTRATION_H_ */
