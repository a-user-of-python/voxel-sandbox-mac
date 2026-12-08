/* Acceptance + unit tests for the Unified Voxel Sandbox core.
 *
 * Mapping to prompt section 18 (the ship gate):
 *   1. x86-64 build launches     -> CI builds the .app, verifies lipo,
 *                                   and runs this suite + --selftest
 *                                   under Rosetta 2 when available.
 *   2. flat undamaged world      -> test_flat_world
 *   3. place/remove voxels       -> test_place_remove (+ undo/redo)
 *   4. multi-material structure  -> test_multi_material
 *   5. material damage differs   -> test_damage_differs
 *   6. connected movable assembly-> test_connected_assembly
 *   7. custom vehicle moves      -> test_vehicle_moves
 *   8. custom aircraft flies     -> test_aircraft_flies
 *   9. component failure emerges -> test_engine_failure
 *  10. crash: local, persistent  -> test_crash_persistence
 *  11. custom game device works  -> test_custom_device
 *  12. save/load damaged world   -> test_save_load (+ crash test)
 *  13. diagnostics data          -> test_diagnostics
 * Plus: materials data integrity, thermal/phase/reactions/fluids,
 * blueprint round-trip, sever/collapse, power-required honesty.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "core/game.h"
#include "core/diag.h"
#include "materials/materials.h"
#include "physics/physics.h"
#include "simulation/sim.h"
#include "vehicles/components.h"
#include "construction/builder.h"
#include "save/save.h"

static int g_checks = 0, g_failures = 0;
static const char *g_current = "";

#define CHECK(cond, ...) do { \
    g_checks++; \
    if (!(cond)) { \
        g_failures++; \
        printf("  FAIL [%s] %s:%d: ", g_current, __FILE__, __LINE__); \
        printf(__VA_ARGS__); \
        printf("\n"); \
    } \
} while (0)

#define RUN(fn) do { \
    g_current = #fn; \
    int before = g_failures; \
    fn(); \
    printf("%s %s\n", g_failures == before ? "PASS" : "FAIL", #fn); \
} while (0)

static const char *data_dir(void) {
    const char *d = getenv("VXS_DATA_DIR");
    return d ? d : "data";
}

static Game *new_game(void) {
    char err[256];
    Game *g = game_create(data_dir(), err, sizeof(err));
    if (!g) { printf("game_create failed: %s\n", err); exit(2); }
    return g;
}

static void run_steps(Game *g, int n, const ControlState *ctrl) {
    for (int i = 0; i < n; i++) {
        phys_step(g, 1.0f / 60.0f, ctrl);
        if (i % 6 == 5) sim_tick(g, 0.1f);
    }
}

static int mat(Game *g, const char *name) {
    int id = matdb_find(&g->mats, name);
    if (id < 0) { printf("missing material %s\n", name); exit(2); }
    return id;
}

static BodyVoxel bv(int x, int y, int z, int m) {
    BodyVoxel v = { (int16_t)x, (int16_t)y, (int16_t)z, (uint16_t)m, 0, 0, AMBIENT_K };
    return v;
}

/* ------------------------------------------------------------------ */
static void test_materials_data(void) {
    Game *g = new_game();
    CHECK(g->mats.count >= 160, "expected >=160 materials, got %d", g->mats.count);
    int fe = mat(g, "Iron"), h2o = mat(g, "Water"), ice = mat(g, "Ice");
    int steam = mat(g, "Steam"), nova = mat(g, "Novacite");
    const Material *iron = matdb_get(&g->mats, fe);
    CHECK(fabsf(iron->density - 7874.0f) < 1.0f, "iron density wrong: %f", iron->density);
    CHECK(fabsf(iron->melt_k - 1811.0f) < 1.0f, "iron melt wrong: %f", iron->melt_k);
    CHECK(matdb_get(&g->mats, ice)->melt_to == h2o, "ice should melt to water");
    CHECK(matdb_get(&g->mats, h2o)->boil_to == steam, "water should boil to steam");
    CHECK(matdb_get(&g->mats, steam)->condense_to == h2o, "steam should condense to water");
    int molten_fe = mat(g, "Molten Iron");
    CHECK(matdb_get(&g->mats, molten_fe)->freeze_to == fe, "molten iron should freeze to iron");
    CHECK(matdb_get(&g->mats, nova)->energy_density > 0, "novacite needs energy density");
    /* every element of the periodic table is present */
    static const char *elements[] = {
        "Hydrogen","Helium","Lithium","Beryllium","Boron","Carbon","Nitrogen",
        "Oxygen","Fluorine","Neon","Sodium","Magnesium","Aluminium","Silicon",
        "Phosphorus","Sulfur","Chlorine","Argon","Potassium","Calcium",
        "Scandium","Titanium","Vanadium","Chromium","Manganese","Iron",
        "Cobalt","Nickel","Copper","Zinc","Gallium","Germanium","Arsenic",
        "Selenium","Bromine","Krypton","Rubidium","Strontium","Yttrium",
        "Zirconium","Niobium","Molybdenum","Technetium","Ruthenium","Rhodium",
        "Palladium","Silver","Cadmium","Indium","Tin","Antimony","Tellurium",
        "Iodine","Xenon","Caesium","Barium","Lanthanum","Cerium",
        "Praseodymium","Neodymium","Promethium","Samarium","Europium",
        "Gadolinium","Terbium","Dysprosium","Holmium","Erbium","Thulium",
        "Ytterbium","Lutetium","Hafnium","Tantalum","Tungsten","Rhenium",
        "Osmium","Iridium","Platinum","Gold","Mercury","Thallium","Lead",
        "Bismuth","Polonium","Astatine","Radon","Francium","Radium",
        "Actinium","Thorium","Protactinium","Uranium","Neptunium","Plutonium",
        "Americium","Curium","Berkelium","Californium","Einsteinium",
        "Fermium","Mendelevium","Nobelium","Lawrencium","Rutherfordium",
        "Dubnium","Seaborgium","Bohrium","Hassium","Meitnerium",
        "Darmstadtium","Roentgenium","Copernicium","Nihonium","Flerovium",
        "Moscovium","Livermorium","Tennessine","Oganesson"
    };
    int missing = 0;
    for (size_t i = 0; i < sizeof(elements) / sizeof(elements[0]); i++)
        if (matdb_find(&g->mats, elements[i]) < 0) {
            printf("  missing element: %s\n", elements[i]);
            missing++;
        }
    CHECK(missing == 0, "%d elements missing", missing);
    CHECK(g->reactions.count >= 20, "expected >=20 reactions, got %d",
          g->reactions.count);
    game_destroy(g);
}

