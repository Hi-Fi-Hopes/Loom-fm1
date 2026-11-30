/* SPDX-License-Identifier: MPL-2.0 */
/* Loom: a wavetable groovebox for the M-VAVE FM-1, on fm1-base. The app's half of the contract with the platform
 * (fm1-base device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "LOOM"
#define APP_TAGLINE "WAVETABLE GROOVEBOX"
#define APP_SPLASH_RGB RGB(120, 200, 255)
#define APP_PALETTE 2u                   /* cyan */
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define APP_TOUCH                        /* velocity from the keys (lib/touch.h) */

/* the store: the sound, the song, the patterns in two halves (PLAT_STORE_MAX is 3840 bytes an object), the panel's
 * calibration (the platform's); each object two 4 KiB sectors in the data area */
enum { OBJ_SOUND, OBJ_SONG, OBJ_PATS_A, OBJ_PATS_B, OBJ_PANEL, OBJ_PRESETS, OBJ_PRESETS_B, OBJ_NOBJ };
#define APP_STORE_MAP {0xD0000u, 0xD2000u, 0xD4000u, 0xD6000u, 0xDC000u, 0xD8000u, 0xDA000u}

/* the contract: the platform calls these */
void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

/* the host simulator's checks (expect WHAT VALUE): see app_expect in app.c */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
