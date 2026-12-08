#include "ui/ui.h"

#include <stdio.h>
#include <string.h>

#include "render/text.h"
#include "core/diag.h"
#include "materials/materials.h"
#include "vehicles/components.h"
#include "simulation/sim.h"

static float g_mx, g_my;
static int g_down, g_clicked;

void ui_set_input(float mx, float my, int down, int clicked) {
    g_mx = mx; g_my = my; g_down = down; g_clicked = clicked;
}

static int hot(float x, float y, float w, float h) {
    return g_mx >= x && g_mx < x + w && g_my >= y && g_my < y + h;
}

void ui_panel(float x, float y, float w, float h) {
    ui2d_quad(x - 2, y - 2, w + 4, h + 4, (UiColor){ 0, 0, 0, 0.55f });
    ui2d_quad(x, y, w, h, UI_PANEL);
}

int ui_button(float x, float y, float w, float h, const char *label) {
    int is_hot = hot(x, y, w, h);
    UiColor bg = is_hot ? UI_PANEL2 : (UiColor){ 0.10f, 0.12f, 0.16f, 0.95f };
    if (is_hot && g_down) bg = (UiColor){ 0.20f, 0.30f, 0.42f, 0.98f };
    ui2d_quad(x, y, w, h, bg);
    ui2d_quad(x, y, w, 2, is_hot ? UI_ACCENT : UI_DIM);
    float tw = ui2d_text_width(label, 2.0f);
    ui2d_text(x + (w - tw) * 0.5f, y + h * 0.5f - 7, 2.0f,
              is_hot ? UI_WHITE : UI_DIM, "%s", label);
    return is_hot && g_clicked;
}

int ui_slider(float x, float y, float w, const char *label,
              float *val, float vmin, float vmax) {
    ui2d_text(x, y, 2.0f, UI_DIM, "%s", label);
    float tx = x, ty = y + 16, tw = w, th = 14;
    ui2d_quad(tx, ty, tw, th, UI_PANEL2);
    float t = (*val - vmin) / (vmax - vmin);
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    ui2d_quad(tx, ty, tw * t, th, UI_ACCENT);
    int changed = 0;
    if (g_down && hot(tx - 4, ty - 4, tw + 8, th + 8)) {
        float nt = (g_mx - tx) / tw;
        if (nt < 0) nt = 0;
        if (nt > 1) nt = 1;
        float nv = vmin + nt * (vmax - vmin);
        if (nv != *val) { *val = nv; changed = 1; }
    }
    ui2d_text(tx + tw + 10, ty + 2, 2.0f, UI_WHITE, "%.2f", *val);
    return changed;
}

/* ------------------------------------------------------------------ */

void ui_draw_hud(const HudInfo *h, int sw, int sh) {
    /* crosshair */
    float cx = sw * 0.5f, cy = sh * 0.5f;
    ui2d_quad(cx - 9, cy - 1.5f, 18, 3, (UiColor){ 1, 1, 1, 0.85f });
    ui2d_quad(cx - 1.5f, cy - 9, 3, 18, (UiColor){ 1, 1, 1, 0.85f });

    /* top-left: mode + selection */
    ui_panel(12, 12, 330, 86);
    ui2d_text(22, 20, 2.4f, UI_ACCENT, "%s MODE", h->mode_name);
    if (h->mode != MODE_WALK) {
        ui2d_quad(22, 48, 16, 16,
                  (UiColor){ h->sel_r, h->sel_g, h->sel_b, 1 });
        ui2d_text(46, 51, 2.0f, UI_WHITE, "%s", h->selected_name);
    } else if (h->possessed) {
        ui2d_text(22, 51, 2.0f, UI_WHITE, "DRIVING - ESC TO EXIT");
    } else {
        ui2d_text(22, 51, 2.0f, UI_DIM, "WASD MOVE - SPACE JUMP");
    }
    ui2d_text(22, 74, 1.7f, UI_DIM,
              "POS %.1f %.1f %.1f   FPS %d",
              h->player_pos.x, h->player_pos.y, h->player_pos.z, h->fps);

    /* bottom-left: inspector (what the crosshair is looking at) */
    if (h->target_line1 && h->target_line1[0]) {
        ui_panel(12, sh - 92, 430, 80);
        ui2d_text(22, sh - 84, 2.0f, UI_WHITE, "%s", h->target_line1);
        if (h->target_line2)
            ui2d_text(22, sh - 60, 1.7f, UI_DIM, "%s", h->target_line2);
        if (h->target_line3)
            ui2d_text(22, sh - 38, 1.7f, UI_DIM, "%s", h->target_line3);
    }

    /* bottom-right: latest event + hints */
    if (h->last_event && h->last_event[0]) {
        float w = ui2d_text_width(h->last_event, 1.7f) + 20;
        ui_panel(sw - w - 12, sh - 44, w, 32);
        ui2d_text(sw - w - 2, sh - 36, 1.7f, UI_WARN, "%s", h->last_event);
    }
    if (h->paused)
        ui2d_text(cx - ui2d_text_width("PAUSED", 3.0f) * 0.5f, 60, 3.0f,
                  UI_WHITE, "PAUSED");
}

