#include "simulation/sim.h"

#include <stdlib.h>
#include <string.h>

#include "core/diag.h"
#include "physics/physics.h"

/* Thermal conduction is time-scaled x40 versus the raw SI numbers so
 * that game-time heating/cooling is observable; relative material
 * behaviour (conductors vs insulators) follows the real data. */
#define THERMAL_RATE 40.0f

struct TempMap {
    int64_t *keys;
    float *vals;
    int cap;
    int count;
};

static int64_t tkey(int x, int y, int z) {
    return ((int64_t)(x + 1048576) << 35) | ((int64_t)(z + 1048576) << 14) |
           (int64_t)(y + 8192);
}

TempMap *temps_create(void) {
    TempMap *t = calloc(1, sizeof(TempMap));
    t->cap = 1024;
    t->keys = malloc((size_t)t->cap * sizeof(int64_t));
    t->vals = malloc((size_t)t->cap * sizeof(float));
    for (int i = 0; i < t->cap; i++) t->keys[i] = -1;
    return t;
}

void temps_destroy(TempMap *t) {
    if (!t) return;
    free(t->keys);
    free(t->vals);
    free(t);
}

void temps_clear(TempMap *t) {
    for (int i = 0; i < t->cap; i++) t->keys[i] = -1;
    t->count = 0;
}

static int temps_slot(TempMap *t, int64_t key) {
    unsigned h = (unsigned)(key * 0x9E3779B97F4A7C15ull >> 33) &
                 (unsigned)(t->cap - 1);
    while (t->keys[h] != -1 && t->keys[h] != key)
        h = (h + 1) & (unsigned)(t->cap - 1);
    return (int)h;
}

static void temps_grow(TempMap *t) {
    int oldcap = t->cap;
    int64_t *oldk = t->keys;
    float *oldv = t->vals;
    t->cap *= 2;
    t->keys = malloc((size_t)t->cap * sizeof(int64_t));
    t->vals = malloc((size_t)t->cap * sizeof(float));
    for (int i = 0; i < t->cap; i++) t->keys[i] = -1;
    t->count = 0;
    for (int i = 0; i < oldcap; i++) {
        if (oldk[i] == -1) continue;
        int s = temps_slot(t, oldk[i]);
        t->keys[s] = oldk[i];
        t->vals[s] = oldv[i];
        t->count++;
    }
    free(oldk);
    free(oldv);
}

float temps_get(TempMap *t, int x, int y, int z) {
    if (!t || t->count == 0) return AMBIENT_K;
    int s = temps_slot(t, tkey(x, y, z));
    return t->keys[s] == -1 ? AMBIENT_K : t->vals[s];
}

void temps_set(TempMap *t, int x, int y, int z, float kelvin) {
    /* Small deviations must be storable: a frontier cell gaining a
     * fraction of a kelvin per tick has to accumulate it, or heat can
     * never spread into it. The active set stays bounded because
     * thermal_world() retires cells that are near ambient AND have no
     * hot neighbour (see the cleanup there). */
    if (fabsf(kelvin - AMBIENT_K) < 0.02f) {
        temps_erase(t, x, y, z);
        return;
    }
    if (t->count > t->cap * 7 / 10) temps_grow(t);
    int64_t k = tkey(x, y, z);
    int s = temps_slot(t, k);
    if (t->keys[s] == -1) t->count++;
    t->keys[s] = k;
    t->vals[s] = kelvin;
}

void temps_erase(TempMap *t, int x, int y, int z) {
    if (!t || t->count == 0) return;
    int64_t k = tkey(x, y, z);
    int s = temps_slot(t, k);
    if (t->keys[s] == -1) return;
    /* linear-probing deletion: rehash the following cluster */
    t->keys[s] = -1;
    t->count--;
    int i = (s + 1) & (t->cap - 1);
    while (t->keys[i] != -1) {
        int64_t kk = t->keys[i];
        float vv = t->vals[i];
        t->keys[i] = -1;
        t->count--;
        int ns = temps_slot(t, kk);
        t->keys[ns] = kk;
        t->vals[ns] = vv;
        t->count++;
        i = (i + 1) & (t->cap - 1);
    }
}

int temps_count(TempMap *t) { return t ? t->count : 0; }

/* ---------------------------------------------------------------- */
static const int DIRS[6][3] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };

static float voxel_heat_capacity(const Material *m) {
    /* J/K for one 0.125 m^3 voxel */
    float c = m->density * 0.125f * m->heat_cap;
    return c > 1.0f ? c : 1.0f;
}

