#define _POSIX_C_SOURCE 200809L

/* Voxel Sandbox — SDL2/OpenGL application shell.
 *
 * Owns the window, input, the player, the mode state machine
 * (Walk / Build / Assemble), possession (driving bodies), menus and
 * the fixed-step simulation loop. All simulation lives in vxs_core;
 * this file only translates between the player and the core. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include <SDL2/SDL.h>
#if defined(__APPLE__)
#include <OpenGL/gl3.h>
#else
#include <GL/gl.h>
#endif

#include "core/game.h"
#include "core/diag.h"
#include "materials/materials.h"
#include "world/world.h"
#include "physics/physics.h"
#include "simulation/sim.h"
#include "vehicles/components.h"
#include "construction/builder.h"
#include "save/save.h"
#include "render/render.h"
#include "render/text.h"
#include "ui/ui.h"

int run_all_tests(void); /* tests/test_main.c, embedded for --selftest */

/* ------------------------------------------------------------------ */

typedef struct {
    int hit;
    int is_body;
    Body *body;
    int body_idx;         /* voxel index when is_body */
    int wx, wy, wz;       /* hit voxel (world coords / body local) */
    int nx, ny, nz;       /* face normal (world axes) */
    Vec3 center;          /* world-space centre of the hit voxel */
    float dist;
} Pick;

typedef struct {
    Game *g;
    UndoStack *undo;
    Clipboard clip;
    /* player */
    Vec3 pos;             /* feet position */
    Vec3 vel;
    float yaw, pitch;
    int fly, on_ground;
    /* editing */
    int mode;
    int sel_mat;
    int pal_page;
    int sel_comp;
    int place_option;     /* context option: steerable / channel / facing */
    /* possession */
    Body *possessed;
    float chase_dist;
    /* ui state */
    int menu_open, help_open, diag_open;
    int captured;
    int ui_mouse;         /* TAB: mouse free for palettes, game running */
    float sensitivity;
    int render_radius;
    int quit;
    char save_path[512];
    /* held mouse buttons for edit repeat */
    int btn_l, btn_r;
    float repeat_t;
} App;

static Vec3 cam_forward(float yaw, float pitch) {
    float cp = cosf(pitch);
    return v3(sinf(yaw) * cp, sinf(pitch), cosf(yaw) * cp);
}

static Mat4 view_matrix(Vec3 eye, float yaw, float pitch) {
    Vec3 f = cam_forward(yaw, pitch);
    Vec3 r = v3_norm(v3_cross(f, v3(0, 1, 0)));
    Vec3 u = v3_cross(r, f);
    Mat4 v = mat4_identity();
    v.m[0] = r.x;  v.m[1] = u.x;  v.m[2] = -f.x;
    v.m[4] = r.y;  v.m[5] = u.y;  v.m[6] = -f.y;
    v.m[8] = r.z;  v.m[9] = u.z;  v.m[10] = -f.z;
    v.m[12] = -v3_dot(r, eye);
    v.m[13] = -v3_dot(u, eye);
    v.m[14] = v3_dot(f, eye);
    return v;
}

/* ------------------------------------------------------------------ */
/* picking: exact DDA for the static world, fine stepping for bodies   */

static Pick pick_target(Game *g, Vec3 origin, Vec3 dir, float maxd) {
    Pick p;
    memset(&p, 0, sizeof(p));
    p.dist = maxd + 1;
    int hx, hy, hz, nx, ny, nz;
    float wd;
    if (world_raycast(g->world, origin, dir, maxd,
                      &hx, &hy, &hz, &nx, &ny, &nz, &wd)) {
        p.hit = 1;
        p.wx = hx; p.wy = hy; p.wz = hz;
        p.nx = nx; p.ny = ny; p.nz = nz;
        p.center = v3(voxel_center_coord(hx), voxel_center_coord(hy),
                      voxel_center_coord(hz));
        p.dist = wd;
    }
    /* bodies: step the ray, test occupancy in each body's local grid */
    float step = 0.04f;
    Vec3 prev = origin;
    for (float t = step; t < maxd && t < p.dist; t += step) {
        Vec3 pt = v3_add(origin, v3_scale(dir, t));
        for (int i = 0; i < g->phys->nbodies; i++) {
            Body *b = g->phys->bodies[i];
            Vec3 lp = body_world_to_local(b, pt);
            int cx = coord_of_pos(lp.x), cy = coord_of_pos(lp.y),
                cz = coord_of_pos(lp.z);
            int idx = body_voxel_index(b, cx, cy, cz);
            if (idx < 0) continue;
            /* normal: axis of the previous sample's cell difference */
            Vec3 pp = body_world_to_local(b, prev);
            int px = coord_of_pos(pp.x), py = coord_of_pos(pp.y),
                pz = coord_of_pos(pp.z);
            Vec3 ln = v3((float)(px - cx), (float)(py - cy),
                         (float)(pz - cz));
            if (v3_len(ln) < 0.5f) ln = v3_neg(dir);
            else ln = v3_norm(ln);
            Vec3 wn = quat_rotate(b->rot, ln);
            /* snap to the dominant world axis for stable editing */
            Vec3 an = v3(fabsf(wn.x), fabsf(wn.y), fabsf(wn.z));
            if (an.x > an.y && an.x > an.z)
                wn = v3(wn.x > 0 ? 1.0f : -1.0f, 0, 0);
            else if (an.y > an.z)
                wn = v3(0, wn.y > 0 ? 1.0f : -1.0f, 0);
            else
                wn = v3(0, 0, wn.z > 0 ? 1.0f : -1.0f);
            p.hit = 1;
            p.is_body = 1;
            p.body = b;
            p.body_idx = idx;
            p.wx = cx; p.wy = cy; p.wz = cz;
            p.nx = (int)wn.x; p.ny = (int)wn.y; p.nz = (int)wn.z;
            p.center = body_voxel_world_pos(b, idx);
            p.dist = t;
            return p;
        }
        prev = pt;
    }
    return p;
}