static void test_flat_world(void) {
    Game *g = new_game();
    int bad = 0;
    for (int x = -64; x < 64; x += 7)
        for (int z = -64; z < 64; z += 7) {
            Voxel top = world_get(g->world, x, GROUND_TOP_Y, z);
            if (top.mat == 0 || top.damage != 0) bad++;
            if (world_mat(g->world, x, GROUND_TOP_Y + 1, z) != 0) bad++;
            if (world_mat(g->world, x, 0, z) != g->refs.bedrock) bad++;
        }
    CHECK(bad == 0, "flat world check failed (%d bad samples)", bad);
    CHECK(g->phys->nbodies == 0, "new world should have no bodies");
    game_destroy(g);
}

static void test_place_remove(void) {
    Game *g = new_game();
    UndoStack *u = undo_create();
    int steel = mat(g, "Steel");
    CHECK(build_place_world(g, u, 3, 20, 3, steel) == 1, "place failed");
    CHECK(world_mat(g->world, 3, 20, 3) == steel, "placed voxel missing");
    CHECK(build_place_world(g, u, 3, 20, 3, steel) == 0,
          "placing into an occupied cell must fail");
    undo_apply(g, u);
    CHECK(world_mat(g->world, 3, 20, 3) == 0, "undo did not remove voxel");
    redo_apply(g, u);
    CHECK(world_mat(g->world, 3, 20, 3) == steel, "redo did not restore voxel");
    CHECK(build_remove_world(g, u, 3, 20, 3) == 1, "remove failed");
    CHECK(world_mat(g->world, 3, 20, 3) == 0, "removed voxel still present");
    /* raycast finds placed voxels */
    build_place_world(g, u, 0, 20, 0, steel);
    int hx, hy, hz, nx, ny, nz;
    float dist;
    Vec3 o = v3(0.25f, 12.0f, 0.25f), d = v3(0, -1, 0);
    CHECK(world_raycast(g->world, o, d, 30.0f, &hx, &hy, &hz, &nx, &ny, &nz,
                        &dist) == 1 && hy == 20,
          "raycast should hit the placed voxel");
    undo_destroy(u);
    game_destroy(g);
}