static void add_heat_world(Game *g, int x, int y, int z, float kj) {
    Voxel v = world_get(g->world, x, y, z);
    if (v.mat == 0) return;
    const Material *m = matdb_get(&g->mats, v.mat);
    float t = temps_get(g->temps, x, y, z);
    t += kj * 1000.0f / voxel_heat_capacity(m);
    temps_set(g->temps, x, y, z, t);
}

/* phase transitions for one world voxel at temp t; returns 1 if changed */
static int phase_check_world(Game *g, int x, int y, int z, float t) {
    Voxel v = world_get(g->world, x, y, z);
    if (v.mat == 0) return 0;
    const Material *m = matdb_get(&g->mats, v.mat);
    int target = -1;
    if (m->boil_to >= 0 && m->boil_k > 0 && t >= m->boil_k) target = m->boil_to;
    else if (m->melt_to >= 0 && m->melt_k > 0 && t >= m->melt_k) target = m->melt_to;
    else if (m->freeze_to >= 0) {
        const Material *solid = matdb_get(&g->mats, m->freeze_to);
        if (solid->melt_k > 0 && t <= solid->melt_k - 8.0f) target = m->freeze_to;
    } else if (m->condense_to >= 0) {
        const Material *liq = matdb_get(&g->mats, m->condense_to);
        if (liq->boil_k > 0 && t <= liq->boil_k - 8.0f) target = m->condense_to;
    }
    if (target < 0) return 0;
    Voxel nv = { (uint16_t)target, 0, 0 };
    world_set(g->world, x, y, z, nv);
    diag_event("Phase change: %s -> %s at %d,%d,%d (%.0f K)",
               m->name, matdb_get(&g->mats, target)->name, x, y, z, t);
    return 1;
}

static void thermal_world(Game *g, float dt) {
    TempMap *t = g->temps;
    if (t->count == 0) return;
    /* snapshot keys: the map mutates during the pass */
    int n = t->count;
    int64_t *keys = malloc((size_t)n * sizeof(int64_t));
    int w = 0;
    for (int i = 0; i < t->cap; i++)
        if (t->keys[i] != -1) keys[w++] = t->keys[i];
    n = w;
    for (int i = 0; i < n; i++) {
        int64_t k = keys[i];
        int x = (int)(k >> 35) - 1048576;
        int z = (int)((k >> 14) & 0x1FFFFF) - 1048576;
        int y = (int)(k & 0x3FFF) - 8192;
        Voxel v = world_get(g->world, x, y, z);
        if (v.mat == 0) { temps_erase(t, x, y, z); continue; }
        const Material *m = matdb_get(&g->mats, v.mat);
        float temp = temps_get(t, x, y, z);
        float cap = voxel_heat_capacity(m);
        /* retire lukewarm cells with no warm neighbour: this bounds
         * the active set to the thermal frontier */
        if (fabsf(temp - AMBIENT_K) < 0.35f) {
            int warm = 0;
            for (int d = 0; d < 6; d++) {
                float nt2 = temps_get(t, x + DIRS[d][0], y + DIRS[d][1],
                                      z + DIRS[d][2]);
                if (fabsf(nt2 - AMBIENT_K) > 0.35f) { warm = 1; break; }
            }
            if (!warm) { temps_erase(t, x, y, z); continue; }
        }
        /* burning holds temperature and consumes the voxel */
        if (v.flags & VX_FLAG_BURNING) {
            temp = m->ignition_k + 380.0f;
            temps_set(t, x, y, z, temp);
            int dmg = v.damage + (int)(dt * 26.0f);
            if (dmg >= 255) {
                int dest = m->burn_to;
                Vec3 wp = v3(voxel_center_coord(x), voxel_center_coord(y),
                             voxel_center_coord(z));
                phys_spawn_debris(g, wp, m, 2, v3(0, 1, 0), 1);
                if (m->energy_density > 0)
                    phys_radial_impulse(g, wp, m->energy_density * 1000.0f, 2.2f);
                if (dest >= 0) {
                    Voxel nv = { (uint16_t)dest, 0, 0 };
                    world_set(g->world, x, y, z, nv);
                } else {
                    world_set_mat(g->world, x, y, z, 0);
                }
                temps_erase(t, x, y, z);
                continue;
            }
            v.damage = (uint8_t)dmg;
            world_set(g->world, x, y, z, v);
        }
        /* conduction to 6 neighbours; open-air faces cool the voxel
         * once, proportional to how many faces are exposed */
        int air_faces = 0;
        for (int d = 0; d < 6; d++) {
            int nx = x + DIRS[d][0], ny = y + DIRS[d][1], nz = z + DIRS[d][2];
            Voxel nv2 = world_get(g->world, nx, ny, nz);
            if (nv2.mat == 0) {
                air_faces++;
                continue;
            }
            const Material *nm = matdb_get(&g->mats, nv2.mat);
            float nt = temps_get(t, nx, ny, nz);
            if (fabsf(nt - temp) < 0.05f) continue;
            float kk = 2.0f * m->therm_cond * nm->therm_cond /
                       (m->therm_cond + nm->therm_cond + 1e-6f);
            float gcond = kk * 0.5f * THERMAL_RATE; /* W/K */
            float dq = gcond * (nt - temp) * dt;    /* J */
            float maxdq = 0.22f * cap * fabsf(nt - temp);
            if (dq > maxdq) dq = maxdq;
            if (dq < -maxdq) dq = -maxdq;
            temp += dq / cap;
            float ncap = voxel_heat_capacity(nm);
            float nnt = nt - dq / ncap;
            /* neighbours accumulate heat gradually: insert them even
             * for small gains so the thermal frontier can advance
             * (the threshold matches temps_set's own storage floor) */
            if (fabsf(nnt - AMBIENT_K) > 0.02f ||
                temps_get(t, nx, ny, nz) != AMBIENT_K)
                temps_set(t, nx, ny, nz, nnt);
        }
        if (air_faces > 0)
            temp -= (temp - AMBIENT_K) * 0.012f * air_faces * dt;
        temps_set(t, x, y, z, temp);
        /* ignition */
        if (!(v.flags & VX_FLAG_BURNING) && m->flammability > 0.05f &&
            m->ignition_k > 0 && temp >= m->ignition_k) {
            Voxel bv = world_get(g->world, x, y, z);
            if (bv.mat == v.mat) {
                bv.flags |= VX_FLAG_BURNING;
                world_set(g->world, x, y, z, bv);
                diag_event("%s ignited at %d,%d,%d", m->name, x, y, z);
                continue;
            }
        }
        phase_check_world(g, x, y, z, temp);
    }
    free(keys);
}