/* ------------------------------------------------------------------ */
/* player movement                                                     */

static int cell_blocks_player(Game *g, int x, int y, int z) {
    Voxel v = world_get(g->world, x, y, z);
    if (v.mat == 0) return 0;
    const Material *m = matdb_get(&g->mats, v.mat);
    return m->state == MAT_SOLID || m->state == MAT_POWDER;
}

/* Player proportions (v1.1: scaled ~15% smaller than v1.0 at the
 * user's request — height 1.70 -> 1.45 m, half-width 0.32 -> 0.27 m,
 * eye height 1.55 -> 1.32 m (PLAYER_EYE below). Against the 0.5 m
 * voxel grid the player is just under 3 voxels tall, sees over a
 * 2-voxel (1.0 m) ledge from beside it, and the 7.6 m/s jump still
 * clears ~1.5 m, so 1- and 2-voxel steps stay easy to mount. */
#define PLAYER_EYE 1.32f

static int player_collides(Game *g, Vec3 feet) {
    const float hw = 0.27f, hgt = 1.45f;
    int x0 = coord_of_pos(feet.x - hw), x1 = coord_of_pos(feet.x + hw);
    int y0 = coord_of_pos(feet.y), y1 = coord_of_pos(feet.y + hgt);
    int z0 = coord_of_pos(feet.z - hw), z1 = coord_of_pos(feet.z + hw);
    for (int x = x0; x <= x1; x++)
        for (int y = y0; y <= y1; y++)
            for (int z = z0; z <= z1; z++)
                if (cell_blocks_player(g, x, y, z)) return 1;
    return 0;
}

static void player_move(App *a, Vec3 delta) {
    Game *g = a->g;
    Vec3 p = a->pos;
    /* axis-separated moves keep the player sliding along walls */
    Vec3 t = p;
    t.x += delta.x;
    if (!player_collides(g, t)) p = t;
    t = p;
    t.z += delta.z;
    if (!player_collides(g, t)) p = t;
    t = p;
    t.y += delta.y;
    if (!player_collides(g, t)) {
        p = t;
        if (delta.y < 0) a->on_ground = 0;
    } else {
        if (delta.y < 0) a->on_ground = 1;
        a->vel.y = 0;
    }
    a->pos = p;
}

/* ------------------------------------------------------------------ */
/* starter kit: something to drive, crash and inspect on first launch  */

static void build_starter_kit(App *a) {
    Game *g = a->g;
    UndoStack *u = a->undo;
    int wood = matdb_find(&g->mats, "Wood");
    int rubber = matdb_find(&g->mats, "Rubber");
    int stone = matdb_find(&g->mats, "Stone");
    int water = matdb_find(&g->mats, "Water");
    int nova = matdb_find(&g->mats, "Novacite");
    /* car (same layout the acceptance tests drive) */
    Body *car = build_place_body_voxel(g, u, NULL, 20, 15, -21, rubber);
    if (car) {
        build_place_body_voxel(g, u, car, 24, 15, -21, rubber);
        build_place_body_voxel(g, u, car, 20, 15, -19, rubber);
        build_place_body_voxel(g, u, car, 24, 15, -19, rubber);
        for (int x = 20; x <= 24; x++)
            for (int z = -21; z <= -19; z++)
                build_place_body_voxel(g, u, car, x, 16, z, wood);
        int wi[4][3] = { {20,15,-21},{24,15,-21},{20,15,-19},{24,15,-19} };
        for (int i = 0; i < 4; i++)
            build_place_component(g, u, car,
                                  body_voxel_index(car, wi[i][0], wi[i][1],
                                                   wi[i][2]),
                                  COMP_WHEEL, 0, comp_default_param(COMP_WHEEL),
                                  i >= 2 ? 1.0f : 0.0f);
        build_place_component(g, u, car, body_voxel_index(car, 22, 16, -20),
                              COMP_MOTOR, 0, comp_default_param(COMP_MOTOR), 0);
        build_place_component(g, u, car, body_voxel_index(car, 21, 16, -20),
                              COMP_BATTERY, 0,
                              comp_default_param(COMP_BATTERY), 0);
        build_place_component(g, u, car, body_voxel_index(car, 23, 16, -20),
                              COMP_SEAT, 0, 0, 0);
    }
    /* crash-test wall */
    for (int y = 15; y <= 19; y++)
        for (int z = -34; z <= -27; z++)
            build_place_world(g, u, 26, y, z, wood);
    /* stone basin with water */
    for (int x = 30; x <= 33; x++)
        for (int z = -14; z <= -11; z++) {
            if (x == 30 || x == 33 || z == -14 || z == -11)
                build_place_world(g, u, x, 15, z, stone);
            else
                build_place_world(g, u, x, 15, z, water);
        }
    /* energy-cell blocks to shoot at */
    build_place_world(g, u, 34, 15, -22, nova);
    build_place_world(g, u, 34, 16, -22, nova);
    build_place_world(g, u, 35, 15, -22, nova);
    diag_event("Starter kit built: car, crash wall, water basin");
}

/* ------------------------------------------------------------------ */
/* editing                                                             */

static int comp_facing_for(int type, int option) {
    switch (type) {
        case COMP_WING:
        case COMP_CONTROL: return 2;            /* normal up */
        case COMP_THRUSTER: return option % 6;  /* T cycles direction */
        default: return 0;
    }
}

