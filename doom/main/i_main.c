/*
    PrBoom's start for Doom's firmware (ADR-004): its clock and its main, after esp32-doom's
    prboom-esp32-compat/i_main.c (PrBoom's, GPLv2 or later; Lee Killough, Colin Phipps and others). Leaving the game
    (I_SafeExit, in i_system.c) restarts the unit into the pager.
*/
#include <stdio.h>
#include <stdlib.h>

#include "d_main.h"
#include "doomdef.h"
#include "doomstat.h"
#include "i_main.h"
#include "i_sound.h"
#include "i_system.h"
#include "i_video.h"
#include "lprintf.h"
#include "m_argv.h"
#include "m_fixed.h"
#include "r_fps.h"
#include "z_zone.h"

// Settings the engine's defaults table (m_misc.c) points at, for features this unit has not: ENDOOM's text screen and a
// joystick. Kept so the table links; nothing reads them
int endoom_mode;
int usejoystick;
int joyleft;
int joyright;
int joyup;
int joydown;

// killough 4/13/98: make clock rate adjustable by scale factor
int realtic_clock_rate = 100;
static int_64_t I_GetTime_Scale = 1 << 24;


static int I_GetTime_Scaled(void) {
    return (int) ((int_64_t) I_GetTime_RealTime() * I_GetTime_Scale >> 24);
}


static int I_GetTime_FastDemo(void) {
    static int fasttic;
    return fasttic++;
}


static int I_GetTime_Error(void) {
    I_Error("I_GetTime_Error: GetTime() used before initialization");
    return 0;
}


int (*I_GetTime)(void) = I_GetTime_Error;


void I_Init(void) {
    if (fastdemo) {
        I_GetTime = I_GetTime_FastDemo;
    }
    else if (realtic_clock_rate != 100) {
        I_GetTime_Scale = ((int_64_t) realtic_clock_rate << 24) / 100;
        I_GetTime = I_GetTime_Scaled;
    }
    else {
        I_GetTime = I_GetTime_RealTime;
    }
    if (!(nomusicparm && nosfxparm)) {
        I_InitSound();
    }
    R_InitInterpolation();
}


int doom_main(int argc, char const *const *argv) {
    myargc = argc;
    myargv = argv;
    char version[200];
    lprintf(LO_INFO, "%s\n", I_GetVersionString(version, sizeof(version)));
    Z_Init();
    I_SetAffinityMask();
    I_PreInitGraphics();
    D_DoomMain();
    return 0;
}