void ui_draw_help(int sw, int sh) {
    float w = 640, h = 470, x = (sw - w) * 0.5f, y = (sh - h) * 0.5f;
    ui_panel(x, y, w, h);
    float ty = y + 16;
    ui2d_text(x + 20, ty, 2.6f, UI_ACCENT, "VOXEL SANDBOX - HELP");
    ty += 40;
    static const char *lines[] = {
        "MODES:  1 WALK   2 BUILD   3 ASSEMBLE",
        "WALK: WASD MOVE, SPACE JUMP, CTRL FLY DOWN, F FLY",
        "BUILD: LEFT CLICK PLACE, RIGHT CLICK REMOVE",
        "  TAB: MATERIAL / PART PALETTE (MOUSE)",
        "  [ ] OR WHEEL: CYCLE MATERIAL",
        "  P PAINT TARGET WITH SELECTED MATERIAL",
        "ASSEMBLE: CLICK A STRUCTURE TO MAKE IT A BODY",
        "  CLICK A BODY VOXEL TO ADD THE SELECTED PART",
        "  RIGHT CLICK REMOVES VOXEL / PART",
        "DRIVE: AIM AT A BODY WITH A SEAT AND PRESS E",
        "  W/S THROTTLE, A/D STEER, ARROWS PITCH/ROLL",
        "  R/F YAW, SPACE FIRE LAUNCHER / BRAKE, E EXIT",
        "EDIT: CTRL+Z UNDO, CTRL+Y REDO, C COPY BODY",
        "  V PASTE COPY, DEL DELETE AIMED BODY",
        "WORLD: F5 SAVE, F9 LOAD, N NEW WORLD",
        "VIEW: H THIS HELP, F3 DIAGNOSTICS, ESC MENU",
        "MOUSE: MOVE TO LOOK (CLICK WINDOW TO CAPTURE)",
        NULL
    };
    for (int i = 0; lines[i]; i++) {
        ui2d_text(x + 20, ty, 1.9f, UI_WHITE, "%s", lines[i]);
        ty += 25;
    }
}

void ui_draw_diagnostics(Game *g, int sw, int sh) {
    float w = 560, h = 400, x = (sw - w) * 0.5f, y = (sh - h) * 0.5f;
    ui_panel(x, y, w, h);
    float ty = y + 14;
    ui2d_text(x + 18, ty, 2.4f, UI_ACCENT, "DIAGNOSTICS");
    ty += 34;
    const Diag *d = &g_diag;
    ui2d_text(x + 18, ty, 1.8f, UI_WHITE,
              "FRAME %.1f MS  PHYSICS %.1f  SIM %.1f  RENDER %.1f",
              d->frame_ms, d->physics_ms, d->sim_ms, d->render_ms);
    ty += 24;
    ui2d_text(x + 18, ty, 1.8f, UI_WHITE,
              "CHUNKS %d  WORLD VOXELS %d  TEMP CELLS %d",
              d->active_chunks, d->world_voxels, d->temp_cells);
    ty += 24;
    ui2d_text(x + 18, ty, 1.8f, UI_WHITE,
              "BODIES %d  BODY VOXELS %d  DEBRIS %d  SHOTS %d",
              d->bodies, d->body_voxels, d->debris, d->projectiles);
    ty += 24;
    ui2d_text(x + 18, ty, 1.8f, UI_WHITE,
              "CONTACTS %ld  DAMAGE EVENTS %ld  MEMORY %.1f MB",
              g->phys->contact_count, g->phys->damage_events,
              d->memory_bytes / 1048576.0);
    ty += 36;
    ui2d_text(x + 18, ty, 2.0f, UI_ACCENT, "EVENT LOG");
    ty += 28;
    for (int i = 0; i < 8; i++) {
        int idx = (d->event_head + i) % 8;
        if (!d->events[idx][0]) continue;
        ui2d_text(x + 18, ty, 1.7f, UI_DIM, "%s", d->events[idx]);
        ty += 22;
    }
}