static void do_edit(App *a, const Pick *pk, int primary) {
    Game *g = a->g;
    if (!pk->hit) return;
    if (a->mode == MODE_BUILD) {
        if (primary) {
            int tx = pk->wx + pk->nx, ty = pk->wy + pk->ny,
                tz = pk->wz + pk->nz;
            if (pk->is_body) {
                /* builder wants the target cell in world voxel coords */
                Vec3 tc = v3_add(pk->center,
                                 v3(pk->nx * VOXEL_SIZE, pk->ny * VOXEL_SIZE,
                                    pk->nz * VOXEL_SIZE));
                build_place_body_voxel(g, a->undo, pk->body,
                                       coord_of_pos(tc.x),
                                       coord_of_pos(tc.y),
                                       coord_of_pos(tc.z), a->sel_mat);
            } else {
                build_place_world(g, a->undo, tx, ty, tz, a->sel_mat);
            }
        } else {
            if (pk->is_body)
                build_remove_body_voxel(g, a->undo, pk->body, pk->body_idx);
            else
                build_remove_world(g, a->undo, pk->wx, pk->wy, pk->wz);
        }
    } else if (a->mode == MODE_ASSEMBLE) {
        if (primary) {
            if (!pk->is_body) {
                phys_take_component(g, pk->wx, pk->wy, pk->wz);
            } else {
                float p2 = 0;
                if (a->sel_comp == COMP_WHEEL)
                    p2 = a->place_option ? 1.0f : 0.0f;
                if (a->sel_comp == COMP_CONTROL)
                    p2 = (float)(a->place_option % 3);
                build_place_component(g, a->undo, pk->body, pk->body_idx,
                                      a->sel_comp,
                                      comp_facing_for(a->sel_comp,
                                                      a->place_option),
                                      comp_default_param(a->sel_comp), p2);
            }
        } else {
            if (pk->is_body) {
                if (body_component_at(pk->body, pk->body_idx))
                    build_remove_component(g, a->undo, pk->body, pk->body_idx);
                else
                    build_remove_body_voxel(g, a->undo, pk->body,
                                            pk->body_idx);
            }
        }
    }
}

static void do_paint(App *a, const Pick *pk) {
    if (!pk->hit) return;
    if (pk->is_body)
        build_paint_body_voxel(a->g, a->undo, pk->body, pk->body_idx,
                               a->sel_mat);
    else
        build_paint_world(a->g, a->undo, pk->wx, pk->wy, pk->wz,
                          a->sel_mat);
}

/* ------------------------------------------------------------------ */
/* save / load / settings                                              */

static void do_save(App *a) {
    SaveMeta meta;
    memset(&meta, 0, sizeof(meta));
    meta.player_pos[0] = a->pos.x;
    meta.player_pos[1] = a->pos.y;
    meta.player_pos[2] = a->pos.z;
    meta.player_yaw = a->yaw;
    meta.player_pitch = a->pitch;
    int rc = save_world(a->g, a->save_path, &meta);
    diag_event(rc == 0 ? "World saved" : "Save failed (code %d)", rc);
}

static void do_load(App *a) {
    SaveMeta meta;
    int rc = load_world(a->g, a->save_path, &meta);
    if (rc == 0) {
        a->pos = v3(meta.player_pos[0], meta.player_pos[1],
                    meta.player_pos[2]);
        a->yaw = meta.player_yaw;
        a->pitch = meta.player_pitch;
        a->possessed = NULL;
        undo_clear(a->undo);
        diag_event("World loaded");
    } else {
        diag_event("Load failed (code %d)", rc);
    }
}

static void settings_path(char *out, size_t n) {
    char *pref = SDL_GetPrefPath("user", "VoxelSandbox");
    if (pref) {
        snprintf(out, n, "%ssettings.txt", pref);
        SDL_free(pref);
    } else {
        snprintf(out, n, "voxelsandbox-settings.txt");
    }
}

static void settings_load(App *a) {
    char path[512];
    settings_path(path, sizeof(path));
    FILE *f = fopen(path, "r");
    if (!f) return;
    float sens = 0, rad = 0;
    if (fscanf(f, "sensitivity %f\nrender_radius %f\n", &sens, &rad) == 2) {
        if (sens > 0.2f && sens < 5.0f) a->sensitivity = sens;
        if (rad >= 3 && rad <= 12) a->render_radius = (int)rad;
    }
    fclose(f);
}

static void settings_save(App *a) {
    char path[512];
    settings_path(path, sizeof(path));
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "sensitivity %f\nrender_radius %d\n", a->sensitivity,
            a->render_radius);
    fclose(f);
}

/* ------------------------------------------------------------------ */

static void new_world(App *a) {
    game_reset_world(a->g);
    a->possessed = NULL;
    undo_clear(a->undo);
    build_starter_kit(a);
    a->pos = v3(5.5f, 9.2f, -5.0f);
    a->vel = v3(0, 0, 0);
    a->yaw = 2.26f;
    a->pitch = -0.06f;
    diag_event("New world generated");
}

/* control state for the possessed body from the keyboard */
static ControlState read_vehicle_keys(void) {
    ControlState c;
    memset(&c, 0, sizeof(c));
    const Uint8 *ks = SDL_GetKeyboardState(NULL);
    if (ks[SDL_SCANCODE_W]) c.throttle += 1.0f;
    if (ks[SDL_SCANCODE_S]) c.throttle -= 1.0f;
    if (ks[SDL_SCANCODE_A]) c.steer -= 1.0f;
    if (ks[SDL_SCANCODE_D]) c.steer += 1.0f;
    if (ks[SDL_SCANCODE_UP]) c.pitch += 1.0f;
    if (ks[SDL_SCANCODE_DOWN]) c.pitch -= 1.0f;
    if (ks[SDL_SCANCODE_LEFT]) c.roll -= 1.0f;
    if (ks[SDL_SCANCODE_RIGHT]) c.roll += 1.0f;
    if (ks[SDL_SCANCODE_R]) c.yaw += 1.0f;
    if (ks[SDL_SCANCODE_F]) c.yaw -= 1.0f;
    c.brake = ks[SDL_SCANCODE_B] ? 1 : 0;
    c.fire = ks[SDL_SCANCODE_SPACE] ? 1 : 0;
    return c;
}