/* body-voxel thermal: conduction inside bodies + phase/burning */
static void thermal_bodies(Game *g, float dt) {
    for (int bi = 0; bi < g->phys->nbodies; bi++) {
        Body *b = g->phys->bodies[bi];
        int hot = 0;
        for (int i = 0; i < b->nvox; i++)
            if (fabsf(b->vox[i].temp - AMBIENT_K) > 2.0f ||
                (b->vox[i].flags & VX_FLAG_BURNING)) { hot = 1; break; }
        if (!hot) continue;
        body_wake(b);
        float *nt = malloc((size_t)b->nvox * sizeof(float));
        for (int i = 0; i < b->nvox; i++) nt[i] = b->vox[i].temp;
        for (int i = 0; i < b->nvox; i++) {
            BodyVoxel *bv = &b->vox[i];
            const Material *m = matdb_get(&g->mats, bv->mat);
            float cap = voxel_heat_capacity(m);
            for (int d = 0; d < 6; d++) {
                int j = body_voxel_index(b, bv->x + DIRS[d][0],
                                         bv->y + DIRS[d][1],
                                         bv->z + DIRS[d][2]);
                if (j < 0) continue;
                const Material *nm = matdb_get(&g->mats, b->vox[j].mat);
                float kk = 2.0f * m->therm_cond * nm->therm_cond /
                           (m->therm_cond + nm->therm_cond + 1e-6f);
                float dq = kk * 0.5f * THERMAL_RATE *
                           (b->vox[j].temp - bv->temp) * dt;
                float maxdq = 0.22f * cap * fabsf(b->vox[j].temp - bv->temp);
                if (dq > maxdq) dq = maxdq;
                if (dq < -maxdq) dq = -maxdq;
                nt[i] += dq / cap;
            }
            if (bv->flags & VX_FLAG_BURNING) {
                nt[i] = m->ignition_k + 380.0f;
                int dmg = bv->damage + (int)(dt * 26.0f);
                bv->damage = (uint8_t)(dmg > 255 ? 255 : dmg);
                b->fracture_pending = 1;
                b->dirty_mesh = 1;
            } else if (m->flammability > 0.05f && m->ignition_k > 0 &&
                       nt[i] >= m->ignition_k) {
                bv->flags |= VX_FLAG_BURNING;
                diag_event("%s ignited on body %u", m->name, b->id);
            }
        }
        for (int i = 0; i < b->nvox; i++) {
            b->vox[i].temp = nt[i];
            /* phase change inside bodies */
            const Material *m = matdb_get(&g->mats, b->vox[i].mat);
            int target = -1;
            float t = nt[i];
            if (m->boil_to >= 0 && m->boil_k > 0 && t >= m->boil_k) target = m->boil_to;
            else if (m->melt_to >= 0 && m->melt_k > 0 && t >= m->melt_k) target = m->melt_to;
            if (target >= 0) {
                b->vox[i].mat = (uint16_t)target;
                b->dirty_mesh = 1;
                body_rebuild(g, b);
            }
        }
        free(nt);
    }
}

