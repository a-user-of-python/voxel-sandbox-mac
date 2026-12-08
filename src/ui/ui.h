#ifndef VXS_UI_H
#define VXS_UI_H

#include "core/game.h"
#include "physics/physics.h"

/* Immediate-mode UI widgets + game screens, drawn with the 2D batch
 * renderer (render/text.h). main.c owns the app state machine; this
 * module owns widget behaviour and screen layout. */

void ui_set_input(float mx, float my, int down, int clicked);

void ui_panel(float x, float y, float w, float h);
int ui_button(float x, float y, float w, float h, const char *label);
int ui_slider(float x, float y, float w, const char *label,
              float *val, float vmin, float vmax);

enum { MODE_WALK = 0, MODE_BUILD = 1, MODE_ASSEMBLE = 2 };

typedef struct {
    int mode;
    const char *mode_name;
    const char *selected_name;   /* material or component */
    float sel_r, sel_g, sel_b;   /* selected material colour */
    Vec3 player_pos;
    int fps;
    int possessed;               /* driving a body */
    const char *target_line1;    /* inspector: what the crosshair sees */
    const char *target_line2;
    const char *target_line3;
    const char *last_event;      /* latest diagnostics event */
    int paused;
} HudInfo;

void ui_draw_hud(const HudInfo *h, int screen_w, int screen_h);
void ui_draw_help(int screen_w, int screen_h);
void ui_draw_diagnostics(Game *g, int screen_w, int screen_h);

/* Material palette (Build mode): draws a paged grid; returns the
 * clicked material id or -1. page in/out. */
int ui_material_palette(Game *g, int selected, int *page,
                        int screen_w, int screen_h);
/* Component palette (Assemble mode): returns clicked type or -1. */
int ui_component_palette(int selected, int screen_w, int screen_h);

#endif
