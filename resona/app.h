/* SPDX-License-Identifier: MPL-2.0 */
/* kristaemileelizabeth (working name Resona): a physical-modelling synth for the M-VAVE FM-1, on fm1-base. The app's
 * half of the contract with the platform (fm1-base device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "KRISTAEMILEELIZABETH"
#define APP_TAGLINE "PHYSICAL MODELLING"
#define APP_SPLASH_RGB RGB(255, 50, 170)
#define APP_SPLASH                       /* the name on two lines (it is too long for one): app_splash */
#define APP_PALETTE 1u
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define APP_TOUCH                        /* velocity from the keys (lib/touch.h) */
#define APP_OVERLOAD                     /* the render near its limit: a voice let go (app_overload) */

/* the store: the sound, the player's presets (five objects of 14), the panel's calibration (the platform's). Kept
 * apart from Loom's (0xD0000 .. 0xDBFFF) and Chapmania's (0xC0000 .. 0xCDFFF), so moving between them keeps all three */
enum { OBJ_SOUND, OBJ_USER_A, OBJ_USER_B, OBJ_USER_C, OBJ_USER_D, OBJ_USER_E, OBJ_PANEL, OBJ_NOBJ };
#define APP_STORE_MAP {0xB0000u, 0xB2000u, 0xB4000u, 0xB6000u, 0xB8000u, 0xBA000u, 0xDC000u}

/* the contract: the platform calls these */
void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);
void app_overload(void);
void app_splash(void);

/* the host simulator's checks (expect WHAT VALUE): see app_expect in app.c */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