/* ---------------------------------------------------------------- */
/* reactions + corrosion over live (fluid) chunks and hot voxels     */
typedef struct { Game *g; float dt; int budget; } ReactCtx;

static void try_react_pair(Game *g, int ax, int ay, int az, int bx, int by,
                           int bz, float dt) {
    int ma = world_mat(g->world, ax, ay, az);
    int mb = world_mat(g->world, bx, by, bz);
    if (ma == 0 || mb == 0 || ma == mb) return;
    int swapped = 0;
    int ri = reactions_find(&g->reactions, ma, mb, &swapped);
    if (ri < 0) return;
    const Reaction *r = &g->reactions.items[ri];
    float ta = temps_get(g->temps, ax, ay, az);
    if (ta < r->min_temp || ta > r->max_temp) return;
    if (rng_float(&g->rng) > r->rate * dt) return;
    int out_a = swapped ? r->out_b : r->out_a;
    int out_b = swapped ? r->out_a : r->out_b;
    const char *na = matdb_get(&g->mats, ma)->name;
    const char *nb = matdb_get(&g->mats, mb)->name;
    if (out_a != -2) world_set_mat(g->world, ax, ay, az, out_a);
    if (out_b != -2) world_set_mat(g->world, bx, by, bz, out_b);
    if (r->energy_kj != 0) {
        add_heat_world(g, ax, ay, az, r->energy_kj * 0.5f);
        add_heat_world(g, bx, by, bz, r->energy_kj * 0.5f);
    }
    diag_event("Reaction: %s + %s (%.0f kJ)", na, nb, r->energy_kj);
}

static void react_chunk(Chunk *c, void *ud) {
    ReactCtx *ctx = ud;
    Game *g = ctx->g;
    if (c->fluid_count <= 0 || ctx->budget <= 0) return;
    for (int i = 0; i < CHUNK_VOL && ctx->budget > 0; i++) {
        Voxel v = c->v[i];
        if (v.mat == 0) continue;
        const Material *m = matdb_get(&g->mats, v.mat);
        if (m->state == MAT_SOLID) continue;
        int lx = i % CHUNK_N, lz = (i / CHUNK_N) % CHUNK_N, ly = i / (CHUNK_N * CHUNK_N);
        int x = c->cx * CHUNK_N + lx, y = c->cy * CHUNK_N + ly, z = c->cz * CHUNK_N + lz;
        ctx->budget--;
        for (int d = 0; d < 6; d++)
            try_react_pair(g, x, y, z, x + DIRS[d][0], y + DIRS[d][1],
                           z + DIRS[d][2], ctx->dt);
        /* corrosion: corrodible solids next to water/acid handled from
         * the fluid side as well */
    }
}