static void inspector_lines(App *a, const Pick *pk,
                            char *l1, char *l2, char *l3, size_t n) {
    l1[0] = l2[0] = l3[0] = 0;
    if (!pk->hit) return;
    Game *g = a->g;
    if (pk->is_body) {
        BodyVoxel *v = &pk->body->vox[pk->body_idx];
        const Material *m = matdb_get(&g->mats, v->mat);
        Component *c = body_component_at(pk->body, pk->body_idx);
        snprintf(l1, n, "%s - BODY %u (%d VOX, %.0f KG)", m->name,
                 pk->body->id, pk->body->nvox, pk->body->mass);
        snprintf(l2, n, "DAMAGE %d/255  TEMP %.0f K%s", v->damage,
                 v->temp, pk->body->sleeping ? "  SLEEPING" : "");
        if (c)
            snprintf(l3, n, "PART: %s  CONDITION %.0f%%  PARAM %.0f",
                     COMP_NAMES[c->type], c->condition * 100.0f, c->param);
        else
            snprintf(l3, n, "NO PART ON THIS VOXEL");
    } else {
        Voxel v = world_get(g->world, pk->wx, pk->wy, pk->wz);
        const Material *m = matdb_get(&g->mats, v.mat);
        float temp = temps_get(g->temps, pk->wx, pk->wy, pk->wz);
        snprintf(l1, n, "%s", m->name);
        snprintf(l2, n, "%s  DENSITY %.0f KG/M3  DAMAGE %d/255",
                 m->category, m->density, v.damage);
        snprintf(l3, n, "TEMP %.0f K  MELTS %.0f K  TENSILE %.0f MPA",
                 temp, m->melt_k, m->tensile);
    }
}

/* ------------------------------------------------------------------ */

static const char *find_data_dir(char *buf, size_t n) {
    const char *env = getenv("VXS_DATA_DIR");
    if (env) { snprintf(buf, n, "%s", env); return buf; }
    char *base = SDL_GetBasePath();
    if (base) {
        /* inside a .app: Contents/MacOS/ -> Contents/Resources/data */
        snprintf(buf, n, "%s../Resources/data", base);
        char test[640];
        snprintf(test, sizeof(test), "%s/materials.txt", buf);
        FILE *f = fopen(test, "r");
        if (f) { fclose(f); SDL_free(base); return buf; }
        snprintf(buf, n, "%sdata", base);
        snprintf(test, sizeof(test), "%s/materials.txt", buf);
        f = fopen(test, "r");
        if (f) { fclose(f); SDL_free(base); return buf; }
        SDL_free(base);
    }
    snprintf(buf, n, "data");
    return buf;
}

/* ------------------------------------------------------------------ */
/* interactive heartbeat (diagnostics; enabled by VXS_HEARTBEAT_FILE)  */
/*                                                                     */
/* When the env var names a file, the main loop appends one flushed    */
/* line per stage (events/sim/render/ui) plus one state line per       */
/* completed frame (stage=swap) carrying the player position, UI       */
/* state and a framebuffer probe of the HUD area. A stall leaves the   */
/* last stage line naming where the frame died, and the state lines    */
/* let tools/smoke_driver.c drive the real loop with synthetic input   */
/* and assert on observable responses. Zero cost when unset.           */

static FILE *g_hb;

static void hb_stage(long frame, const char *stage) {
    if (!g_hb) return;
    fprintf(g_hb, "frame=%ld stage=%s\n", frame, stage);
    fflush(g_hb);
}

/* Count HUD-evidence pixels in the back buffer (call after the UI
 * flush, before the swap): dark panel pixels in the top-left HUD
 * region and near-white pixels at the crosshair. Both read 0 when the
 * 2D pass draws nothing — the v1.0 defect this probe guards against. */
static void hb_probe_ui(int draw_w, int draw_h, int win_w, int win_h,
                        int *out_dark, int *out_white) {
    *out_dark = *out_white = -1;
    if (draw_w <= 0 || draw_h <= 0 || win_w <= 0 || win_h <= 0) return;
    float sx = (float)draw_w / (float)win_w;
    float sy = (float)draw_h / (float)win_h;
    /* HUD panel region (window coords, y from top): x 16..336, y 14..96 */
    int gx = (int)(16 * sx), gw = (int)(320 * sx);
    int gh = (int)(82 * sy), gy = draw_h - (int)(96 * sy);
    if (gx < 0) gx = 0;
    if (gy < 0) gy = 0;
    if (gx + gw > draw_w) gw = draw_w - gx;
    if (gy + gh > draw_h) gh = draw_h - gy;
    unsigned char *buf = malloc((size_t)gw * (size_t)gh * 3);
    if (buf) {
        int dark = 0;
        glReadPixels(gx, gy, gw, gh, GL_RGB, GL_UNSIGNED_BYTE, buf);
        for (int i = 0; i < gw * gh; i++) {
            int r = buf[i * 3], gg = buf[i * 3 + 1], b = buf[i * 3 + 2];
            if (r < 110 && gg < 120 && b < 135 && b > r) dark++;
        }
        free(buf);
        *out_dark = dark;
    }
    /* crosshair: 36x36 window px around the centre */
    int cw = (int)(36 * sx), ch = (int)(36 * sy);
    int cx = draw_w / 2 - cw / 2, cy = draw_h / 2 - ch / 2;
    buf = malloc((size_t)cw * (size_t)ch * 3);
    if (buf) {
        int white = 0;
        glReadPixels(cx, cy, cw, ch, GL_RGB, GL_UNSIGNED_BYTE, buf);
        for (int i = 0; i < cw * ch; i++) {
            int r = buf[i * 3], gg = buf[i * 3 + 1], b = buf[i * 3 + 2];
            if (r > 230 && gg > 230 && b > 230) white++;
        }
        free(buf);
        *out_white = white;
    }
}

