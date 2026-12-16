/* BLEEP FM1: the app's half of the contract with fm1-base (device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"
#include "dsp/bleep.h"
#include "dsp/fx.h"

#define APP_NAME "BRUER BLEEPY"
#define APP_SPLASH_RGB RGB(255, 190, 60)
#define APP_SPLASH                       /* the cover: app_splash() draws the boot screen */
void app_splash(void);
#define APP_BLOCK 128u                   /* frames per audio block: 2.9 ms at 44.1 kHz */
#define APP_REDRAW                       /* the screen mirror asks for the whole screen again */
#define APP_HOST_EXPECT                  /* the simulator's checks (app_expect) */

/* the store: the panel calibration (the platform's), the platform's settings, and four project slots (a sequence and
 * its sound). Same offsets as the other FM-1 firmwares on this base: installing one over another can replace its slots. */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_SLOT0, OBJ_SLOT1, OBJ_SLOT2, OBJ_SLOT3, OBJ_NOBJ };
#define NSLOTS 4
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0x97000u, 0x99000u, 0x9B000u, 0x9D000u}

void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);
void app_redraw(void);
int app_expect(const char *what, int *got);