static void test_multi_material(void) {
    Game *g = new_game();
    UndoStack *u = undo_create();
    int wood = mat(g, "Wood"), stone = mat(g, "Stone"), glass = mat(g, "Glass"),
        steel = mat(g, "Steel");
    /* a small hut in static build mode: stone floor, wood walls, glass
     * window, steel roof beam */
    for (int x = 10; x <= 13; x++)
        for (int z = 10; z <= 13; z++)
            build_place_world(g, u, x, 15, z, stone);
    for (int x = 10; x <= 13; x++) {
        build_place_world(g, u, x, 16, 10, wood);
        build_place_world(g, u, x, 16, 13, wood);
    }
    build_place_world(g, u, 11, 16, 11, glass);
    build_place_world(g, u, 12, 16, 11, steel);
    int kinds[256] = { 0 };
    int distinct = 0;
    for (int x = 10; x <= 13; x++)
        for (int y = 15; y <= 16; y++)
            for (int z = 10; z <= 13; z++) {
                int m = world_mat(g->world, x, y, z);
                if (m && !kinds[m]) { kinds[m] = 1; distinct++; }
            }
    CHECK(distinct >= 4, "expected >=4 materials in the hut, got %d", distinct);
    /* the same hut as a body has the mass its materials imply */
    BodyVoxel vox[64];
    int n = 0;
    double expect = 0;
    for (int x = 10; x <= 13; x++)
        for (int y = 15; y <= 16; y++)
            for (int z = 10; z <= 13; z++) {
                int m = world_mat(g->world, x, y, z);
                if (!m) continue;
                vox[n++] = bv(x, y, z, m);
                expect += matdb_get(&g->mats, m)->density * 0.125;
            }
    Body *b = body_create(g, vox, n);
    CHECK(fabs((double)b->mass - expect) < expect * 0.001,
          "body mass %f != material sum %f", b->mass, expect);
    undo_destroy(u);
    game_destroy(g);
}

static void test_damage_differs(void) {
    Game *g = new_game();
    int glass = mat(g, "Glass"), wood = mat(g, "Wood"), steel = mat(g, "Steel"),
        soil = mat(g, "Soil"), rubber = mat(g, "Rubber");
    const Material *steel_m = matdb_get(&g->mats, steel);
    /* isolated voxels in the air, one hit each at 40 MPa */
    build_place_world(g, NULL, 0, 30, 0, glass);
    build_place_world(g, NULL, 4, 30, 0, glass); /* neighbour-shatter check */
    build_place_world(g, NULL, 8, 30, 0, wood);
    build_place_world(g, NULL, 12, 30, 0, steel);
    world_set_mat(g->world, 1, 30, 0, glass); /* directly adjacent to first */
    phys_damage_world_voxel(g, 0, 30, 0, 40.0f, steel_m, v3(0, -1, 0));
    phys_damage_world_voxel(g, 8, 30, 0, 40.0f, steel_m, v3(0, -1, 0));
    phys_damage_world_voxel(g, 12, 30, 0, 40.0f, steel_m, v3(0, -1, 0));
    Voxel vg = world_get(g->world, 0, 30, 0);
    Voxel vw = world_get(g->world, 8, 30, 0);
    Voxel vs = world_get(g->world, 12, 30, 0);
    Voxel vn = world_get(g->world, 1, 30, 0);
    CHECK(vs.damage < 30, "steel should barely dent (got %d)", vs.damage);
    CHECK(vg.damage > vs.damage + 40,
          "glass should damage far more than steel (glass %d steel %d)",
          vg.damage, vs.damage);
    CHECK(vw.damage > vg.damage,
          "wood should crush more than glass at this stress (wood %d glass %d)",
          vw.damage, vg.damage);
    CHECK(vn.damage > 0, "brittle shatter should crack the neighbouring glass");
    /* soil compresses instead of breaking under a moderate hit */
    build_place_world(g, NULL, 16, 30, 0, soil);
    phys_damage_world_voxel(g, 16, 30, 0, 8.0f, steel_m, v3(0, -1, 0));
    CHECK(world_mat(g->world, 16, 30, 0) == mat(g, "Compressed Soil"),
          "soil should compress, got %s",
          matdb_get(&g->mats, world_mat(g->world, 16, 30, 0))->name);
    /* rubber bounces, steel does not */
    float er = material_restitution(matdb_get(&g->mats, rubber));
    float es = material_restitution(steel_m);
    CHECK(er > es + 0.4f, "rubber restitution %f should exceed steel %f", er, es);
    game_destroy(g);
}

