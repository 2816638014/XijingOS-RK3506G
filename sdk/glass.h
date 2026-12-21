#pragma once
#include <lvgl.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define GLASS_ABI 1
/* Optional symbols for full-screen games. 1=LVGL menus without system
 * gestures, 2=exclusive contact snapshots, 0=normal desktop gestures.
 * A short PWR press leaves modes 1/2. Volume and long PWR remain active. */
typedef struct {int32_t id,x,y;} glass_point;
int glass_game_v1(void);
void glass_contacts_v1(const glass_point *points, unsigned count);
enum glass_state { GLASS_FOREGROUND=1, GLASS_RETAINED=2, GLASS_BACKGROUND=3,
                   GLASS_SCREEN_OFF=4, GLASS_SUSPENDED=5 };
/* Optional exports. Pause private timers while retained or suspended.
 * release returns 1 only after all worker threads and callbacks are stopped. */
void glass_state_v1(int state);
int glass_release_v1(void);
typedef struct glass_host {
    uint32_t size, abi;
    lv_obj_t *root; /* 480 x 680 */
    const lv_font_t *(*font)(int px);
    void (*exit_app)(void);
    const char *assets; /* /userdata/GlassApps/<id>/assets */
    const char *data;   /* TF GlassData/<id>, separate fallback for offline data */
    /* Asynchronous. Receives UTF-8, or NULL on cancellation. */
    void (*input)(const char *initial, int secure, void (*done)(const char *));
    int (*play_https)(const char *url, const char *title); /* optional, check size */
    int (*play_bili)(const char *url, const char *title, const char *cid); /* optional */
    const char *cache; /* disposable GlassCache/<id> on TF or /oem */
    const char *account; /* private NAND, check size before access, never put tokens in data/cache */
    int (*rgb)(uint32_t color); /* Foreground UI thread, 0xRRGGBB. 0 OK, -1 unavailable, -2 disabled. */
} glass_host;
int glass_app_v1(const glass_host *host);
#ifdef __cplusplus
}
#endif