/* ------------------------------------------------------------------ */

#define PAL_COLS 6
#define PAL_ROWS 7

int ui_material_palette(Game *g, int selected, int *page, int sw, int sh) {
    /* only materials a player can place: solids + liquids + powders */
    static int ids[512];
    static int nids = -1;
    if (nids < 0) {
        nids = 0;
        for (int i = 1; i < g->mats.count && nids < 512; i++) {
            const Material *m = matdb_get(&g->mats, i);
            if (m->state != MAT_GAS) ids[nids++] = i;
        }
    }
    int per = PAL_COLS * PAL_ROWS;
    int pages = (nids + per - 1) / per;
    if (*page < 0) *page = 0;
    if (*page >= pages) *page = pages - 1;
    float cw = 118, chh = 30, w = PAL_COLS * cw + 16, h = PAL_ROWS * chh + 64;
    float x = sw - w - 12, y = 110;
    ui_panel(x, y, w, h);
    ui2d_text(x + 10, y + 8, 2.0f, UI_ACCENT, "MATERIALS %d/%d",
              *page + 1, pages);
    int clicked = -1;
    for (int i = 0; i < per; i++) {
        int k = *page * per + i;
        if (k >= nids) break;
        int id = ids[k];
        const Material *m = matdb_get(&g->mats, id);
        float bx = x + 8 + (i % PAL_COLS) * cw;
        float by = y + 34 + (i / PAL_COLS) * chh;
        int is_hot = hot(bx, by, cw - 6, chh - 4);
        if (id == selected)
            ui2d_quad(bx - 2, by - 2, cw - 2, chh, UI_PANEL2);
        else if (is_hot)
            ui2d_quad(bx - 2, by - 2, cw - 2, chh,
                      (UiColor){ 0.16f, 0.19f, 0.24f, 0.9f });
        ui2d_quad(bx, by, 12, 12,
                  (UiColor){ m->r / 255.0f, m->g / 255.0f, m->b / 255.0f, 1 });
        char name[24];
        snprintf(name, sizeof(name), "%.23s", m->name);
        for (int c = 0; name[c]; c++)
            if (name[c] == ' ') name[c] = ' ';
        ui2d_text(bx + 16, by + 2, 1.35f,
                  id == selected ? UI_WHITE : UI_DIM, "%s", name);
        if (is_hot && g_clicked) clicked = id;
    }
    if (ui_button(x + 8, y + h - 26, 90, 20, "< PAGE"))
        *page = (*page + pages - 1) % pages;
    if (ui_button(x + w - 98, y + h - 26, 90, 20, "PAGE >"))
        *page = (*page + 1) % pages;
    return clicked;
}

int ui_component_palette(int selected, int sw, int sh) {
    float w = 300, h = 34 + (COMP_TYPE_COUNT - 1) * 30 + 8;
    float x = sw - w - 12, y = 110;
    ui_panel(x, y, w, h);
    ui2d_text(x + 10, y + 8, 2.0f, UI_ACCENT, "PARTS");
    int clicked = -1;
    for (int t = 1; t < COMP_TYPE_COUNT; t++) {
        float by = y + 34 + (t - 1) * 30;
        int is_hot = hot(x + 8, by, w - 16, 26);
        if (t == selected)
            ui2d_quad(x + 6, by - 2, w - 12, 28, UI_PANEL2);
        else if (is_hot)
            ui2d_quad(x + 6, by - 2, w - 12, 28,
                      (UiColor){ 0.16f, 0.19f, 0.24f, 0.9f });
        ui2d_text(x + 14, by + 4, 1.8f,
                  t == selected ? UI_WHITE : UI_DIM, "%s", COMP_NAMES[t]);
        if (is_hot && g_clicked) clicked = t;
    }
    return clicked;
}