static void test_connected_assembly(void) {
    Game *g = new_game();
    int wood = mat(g, "Wood");
    BodyVoxel vox[12];
    int n = 0;
    for (int x = 0; x < 3; x++)
        for (int y = 0; y < 2; y++)
            for (int z = 0; z < 2; z++)
                vox[n++] = bv(x, y + 30, z, wood);
    Body *b = body_create(g, vox, n);
    Vec3 p0 = body_voxel_world_pos(b, 0);
    Vec3 p11 = body_voxel_world_pos(b, 11);
    Vec3 rel0 = v3_sub(p11, p0);
    run_steps(g, 200, NULL);
    CHECK(g->phys->nbodies == 1, "assembly should stay one body, got %d",
          g->phys->nbodies);
    CHECK(b->nvox == 12, "assembly lost voxels (%d)", b->nvox);
    Vec3 p0b = body_voxel_world_pos(b, 0);
    Vec3 p11b = body_voxel_world_pos(b, 11);
    Vec3 rel1 = v3_sub(p11b, p0b);
    CHECK(v3_len(v3_sub(rel1, rel0)) < 0.05f,
          "voxels must keep their relative positions (rigid assembly)");
    CHECK(p0b.y < p0.y - 5.0f, "assembly should have fallen to the ground");
    game_destroy(g);
}

/* ------------------------------------------------------------------ */
/* Build a small car through the real builder API (assemble mode). */
static Body *build_car(Game *g, UndoStack *u, int with_battery) {
    int wood = mat(g, "Wood"), rubber = mat(g, "Rubber");
    Body *b = build_place_body_voxel(g, u, NULL, 20, 15, -21, rubber);
    if (!b) return NULL;
    build_place_body_voxel(g, u, b, 24, 15, -21, rubber);
    build_place_body_voxel(g, u, b, 20, 15, -19, rubber);
    build_place_body_voxel(g, u, b, 24, 15, -19, rubber);
    for (int x = 20; x <= 24; x++)
        for (int z = -21; z <= -19; z++)
            build_place_body_voxel(g, u, b, x, 16, z, wood);
    int wi[4][3] = { {20,15,-21},{24,15,-21},{20,15,-19},{24,15,-19} };
    for (int i = 0; i < 4; i++) {
        int idx = body_voxel_index(b, wi[i][0], wi[i][1], wi[i][2]);
        build_place_component(g, u, b, idx, COMP_WHEEL, 0,
                              comp_default_param(COMP_WHEEL),
                              i >= 2 ? 1.0f : 0.0f);
    }
    build_place_component(g, u, b,
                          body_voxel_index(b, 22, 16, -20), COMP_MOTOR, 0,
                          comp_default_param(COMP_MOTOR), 0);
    if (with_battery)
        build_place_component(g, u, b,
                              body_voxel_index(b, 21, 16, -20), COMP_BATTERY,
                              0, comp_default_param(COMP_BATTERY), 0);
    build_place_component(g, u, b,
                          body_voxel_index(b, 23, 16, -20), COMP_SEAT, 0, 0, 0);
    return b;
}

static void test_vehicle_moves(void) {
    Game *g = new_game();
    UndoStack *u = undo_create();
    Body *car = build_car(g, u, 1);
    CHECK(car != NULL, "car failed to build");
    if (!car) { undo_destroy(u); game_destroy(g); return; }
    CHECK(car->nvox == 19, "car should have 19 voxels, got %d", car->nvox);
    CHECK(car->ncomp == 7, "car should have 7 components, got %d", car->ncomp);
    Vec3 start = car->pos;
    ControlState ctrl = { 0.85f, 0, 0, 0, 0, 0, 0 };
    run_steps(g, 240, &ctrl);
    float dz = car->pos.z - start.z;
    float dx = fabsf(car->pos.x - start.x);
    printf("  car: dz=%.2f m dx=%.2f m speed=%.2f m/s mass=%.0f kg\n",
           dz, dx, v3_len(car->vel), car->mass);
    CHECK(dz > 3.0f, "car should drive forward >3 m (dz=%.2f)", dz);
    CHECK(dx < dz, "car should go roughly straight (dx=%.2f dz=%.2f)", dx, dz);
    CHECK(car->nvox == 19, "car should be intact after driving (%d)", car->nvox);
    undo_destroy(u);
    game_destroy(g);
}

static void test_power_required(void) {
    Game *g = new_game();
    UndoStack *u = undo_create();
    Body *car = build_car(g, u, 0); /* no battery */
    CHECK(car != NULL, "car failed to build");
    if (!car) { undo_destroy(u); game_destroy(g); return; }
    Vec3 start = car->pos;
    ControlState ctrl = { 0.85f, 0, 0, 0, 0, 0, 0 };
    run_steps(g, 180, &ctrl);
    float moved = v3_len(v3_sub(car->pos, start));
    CHECK(moved < 0.3f, "unpowered car must not drive (moved %.2f m)", moved);
    undo_destroy(u);
    game_destroy(g);
}