int main(int argc, char **argv) {
    char data_dir[512];
    find_data_dir(data_dir, sizeof(data_dir));

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--selftest") == 0) {
            setenv("VXS_DATA_DIR", data_dir, 1);
            int fails = run_all_tests();
            printf("selftest: %s\n", fails ? "FAILURES" : "ALL PASS");
            return fails != 0;
        }
    }

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
                        SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_Window *win = SDL_CreateWindow(
        "Voxel Sandbox", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        1280, 800, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
    if (!win) {
        fprintf(stderr, "window: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GLContext glctx = SDL_GL_CreateContext(win);
    if (!glctx) {
        fprintf(stderr, "gl context: %s\n", SDL_GetError());
        return 1;
    }
    /* defensive: make sure a Finder-launched bundle's window is raised
     * and focused so the first keystrokes land in the game */
    SDL_RaiseWindow(win);
    SDL_GL_SetSwapInterval(1);

    char err[256];
    Game *g = game_create(data_dir, err, sizeof(err));
    if (!g) {
        fprintf(stderr, "game_create: %s\n", err);
        return 1;
    }
    if (render_init() != 0 || ui2d_init() != 0) {
        fprintf(stderr, "renderer init failed\n");
        return 1;
    }

    App a;
    memset(&a, 0, sizeof(a));
    a.g = g;
    a.undo = undo_create();
    a.mode = MODE_WALK;
    a.sel_mat = matdb_find(&g->mats, "Wood");
    if (a.sel_mat < 0) a.sel_mat = 1;
    a.sel_comp = COMP_WHEEL;
    a.sensitivity = 1.0f;
    a.render_radius = 6;
    a.chase_dist = 7.0f;
    {
        char *pref = SDL_GetPrefPath("user", "VoxelSandbox");
        if (pref) {
            snprintf(a.save_path, sizeof(a.save_path), "%sworld.vxs", pref);
            SDL_free(pref);
        } else {
            snprintf(a.save_path, sizeof(a.save_path), "world.vxs");
        }
    }
    settings_load(&a);
    {
        const char *hbp = getenv("VXS_HEARTBEAT_FILE");
        if (hbp && hbp[0]) g_hb = fopen(hbp, "w");
    }
    new_world(&a);
    a.help_open = 1; /* first launch shows help */
    if (g_hb) { fprintf(g_hb, "boot ok\n"); fflush(g_hb); }

    Uint64 freq = SDL_GetPerformanceFrequency();
    Uint64 last = SDL_GetPerformanceCounter();
    double phys_acc = 0, sim_acc = 0;
    double stat_phys_ms = 0, stat_sim_ms = 0, stat_render_ms = 0;
    int frames = 0, fps = 0;
    long frame_no = 0;
    double fps_timer = 0;
    float mx = 0, my = 0;
    int mdown = 0;

    while (!a.quit) {
        Uint64 now = SDL_GetPerformanceCounter();
        double frame_dt = (double)(now - last) / (double)freq;
        last = now;
        if (frame_dt > 0.25) frame_dt = 0.25;
        frames++;
        frame_no++;
        fps_timer += frame_dt;
        if (fps_timer >= 0.5) { fps = (int)(frames / fps_timer + 0.5); frames = 0; fps_timer = 0; }

        int clicked = 0;
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            switch (ev.type) {
                case SDL_QUIT:
                    a.quit = 1;
                    break;
                case SDL_MOUSEMOTION:
                    mx = (float)ev.motion.x;
                    my = (float)ev.motion.y;
                    if (a.captured && !a.possessed) {
                        float s = 0.0022f * a.sensitivity;
                        a.yaw += ev.motion.xrel * s;
                        a.pitch -= ev.motion.yrel * s;
                        if (a.pitch > 1.5f) a.pitch = 1.5f;
                        if (a.pitch < -1.5f) a.pitch = -1.5f;
                    }
                    break;
                case SDL_MOUSEWHEEL:
                    if (a.possessed) {
                        a.chase_dist -= ev.wheel.y * 0.7f;
                        if (a.chase_dist < 3.5f) a.chase_dist = 3.5f;
                        if (a.chase_dist > 14.0f) a.chase_dist = 14.0f;
                    } else if (a.mode == MODE_BUILD && !a.menu_open) {
                        /* wheel cycles the material selection */
                        int id = a.sel_mat + (ev.wheel.y > 0 ? 1 : -1);
                        if (id < 1) id = 1;
                        if (id >= g->mats.count) id = g->mats.count - 1;
                        a.sel_mat = id;
                    }
                    break;
                case SDL_MOUSEBUTTONDOWN:
                    mx = (float)ev.button.x;
                    my = (float)ev.button.y;
                    mdown = 1;
                    clicked = 1;
                    if (ev.button.button == SDL_BUTTON_LEFT) a.btn_l = 1;
                    if (ev.button.button == SDL_BUTTON_RIGHT) a.btn_r = 1;
                    if (!a.captured && !a.menu_open && !a.help_open &&
                        !a.diag_open && !a.ui_mouse) {
                        SDL_SetRelativeMouseMode(SDL_TRUE);
                        a.captured = 1;
                    } else if (a.captured && !a.menu_open && !a.help_open &&
                               !a.diag_open) {
                        Vec3 eye = v3_add(a.pos, v3(0, PLAYER_EYE, 0));
                        Vec3 dir = cam_forward(a.yaw, a.pitch);
                        if (a.possessed) {
                            Vec3 bf = quat_rotate(a.possessed->rot,
                                                  v3(0, 0, 1));
                            eye = a.possessed->pos;
                            dir = bf;
                        }
                        Pick pk = pick_target(g, eye, dir, 14.0f);
                        if (ev.button.button == SDL_BUTTON_LEFT)
                            do_edit(&a, &pk, 1);
                        else if (ev.button.button == SDL_BUTTON_RIGHT)
                            do_edit(&a, &pk, 0);
                        a.repeat_t = 0.28f;
                    }
                    break;
                case SDL_MOUSEBUTTONUP:
                    mdown = 0;
                    if (ev.button.button == SDL_BUTTON_LEFT) a.btn_l = 0;
                    if (ev.button.button == SDL_BUTTON_RIGHT) a.btn_r = 0;
                    break;
                case SDL_KEYDOWN: {
                    SDL_Keycode k = ev.key.keysym.sym;
                    int ctrl = (ev.key.keysym.mod & KMOD_CTRL) != 0;
                    if (k == SDLK_ESCAPE) {
                        if (a.possessed) {
                            a.pos = v3_add(a.possessed->pos, v3(0, 2.2f, 0));
                            a.possessed = NULL;
                            diag_event("Exited vehicle");
                        } else if (a.help_open || a.diag_open) {
                            a.help_open = a.diag_open = 0;
                        } else {
                            a.menu_open = !a.menu_open;
                            SDL_SetRelativeMouseMode(a.menu_open
                                                         ? SDL_FALSE
                                                         : SDL_TRUE);
                            a.captured = !a.menu_open;
                        }
                    } else if (k == SDLK_TAB) {
                        a.ui_mouse = !a.ui_mouse;
                        SDL_SetRelativeMouseMode(a.ui_mouse
                                                     ? SDL_FALSE
                                                     : SDL_TRUE);
                        a.captured = !a.ui_mouse;
                    } else if (ctrl && k == SDLK_z) {
                        undo_apply(g, a.undo);
                    } else if (ctrl && k == SDLK_y) {
                        redo_apply(g, a.undo);
                    } else if (k == SDLK_1) a.mode = MODE_WALK;
                    else if (k == SDLK_2) a.mode = MODE_BUILD;
                    else if (k == SDLK_3) a.mode = MODE_ASSEMBLE;
                    else if (k == SDLK_h) a.help_open = !a.help_open;
                    else if (k == SDLK_F3) a.diag_open = !a.diag_open;
                    else if (k == SDLK_F5) do_save(&a);
                    else if (k == SDLK_F9) do_load(&a);
                    else if (k == SDLK_n && !a.possessed) new_world(&a);
                    else if (k == SDLK_f && !a.possessed)
                        a.fly = !a.fly;
                    else if (k == SDLK_t) {
                        a.place_option = (a.place_option + 1) % 6;
                        diag_event("Place option %d", a.place_option);
                    } else if (k == SDLK_LEFTBRACKET ||
                               k == SDLK_RIGHTBRACKET) {
                        int d = k == SDLK_LEFTBRACKET ? -1 : 1;
                        int id = a.sel_mat + d;
                        if (id < 1) id = 1;
                        if (id >= g->mats.count) id = g->mats.count - 1;
                        a.sel_mat = id;
                    } else if (k == SDLK_e) {
                        if (a.possessed) {
                            a.pos = v3_add(a.possessed->pos, v3(0, 2.2f, 0));
                            a.possessed = NULL;
                            diag_event("Exited vehicle");
                        } else {
                            Vec3 eye = v3_add(a.pos, v3(0, PLAYER_EYE, 0));
                            Pick pk = pick_target(
                                g, eye, cam_forward(a.yaw, a.pitch), 6.0f);
                            if (pk.is_body &&
                                body_component_at(pk.body, pk.body_idx) &&
                                body_component_at(pk.body, pk.body_idx)->type
                                    == COMP_SEAT) {
                                a.possessed = pk.body;
                                diag_event("Driving body %u - E to exit",
                                           pk.body->id);
                            } else if (pk.is_body) {
                                a.possessed = pk.body;
                                diag_event("Possessed body %u (no seat: "
                                           "controls may not respond)",
                                           pk.body->id);
                            }
                        }
                    } else if (k == SDLK_p) {
                        Vec3 eye = v3_add(a.pos, v3(0, PLAYER_EYE, 0));
                        Pick pk = pick_target(
                            g, eye, cam_forward(a.yaw, a.pitch), 14.0f);
                        do_paint(&a, &pk);
                    } else if (k == SDLK_c) {
                        Vec3 eye = v3_add(a.pos, v3(0, PLAYER_EYE, 0));
                        Pick pk = pick_target(
                            g, eye, cam_forward(a.yaw, a.pitch), 14.0f);
                        if (pk.is_body) {
                            build_copy_body(g, &a.clip, pk.body);
                            diag_event("Copied body %u", pk.body->id);
                        }
                    } else if (k == SDLK_v) {
                        if (a.clip.has) {
                            Vec3 f = cam_forward(a.yaw, 0);
                            Vec3 at = v3_add(a.pos, v3_scale(f, 4.0f));
                            at.y += 1.0f;
                            build_paste(g, a.undo, &a.clip, at,
                                        quat_from_axis_angle(v3(0, 1, 0),
                                                             a.yaw));
                        }
                    } else if (k == SDLK_DELETE) {
                        Vec3 eye = v3_add(a.pos, v3(0, PLAYER_EYE, 0));
                        Pick pk = pick_target(
                            g, eye, cam_forward(a.yaw, a.pitch), 14.0f);
                        if (pk.is_body && pk.body != a.possessed) {
                            diag_event("Deleted body %u", pk.body->id);
                            body_destroy(g, pk.body);
                        }
                    }
                    break;
                }
            }
        }

        hb_stage(frame_no, "events");

        int win_w, win_h;
        SDL_GetWindowSize(win, &win_w, &win_h);
        int draw_w, draw_h;
        SDL_GL_GetDrawableSize(win, &draw_w, &draw_h);

        /* ---- simulation (fixed step) ---- */
        int paused = a.menu_open || a.help_open || a.diag_open;
        Uint64 t0 = SDL_GetPerformanceCounter();
        if (!paused) {
            /* player movement input */
            const Uint8 *ks = SDL_GetKeyboardState(NULL);
            if (!a.possessed) {
                Vec3 f = cam_forward(a.yaw, 0);
                Vec3 r = v3_norm(v3_cross(f, v3(0, 1, 0)));
                Vec3 wish = v3(0, 0, 0);
                if (ks[SDL_SCANCODE_W]) wish = v3_add(wish, f);
                if (ks[SDL_SCANCODE_S]) wish = v3_sub(wish, f);
                if (ks[SDL_SCANCODE_D]) wish = v3_add(wish, r);
                if (ks[SDL_SCANCODE_A]) wish = v3_sub(wish, r);
                float speed = a.fly ? 14.0f : 6.2f;
                if (v3_len(wish) > 0.01f)
                    wish = v3_scale(v3_norm(wish), speed);
                if (a.fly) {
                    Vec3 mv = v3_scale(wish, (float)frame_dt);
                    if (ks[SDL_SCANCODE_SPACE]) mv.y += speed * (float)frame_dt;
                    if (ks[SDL_SCANCODE_LCTRL] || ks[SDL_SCANCODE_RCTRL])
                        mv.y -= speed * (float)frame_dt;
                    player_move(&a, mv);
                    a.vel = v3(0, 0, 0);
                } else {
                    a.vel.x = wish.x;
                    a.vel.z = wish.z;
                    a.vel.y -= 19.0f * (float)frame_dt;
                    if (a.vel.y < -38.0f) a.vel.y = -38.0f;
                    if (ks[SDL_SCANCODE_SPACE] && a.on_ground) {
                        a.vel.y = 7.6f;
                        a.on_ground = 0;
                    }
                    player_move(&a, v3_scale(a.vel, (float)frame_dt));
                }
                if (a.pos.y < -30.0f) { /* fell out: respawn */
                    a.pos = v3(5.5f, 9.2f, -5.0f);
                    a.vel = v3(0, 0, 0);
                }
            }
            /* hold-to-repeat editing */
            if (a.captured && (a.btn_l || a.btn_r) && !a.possessed) {
                a.repeat_t -= (float)frame_dt;
                if (a.repeat_t <= 0) {
                    Vec3 eye = v3_add(a.pos, v3(0, PLAYER_EYE, 0));
                    Pick pk = pick_target(g, eye,
                                          cam_forward(a.yaw, a.pitch),
                                          14.0f);
                    do_edit(&a, &pk, a.btn_l ? 1 : 0);
                    a.repeat_t = 0.16f;
                }
            }
            ControlState ctrl = read_vehicle_keys();
            const ControlState *cptr = NULL;
            if (a.possessed) {
                /* possession validity: body may have been destroyed */
                int alive = 0;
                for (int i = 0; i < g->phys->nbodies; i++)
                    if (g->phys->bodies[i] == a.possessed) alive = 1;
                if (!alive) a.possessed = NULL;
                else cptr = &ctrl;
            }
            phys_acc += frame_dt;
            sim_acc += frame_dt;
            const float step = 1.0f / 60.0f;
            int guard = 0;
            while (phys_acc >= step && guard++ < 8) {
                phys_step(g, step, cptr);
                phys_acc -= step;
            }
            Uint64 t1 = SDL_GetPerformanceCounter();
            stat_phys_ms = (double)(t1 - t0) / freq * 1000.0;
            while (sim_acc >= 0.1) {
                sim_tick(g, 0.1f);
                sim_acc -= 0.1;
            }
            Uint64 t2 = SDL_GetPerformanceCounter();
            stat_sim_ms = (double)(t2 - t1) / freq * 1000.0;
            t0 = t2;
        }

        hb_stage(frame_no, "sim");

        /* ---- camera ---- */
        Vec3 eye;
        float vyaw = a.yaw, vpitch = a.pitch;
        if (a.possessed) {
            Body *b = a.possessed;
            Vec3 bf = quat_rotate(b->rot, v3(0, 0, 1));
            Vec3 back = v3_scale(bf, -a.chase_dist);
            eye = v3_add(v3_add(b->pos, back), v3(0, a.chase_dist * 0.38f, 0));
            Vec3 look = v3_add(b->pos, v3_scale(bf, 8.0f));
            Vec3 d = v3_norm(v3_sub(look, eye));
            vyaw = atan2f(d.x, d.z);
            vpitch = asinf(d.y < -1 ? -1 : d.y > 1 ? 1 : d.y);
        } else {
            eye = v3_add(a.pos, v3(0, PLAYER_EYE, 0));
        }

        /* ---- render ---- */
        glViewport(0, 0, draw_w, draw_h);
        glClearColor(0.62f, 0.74f, 0.88f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        float aspect = draw_h > 0 ? (float)draw_w / draw_h : 1.0f;
        Mat4 proj = mat4_perspective(1.22f, aspect, 0.08f, 600.0f);
        Mat4 view = view_matrix(eye, vyaw, vpitch);
        Mat4 vp = mat4_mul(proj, view);
        render_scene(g, &vp, eye, a.render_radius);
        Uint64 t3 = SDL_GetPerformanceCounter();
        stat_render_ms = (double)(t3 - t0) / freq * 1000.0;
        diag_refresh(g, stat_phys_ms, stat_sim_ms, stat_render_ms);

        /* selection box + ghost */
        Pick pk = pick_target(g, eye, cam_forward(vyaw, vpitch),
                              a.possessed ? 30.0f : 14.0f);
        if (pk.hit && !a.menu_open) {
            float e = 0.012f;
            Vec3 mn = v3(pk.center.x - 0.25f - e, pk.center.y - 0.25f - e,
                         pk.center.z - 0.25f - e);
            Vec3 mx2 = v3(pk.center.x + 0.25f + e, pk.center.y + 0.25f + e,
                          pk.center.z + 0.25f + e);
            render_box_lines(&vp, mn, mx2, 1, 1, 1, 0.9f);
        }

        hb_stage(frame_no, "render");

        /* ---- 2D UI ---- */
        ui2d_begin(win_w, win_h);
        ui_set_input(mx, my, mdown, clicked);
        if (!a.menu_open) {
            char l1[128], l2[128], l3[128];
            inspector_lines(&a, &pk, l1, l2, l3, sizeof(l1));
            const Material *sm = matdb_get(&g->mats, a.sel_mat);
            HudInfo hud;
            memset(&hud, 0, sizeof(hud));
            hud.mode = a.mode;
            hud.mode_name = a.mode == MODE_WALK ? "WALK"
                            : a.mode == MODE_BUILD ? "BUILD" : "ASSEMBLE";
            hud.selected_name = a.mode == MODE_ASSEMBLE
                                    ? COMP_NAMES[a.sel_comp]
                                    : sm->name;
            hud.sel_r = sm->r / 255.0f;
            hud.sel_g = sm->g / 255.0f;
            hud.sel_b = sm->b / 255.0f;
            hud.player_pos = a.pos;
            hud.fps = fps;
            hud.possessed = a.possessed != NULL;
            hud.target_line1 = l1;
            hud.target_line2 = l2;
            hud.target_line3 = l3;
            hud.last_event = g_diag.event_head > 0
                                 ? g_diag.events[(g_diag.event_head - 1) % 8]
                                 : "";
            hud.paused = paused;
            ui_draw_hud(&hud, win_w, win_h);
            if (a.mode == MODE_BUILD && a.ui_mouse) {
                int clicked_mat = ui_material_palette(g, a.sel_mat,
                                                      &a.pal_page,
                                                      win_w, win_h);
                if (clicked_mat > 0) a.sel_mat = clicked_mat;
            }
            if (a.mode == MODE_ASSEMBLE && a.ui_mouse) {
                int clicked_comp = ui_component_palette(a.sel_comp,
                                                         win_w, win_h);
                if (clicked_comp > 0) a.sel_comp = clicked_comp;
            }
            if (a.help_open) ui_draw_help(win_w, win_h);
            if (a.diag_open) ui_draw_diagnostics(g, win_w, win_h);
        } else {
            /* pause menu */
            float bw = 340, bh = 54, bx = (win_w - bw) * 0.5f;
            float by = win_h * 0.5f - 190;
            ui2d_quad(0, 0, (float)win_w, (float)win_h,
                      (UiColor){ 0, 0, 0, 0.45f });
            ui2d_text(bx + 40, by - 52, 3.0f, UI_WHITE, "VOXEL SANDBOX");
            by += 10;
            if (ui_button(bx, by, bw, bh, "RESUME")) {
                a.menu_open = 0;
                SDL_SetRelativeMouseMode(SDL_TRUE);
                a.captured = 1;
            }
            by += bh + 10;
            if (ui_button(bx, by, bw, bh, "SAVE WORLD")) do_save(&a);
            by += bh + 10;
            if (ui_button(bx, by, bw, bh, "LOAD WORLD")) {
                do_load(&a);
                a.menu_open = 0;
                SDL_SetRelativeMouseMode(SDL_TRUE);
                a.captured = 1;
            }
            by += bh + 10;
            if (ui_button(bx, by, bw, bh, "NEW WORLD")) {
                new_world(&a);
                a.menu_open = 0;
                SDL_SetRelativeMouseMode(SDL_TRUE);
                a.captured = 1;
            }
            by += bh + 10;
            if (ui_button(bx, by, bw, bh, "HELP")) {
                a.help_open = 1;
                a.menu_open = 0;
            }
            by += bh + 16;
            ui_slider(bx, by, 200, "MOUSE SENSITIVITY", &a.sensitivity,
                      0.3f, 3.0f);
            by += 52;
            float rad = (float)a.render_radius;
            if (ui_slider(bx, by, 200, "VIEW DISTANCE (CHUNKS)", &rad,
                          3.0f, 10.0f)) {
                a.render_radius = (int)(rad + 0.5f);
            }
            by += 62;
            if (ui_button(bx, by, bw, bh, "QUIT")) a.quit = 1;
        }
        ui2d_flush();
        hb_stage(frame_no, "ui");
        int hb_dark = -1, hb_white = -1;
        if (g_hb && (frame_no % 30) == 1)
            hb_probe_ui(draw_w, draw_h, win_w, win_h, &hb_dark, &hb_white);
        SDL_GL_SwapWindow(win);
        if (g_hb) {
            fprintf(g_hb,
                    "frame=%ld stage=swap pos=%.2f,%.2f,%.2f help=%d "
                    "menu=%d diag=%d cap=%d ui_dark=%d ui_white=%d\n",
                    frame_no, a.pos.x, a.pos.y, a.pos.z, a.help_open,
                    a.menu_open, a.diag_open, a.captured, hb_dark, hb_white);
            fflush(g_hb);
        }
    }

    settings_save(&a);
    undo_destroy(a.undo);
    render_shutdown();
    ui2d_shutdown();
    game_destroy(g);
    SDL_GL_DeleteContext(glctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