/* ---------------------------------------------------------------- */
/* fluids and gases: cellular pass over live chunks                  */
static void fluid_chunk(Chunk *c, void *ud) {
    Game *g = ud;
    if (c->fluid_count <= 0) return;
    /* local moved bitset */
    uint8_t moved[CHUNK_VOL / 8];
    memset(moved, 0, sizeof(moved));
    /* liquids/powders: bottom-up; gases: top-down. Two sweeps. */
    for (int sweep = 0; sweep < 2; sweep++) {
        for (int lyi = 0; lyi < CHUNK_N; lyi++) {
            int ly = (sweep == 0) ? lyi : (CHUNK_N - 1 - lyi);
            for (int lz = 0; lz < CHUNK_N; lz++) {
                for (int lx = 0; lx < CHUNK_N; lx++) {
                    int idx = chunk_index(lx, ly, lz);
                    if (moved[idx >> 3] & (1 << (idx & 7))) continue;
                    Voxel v = c->v[idx];
                    if (v.mat == 0) continue;
                    const Material *m = matdb_get(&g->mats, v.mat);
                    if (m->state == MAT_SOLID) continue;
                    int x = c->cx * CHUNK_N + lx, y = c->cy * CHUNK_N + ly,
                        z = c->cz * CHUNK_N + lz;
                    int dir = (m->state == MAT_GAS) ? 1 : -1;
                    if ((sweep == 0 && dir > 0) || (sweep == 1 && dir < 0))
                        continue;
                    int tx = x, ty = y + dir, tz = z;
                    int tmat = world_mat(g->world, tx, ty, tz);
                    const Material *tm = matdb_get(&g->mats, tmat);
                    int can_move = 0;
                    if (tmat == 0) can_move = 1;
                    else if (dir < 0 && tm->state == MAT_GAS) can_move = 1; /* sink through gas */
                    else if (dir > 0 && tm->state == MAT_LIQUID) can_move = 1; /* bubble up */
                    if (can_move) {
                        Voxel tv = world_get(g->world, tx, ty, tz);
                        float tt = temps_get(g->temps, tx, ty, tz);
                        float mt = temps_get(g->temps, x, y, z);
                        world_set(g->world, tx, ty, tz, v);
                        world_set(g->world, x, y, z, tv);
                        temps_set(g->temps, tx, ty, tz, mt);
                        temps_set(g->temps, x, y, z, tt);
                        moved[idx >> 3] |= (1 << (idx & 7));
                        continue;
                    }
                    /* sideways spread (liquids + gases); powders move
                     * diagonally down instead */
                    static const int H[4][2] = { {1,0},{-1,0},{0,1},{0,-1} };
                    int start = (int)(rng_next(&g->rng) & 3);
                    for (int s = 0; s < 4; s++) {
                        int d = (start + s) & 3;
                        int sx2 = x + H[d][0], sz2 = z + H[d][1];
                        int sy2 = (m->state == MAT_POWDER) ? y - 1 : y;
                        if (world_mat(g->world, sx2, sy2, sz2) != 0) continue;
                        if (m->state == MAT_POWDER &&
                            world_mat(g->world, sx2, y, sz2) != 0) continue;
                        Voxel tv = world_get(g->world, sx2, sy2, sz2);
                        float tt = temps_get(g->temps, sx2, sy2, sz2);
                        float mt = temps_get(g->temps, x, y, z);
                        world_set(g->world, sx2, sy2, sz2, v);
                        world_set(g->world, x, y, z, tv);
                        temps_set(g->temps, sx2, sy2, sz2, mt);
                        temps_set(g->temps, x, y, z, tt);
                        moved[idx >> 3] |= (1 << (idx & 7));
                        break;
                    }
                }
            }
        }
    }
}

void sim_tick(Game *g, float dt) {
    thermal_world(g, dt);
    thermal_bodies(g, dt);
    ReactCtx ctx = { g, dt, 4000 };
    world_foreach_chunk(g->world, react_chunk, &ctx);
    world_foreach_chunk(g->world, fluid_chunk, g);
    /* corrosion: hot/wet active voxels degrade slowly */
    /* (folded into the thermal pass budget; simple model: voxels in the
     * temp map adjacent to liquid water take corrosion damage) */
    TempMap *t = g->temps;
    if (t->count > 0) {
        int checked = 0;
        for (int i = 0; i < t->cap && checked < 512; i++) {
            if (t->keys[i] == -1) continue;
            checked++;
            int64_t k = t->keys[i];
            int x = (int)(k >> 35) - 1048576;
            int z = (int)((k >> 14) & 0x1FFFFF) - 1048576;
            int y = (int)(k & 0x3FFF) - 8192;
            Voxel v = world_get(g->world, x, y, z);
            if (v.mat == 0) continue;
            const Material *m = matdb_get(&g->mats, v.mat);
            if (m->corrosion < 0.3f) continue;
            int wet = 0;
            for (int d = 0; d < 6; d++) {
                int nm = world_mat(g->world, x + DIRS[d][0], y + DIRS[d][1],
                                   z + DIRS[d][2]);
                if (nm == g->refs.water || nm == matdb_find(&g->mats, "Acid"))
                    wet = 1;
            }
            if (!wet) continue;
            int dmg = v.damage + (int)(m->corrosion * dt * 6.0f);
            if (dmg >= 255) {
                phys_damage_world_voxel(g, x, y, z, 1.0e5f, m, v3(0, 1, 0));
            } else if (dmg != v.damage) {
                v.damage = (uint8_t)dmg;
                world_set(g->world, x, y, z, v);
            }
        }
    }
}