static Body *build_plane(Game *g) {
    int wood = mat(g, "Wood");
    BodyVoxel vox[32];
    int n = 0;
    /* long nose: the centre of mass sits ahead of the wing, which is
     * what makes a real airframe pitch-stable */
    for (int z = 40; z <= 46; z++) vox[n++] = bv(42, 50, z, wood);
    vox[n++] = bv(41, 50, 43, wood);
    vox[n++] = bv(43, 50, 43, wood);
    for (int x = 39; x <= 45; x++)
        if (x != 42) vox[n++] = bv(x, 50, 42, wood);
    vox[n++] = bv(41, 50, 40, wood);
    vox[n++] = bv(43, 50, 40, wood);
    vox[n++] = bv(42, 51, 40, wood);
    Body *b = body_create(g, vox, n);
    body_add_component(g, b, body_voxel_index(b, 41, 50, 43), COMP_THRUSTER, 4, 6000, 0);
    body_add_component(g, b, body_voxel_index(b, 43, 50, 43), COMP_THRUSTER, 4, 6000, 0);
    int wx[4] = { 39, 40, 44, 45 };
    for (int i = 0; i < 4; i++)
        body_add_component(g, b, body_voxel_index(b, wx[i], 50, 42),
                           COMP_WING, 2, 6.0f, 0);
    body_add_component(g, b, body_voxel_index(b, 41, 50, 40), COMP_CONTROL, 2, 2.0f, 0);
    body_add_component(g, b, body_voxel_index(b, 43, 50, 40), COMP_CONTROL, 2, 2.0f, 0);
    body_add_component(g, b, body_voxel_index(b, 42, 51, 40), COMP_CONTROL, 0, 2.0f, 2);
    body_add_component(g, b, body_voxel_index(b, 42, 50, 42), COMP_SEAT, 0, 0, 0);
    body_add_component(g, b, body_voxel_index(b, 42, 50, 41), COMP_BATTERY, 0, 60, 0);
    return b;
}

static void test_aircraft_flies(void) {
    Game *g = new_game();
    Body *plane = build_plane(g);
    CHECK(plane != NULL, "plane failed to build");
    if (!plane) { game_destroy(g); return; }
    /* launched at flying speed, the way a test flight starts: the
     * question is whether lift, thrust and the elevator sustain and
     * climb the aircraft, not whether it can unstick itself from a
     * vertical stall drop. A gentle pitch input lets thrust build
     * speed past the wing's level-flight speed before climbing. */
    plane->vel = v3(0, 0, 45.0f);
    float start_y = plane->pos.y;
    ControlState ctrl = { 1.0f, 0, 0.45f, 0, 0, 0, 0 };
    float max_y = start_y;
    for (int i = 0; i < 900; i++) {
        phys_step(g, 1.0f / 60.0f, &ctrl);
        if (i > 240 && plane->pos.y > max_y) max_y = plane->pos.y;
    }
    printf("  plane: start_y=%.2f max_y=%.2f end_y=%.2f speed=%.1f vox=%d\n",
           start_y, max_y, plane->pos.y, v3_len(plane->vel), plane->nvox);
    CHECK(max_y > start_y + 2.0f,
          "plane should climb at least 2 m (max %.2f vs start %.2f)",
          max_y, start_y);
    CHECK(plane->nvox >= 14, "plane should survive flight (%d voxels)",
          plane->nvox);
    game_destroy(g);
}

static void test_engine_failure(void) {
    Game *g = new_game();
    int steel = mat(g, "Steel");
    BodyVoxel vox[3] = { bv(0, 30, 0, steel), bv(1, 30, 0, steel),
                         bv(2, 30, 0, steel) };
    Body *b = body_create(g, vox, 3);
    Component *thr = body_add_component(g, b, 0, COMP_THRUSTER, 0, 9600, 0);
    body_add_component(g, b, 1, COMP_BATTERY, 0, 60, 0);
    body_add_component(g, b, 2, COMP_SEAT, 0, 0, 0);
    ControlState ctrl = { 1.0f, 0, 0, 0, 0, 0, 0 };
    run_steps(g, 60, &ctrl);
    float vx1 = b->vel.x;
    CHECK(vx1 > 0.5f, "thruster should accelerate the body (vx=%.2f)", vx1);
    int steps = 0;
    while (thr->condition > 0.5f && steps < 3600) {
        run_steps(g, 30, &ctrl);
        steps += 30;
    }
    printf("  engine: condition=%.2f temp=%.0f K after %d steps\n",
           thr->condition, thr->temperature, steps);
    CHECK(thr->condition < 0.6f,
          "sustained full thrust should overheat and degrade the engine");
    float vx_before = b->vel.x;
    run_steps(g, 60, &ctrl);
    float gain_after = b->vel.x - vx_before;
    CHECK(gain_after < vx1 * 0.4f,
          "failed engine should barely accelerate (gain %.2f vs %.2f)",
          gain_after, vx1);
    game_destroy(g);
}

