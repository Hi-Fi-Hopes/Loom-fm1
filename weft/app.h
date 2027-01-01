/* SPDX-License-Identifier: MPL-2.0 */
/* Chapmania (working name Weft): a module-page synth for the M-VAVE FM-1, on fm1-base. The app's half of the contract with the platform
 * (fm1-base device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "CHAPMANIA"
#define APP_TAGLINE "MODULE SYNTH"
#define APP_SPLASH_RGB RGB(255, 190, 90)
#define APP_PALETTE 1u                   /* amber */
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define APP_TOUCH                        /* velocity from the keys (lib/touch.h) */
#define APP_OVERLOAD                     /* the render near its limit: a voice let go (app_overload) */

/* the store: the sound, the player's presets in two halves, the panel's calibration (the platform's). Kept apart from
 * Loom's objects (0xD0000 .. 0xDBFFF), so going back and forth between the two keeps both */
/* (0.16) OBJ_WAVES: the user waves, after OBJ_PANEL so the objects before keep their numbers (a store copy names its
 * object's number) */
/* (0.21) OBJ_FAVS: the favourite presets (a bit each) and whether PRESET steps through them alone */
enum { OBJ_SOUND, OBJ_USER_A, OBJ_USER_B, OBJ_USER_C, OBJ_USER_D, OBJ_USER_E, OBJ_PANEL, OBJ_WAVES, OBJ_FAVS, OBJ_NOBJ };
#define APP_STORE_MAP {0xC0000u, 0xC2000u, 0xC4000u, 0xC6000u, 0xC8000u, 0xCA000u, 0xDC000u, 0xCC000u, 0xCE000u}

/* the contract: the platform calls these */
void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);
void app_overload(void);

/* the host simulator's checks (expect WHAT VALUE): see app_expect in app.c */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