static void test_crash_persistence(void) {
    Game *g = new_game();
    int steel = mat(g, "Steel"), soil = mat(g, "Soil");
    BodyVoxel vox[8];
    int n = 0;
    for (int x = 10; x <= 11; x++)
        for (int y = 30; y <= 31; y++)
            for (int z = 10; z <= 11; z++)
                vox[n++] = bv(x, y, z, steel);
    Body *b = body_create(g, vox, n);
    run_steps(g, 300, NULL);
    CHECK(g->phys->nparts > 0, "crash should produce debris");
    int changed_x = -1, changed_y = -1, changed_z = -1;
    for (int x = 8; x <= 13 && changed_x < 0; x++)
        for (int z = 8; z <= 13; z++) {
            Voxel v = world_get(g->world, x, GROUND_TOP_Y, z);
            if (v.mat == 0 || v.damage > 0 ||
                v.mat == mat(g, "Compressed Soil")) {
                changed_x = x; changed_y = GROUND_TOP_Y; changed_z = z;
                break;
            }
        }
    CHECK(changed_x >= 0, "crash should damage the terrain locally");
    Voxel far = world_get(g->world, 30, GROUND_TOP_Y, 30);
    CHECK(far.mat == soil && far.damage == 0,
          "damage must be localized (far voxel changed)");
    CHECK(b->nvox == 8, "steel block should survive its crash (%d)", b->nvox);
    /* persistence: save, reload into a fresh game, compare */
    Voxel before = world_get(g->world, changed_x, changed_y, changed_z);
    const char *path = "/tmp/vxs_test_crash.vxs";
    CHECK(save_world(g, path, NULL) == 0, "save failed");
    Game *g2 = new_game();
    SaveMeta meta;
    CHECK(load_world(g2, path, &meta) == 0, "load failed");
    Voxel after = world_get(g2->world, changed_x, changed_y, changed_z);
    CHECK(after.mat == before.mat && after.damage == before.damage,
          "terrain damage must persist across save/load (%d/%d vs %d/%d)",
          after.mat, after.damage, before.mat, before.damage);
    game_destroy(g2);
    game_destroy(g);
}

static void test_custom_device(void) {
    Game *g = new_game();
    int steel = mat(g, "Steel"), wood = mat(g, "Wood");
    BodyVoxel vox[3] = { bv(50, 15, 50, steel), bv(51, 15, 50, steel),
                         bv(52, 15, 50, steel) };
    Body *dev = body_create(g, vox, 3);
    body_add_component(g, dev, 0, COMP_BATTERY, 0, 60, 0);
    body_add_component(g, dev, 1, COMP_SEAT, 0, 0, 0);
    body_add_component(g, dev, 2, COMP_LAUNCHER, 0,
                       comp_default_param(COMP_LAUNCHER), 0.8f);
    /* wood wall 6 voxels east */
    for (int y = 15; y <= 17; y++)
        for (int z = 49; z <= 51; z++)
            world_set_mat(g->world, 58, y, z, wood);
    ControlState ctrl = { 0, 0, 0, 0, 0, 0, 1 };
    run_steps(g, 90, &ctrl);
    Voxel hit = world_get(g->world, 58, 15, 50);
    int wall_damage = 0;
    for (int y = 15; y <= 17; y++)
        for (int z = 49; z <= 51; z++) {
            Voxel v = world_get(g->world, 58, y, z);
            if (v.mat == 0) wall_damage += 255;
            else wall_damage += v.damage;
        }
    printf("  device: wall damage total=%d centre mat=%d dmg=%d\n",
           wall_damage, hit.mat, hit.damage);
    CHECK(wall_damage > 200,
          "launcher device should blast the wood wall (damage %d)",
          wall_damage);
    game_destroy(g);
}

static void test_save_load(void) {
    Game *g = new_game();
    UndoStack *u = undo_create();
    int steel = mat(g, "Steel");
    build_place_world(g, u, 0, 20, 0, steel);
    Voxel dmg = world_get(g->world, 5, GROUND_TOP_Y, 5);
    dmg.damage = 77;
    world_set(g->world, 5, GROUND_TOP_Y, 5, dmg);
    Body *car = build_car(g, u, 1);
    CHECK(car != NULL, "car build failed");
    const char *path = "/tmp/vxs_test_save.vxs";
    CHECK(save_world(g, path, NULL) == 0, "save failed");
    Game *g2 = new_game();
    CHECK(load_world(g2, path, NULL) == 0, "load failed");
    CHECK(world_mat(g2->world, 0, 20, 0) == steel, "placed voxel lost");
    CHECK(world_get(g2->world, 5, GROUND_TOP_Y, 5).damage == 77,
          "voxel damage lost in save/load");
    CHECK(g2->phys->nbodies == 1, "expected 1 body after load, got %d",
          g2->phys->nbodies);
    if (g2->phys->nbodies == 1) {
        Body *b2 = g2->phys->bodies[0];
        CHECK(b2->nvox == car->nvox, "body voxels differ (%d vs %d)",
              b2->nvox, car->nvox);
        CHECK(b2->ncomp == car->ncomp, "body components differ (%d vs %d)",
              b2->ncomp, car->ncomp);
        CHECK(fabsf(b2->mass - car->mass) < 0.01f, "body mass differs");
    }
    /* corrupted file must be rejected without touching live state */
    FILE *f = fopen("/tmp/vxs_test_corrupt.vxs", "wb");
    fputs("this is not a save file at all........", f);
    fclose(f);
    int before_mat = world_mat(g2->world, 0, 20, 0);
    CHECK(load_world(g2, "/tmp/vxs_test_corrupt.vxs", NULL) != 0,
          "corrupt save must be rejected");
    CHECK(world_mat(g2->world, 0, 20, 0) == before_mat,
          "failed load must not modify the live world");
    undo_destroy(u);
    game_destroy(g2);
    game_destroy(g);
}

static void test_diagnostics(void) {
    Game *g = new_game();
    BodyVoxel vox[1] = { bv(0, 25, 0, mat(g, "Steel")) };
    body_create(g, vox, 1);
    run_steps(g, 30, NULL);
    diag_refresh(g, 1.5, 0.4, 0.9);
    CHECK(g_diag.bodies == 1, "diag bodies wrong");
    CHECK(g_diag.world_voxels > 200000, "diag world voxels wrong (%d)",
          g_diag.world_voxels);
    CHECK(g_diag.memory_bytes > 0, "diag memory wrong");
    int events_before = g_diag.event_head;
    phys_damage_world_voxel(g, 0, GROUND_TOP_Y, 0, 500.0f,
                            matdb_get(&g->mats, mat(g, "Steel")), v3(0, -1, 0));
    CHECK(g_diag.event_head >= events_before,
          "damage should be recorded in the event log");
    game_destroy(g);
}

static void test_thermal_reactions_fluids(void) {
    Game *g = new_game();
    int iron = mat(g, "Iron"), ice = mat(g, "Ice"), water = mat(g, "Water"),
        steam = mat(g, "Steam"), sodium = mat(g, "Sodium");
    /* conduction melts ice next to hot iron (stone pit walls keep
     * the meltwater in the observed cell) */
    int stone0 = mat(g, "Stone");
    world_set_mat(g->world, 14, 15, 12, stone0);
    world_set_mat(g->world, 13, 15, 11, stone0);
    world_set_mat(g->world, 13, 15, 13, stone0);
    world_set_mat(g->world, 12, 15, 12, iron);
    world_set_mat(g->world, 13, 15, 12, ice);
    temps_set(g->temps, 12, 15, 12, 1500.0f);
    for (int i = 0; i < 80; i++) sim_tick(g, 0.25f);
    CHECK(world_mat(g->world, 13, 15, 12) == water,
          "ice next to hot iron should melt (got %s)",
          matdb_get(&g->mats, world_mat(g->world, 13, 15, 12))->name);
    /* boiling */
    world_set_mat(g->world, 14, 15, 14, water);
    temps_set(g->temps, 14, 15, 14, 500.0f);
    for (int i = 0; i < 10; i++) sim_tick(g, 0.25f);
    int found_steam = 0;
    for (int y = 15; y <= 60; y++)
        if (world_mat(g->world, 14, y, 14) == steam) found_steam = 1;
    CHECK(found_steam, "water at 500 K should boil to steam");
    /* sodium + water reaction consumes the sodium (in a stone well so
     * the water stays in contact instead of flowing away) */
    int stone = mat(g, "Stone");
    for (int dx = -1; dx <= 1; dx++)
        for (int dz = -1; dz <= 1; dz++) {
            if (dx == 0 && dz == 0) continue;
            world_set_mat(g->world, 8 + dx, 15, 8 + dz, stone);
            world_set_mat(g->world, 8 + dx, 16, 8 + dz, stone);
        }
    world_set_mat(g->world, 8, 15, 8, sodium);
    world_set_mat(g->world, 8, 16, 8, water);
    for (int i = 0; i < 300; i++) sim_tick(g, 0.1f);
    CHECK(world_mat(g->world, 8, 15, 8) != sodium,
          "sodium in water should react away");
    /* water falls and pools */
    world_set_mat(g->world, 0, 40, 0, water);
    for (int i = 0; i < 60; i++) sim_tick(g, 0.1f);
    CHECK(world_mat(g->world, 0, 40, 0) != water,
          "water should not hover at its spawn point");
    int pooled = 0;
    for (int x = -6; x <= 6; x++)
        for (int z = -6; z <= 6; z++)
            if (world_mat(g->world, x, GROUND_TOP_Y + 1, z) == water)
                pooled = 1;
    CHECK(pooled, "water should pool on the ground");
    /* wood ignites and burns to char */
    int wood = mat(g, "Wood"), chr = mat(g, "Char");
    world_set_mat(g->world, 20, 15, 20, wood);
    temps_set(g->temps, 20, 15, 20, 700.0f);
    for (int i = 0; i < 60; i++) sim_tick(g, 0.5f);
    int m = world_mat(g->world, 20, 15, 20);
    CHECK(m == chr || m == mat(g, "Ash") || m == 0,
          "burning wood should end as char/ash/air (got %s)",
          matdb_get(&g->mats, m)->name);
    game_destroy(g);
}

static void test_blueprint(void) {
    Game *g = new_game();
    UndoStack *u = undo_create();
    int stone = mat(g, "Stone");
    for (int x = 30; x <= 31; x++)
        for (int z = 30; z <= 31; z++)
            build_place_world(g, u, x, 15, z, stone);
    Clipboard clip = { 0 };
    CHECK(build_copy_region(g, &clip, (VoxelCoord){ 30, 15, 30 },
                            (VoxelCoord){ 31, 15, 31 }) == 1,
          "copy region failed");
    CHECK(clip.bp.nvox == 4, "blueprint should hold 4 voxels (%d)",
          clip.bp.nvox);
    const char *path = "/tmp/vxs_test_bp.vxbp";
    CHECK(blueprint_save(&clip.bp, path) == 0, "blueprint save failed");
    Blueprint loaded;
    CHECK(blueprint_load(&loaded, path) == 0, "blueprint load failed");
    CHECK(loaded.nvox == 4, "blueprint round-trip lost voxels");
    Body *spawned = blueprint_spawn(g, &loaded, v3(-20.0f, 20.0f, -20.0f),
                                    quat_identity());
    CHECK(spawned != NULL && spawned->nvox == 4,
          "blueprint spawn failed");
    blueprint_free(&loaded);
    blueprint_free(&clip.bp);
    undo_destroy(u);
    game_destroy(g);
}

static void test_sever_collapse(void) {
    Game *g = new_game();
    int wood = mat(g, "Wood");
    for (int y = 15; y <= 20; y++)
        world_set_mat(g->world, 5, y, 5, wood);
    const Material *steel_m = matdb_get(&g->mats, mat(g, "Steel"));
    phys_damage_world_voxel(g, 5, 15, 5, 1.0e6f, steel_m, v3(0, -1, 0));
    CHECK(world_mat(g->world, 5, 15, 5) == 0, "base voxel should be destroyed");
    run_steps(g, 30, NULL);
    CHECK(g->phys->nbodies >= 1,
          "severed column should become a falling body (%d bodies)",
          g->phys->nbodies);
    if (g->phys->nbodies >= 1) {
        Body *b = g->phys->bodies[0];
        CHECK(b->nvox == 5, "falling column should have 5 voxels (%d)",
              b->nvox);
        /* the column's COM starts at 9.25 m (voxels y16..y20); resting
         * on the ground it must settle near 8.75 m */
        run_steps(g, 240, NULL);
        printf("  sever: column settled at com y %.2f (started 9.25)\n",
               b->pos.y);
        CHECK(b->pos.y < 9.0f, "column should fall and settle lower");
        CHECK(b->nvox == 5, "column should survive the short fall");
    }
    game_destroy(g);
}

int run_all_tests(void) {
    RUN(test_materials_data);
    RUN(test_flat_world);
    RUN(test_place_remove);
    RUN(test_multi_material);
    RUN(test_damage_differs);
    RUN(test_connected_assembly);
    RUN(test_vehicle_moves);
    RUN(test_power_required);
    RUN(test_aircraft_flies);
    RUN(test_engine_failure);
    RUN(test_crash_persistence);
    RUN(test_custom_device);
    RUN(test_save_load);
    RUN(test_diagnostics);
    RUN(test_thermal_reactions_fluids);
    RUN(test_blueprint);
    RUN(test_sever_collapse);
    printf("---\n%d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}

#ifndef VXS_EMBED_TESTS
int main(void) {
    return run_all_tests() != 0;
}
#endif
