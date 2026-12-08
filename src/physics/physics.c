#include "physics/physics.h"

#include <stdlib.h>
#include <string.h>

#include "core/diag.h"
#include "simulation/sim.h"
#include "vehicles/components.h"

#define MAX_DAMAGE_CALLS_PER_STEP 1024

static int pack_local(int x, int y, int z) {
    return ((x + 2048) << 22) | ((y + 2048) << 11) | (z + 2048);
}

static unsigned hash_packed(int p) {
    unsigned h = (unsigned)p * 2654435761u;
    return h >> 16;
}

/* ------------------------------------------------------------------ */
PhysWorld *phys_create(void) {
    PhysWorld *pw = calloc(1, sizeof(PhysWorld));
    pw->gravity = 9.81f;
    pw->next_body_id = 1;
    pw->capparts = PHYS_MAX_DEBRIS;
    pw->parts = calloc((size_t)pw->capparts, sizeof(Particle));
    return pw;
}

void phys_destroy(PhysWorld *pw) {
    if (!pw) return;
    free(pw->bodies);
    free(pw->projs);
    free(pw->parts);
    free(pw);
}

/* ------------------------------------------------------------------ */
static void body_compute_occ(Body *b) {
    free(b->occ);
    int cap = 16;
    while (cap < b->nvox * 2 + 16) cap *= 2;
    b->occ_cap = cap;
    b->occ = calloc((size_t)cap, sizeof(int));
    for (int i = 0; i < b->nvox; i++) {
        int key = pack_local(b->vox[i].x, b->vox[i].y, b->vox[i].z);
        unsigned h = hash_packed(key) & (unsigned)(cap - 1);
        while (b->occ[h] != 0) h = (h + 1) & (unsigned)(cap - 1);
        b->occ[h] = i + 1;
    }
}

int body_voxel_index(const Body *b, int x, int y, int z) {
    if (!b->occ) return -1;
    int key = pack_local(x, y, z);
    unsigned h = hash_packed(key) & (unsigned)(b->occ_cap - 1);
    while (b->occ[h] != 0) {
        int idx = b->occ[h] - 1;
        if (b->vox[idx].x == x && b->vox[idx].y == y && b->vox[idx].z == z)
            return idx;
        h = (h + 1) & (unsigned)(b->occ_cap - 1);
    }
    return -1;
}

static void body_compute_mass(Game *g, Body *b) {
    double mass = 0;
    Vec3 com = { 0, 0, 0 };
    Vec3 mn = { 1e30f, 1e30f, 1e30f }, mx = { -1e30f, -1e30f, -1e30f };
    const float voxel_vol = VOXEL_SIZE * VOXEL_SIZE * VOXEL_SIZE;
    for (int i = 0; i < b->nvox; i++) {
        const Material *m = matdb_get(&g->mats, b->vox[i].mat);
        double mv = m->density * voxel_vol;
        Vec3 c = v3(voxel_center_coord(b->vox[i].x),
                    voxel_center_coord(b->vox[i].y),
                    voxel_center_coord(b->vox[i].z));
        mass += mv;
        com = v3_add(com, v3_scale(c, (float)mv));
        if (c.x < mn.x) mn.x = c.x;
        if (c.y < mn.y) mn.y = c.y;
        if (c.z < mn.z) mn.z = c.z;
        if (c.x > mx.x) mx.x = c.x;
        if (c.y > mx.y) mx.y = c.y;
        if (c.z > mx.z) mx.z = c.z;
    }
    if (mass <= 0) mass = 1e-6;
    com = v3_scale(com, (float)(1.0 / mass));
    b->mass = (float)mass;
    b->com_local = com;
    b->aabb_min = mn;
    b->aabb_max = mx;
    /* diagonal inertia about COM, local frame */
    double ix = 0, iy = 0, iz = 0;
    for (int i = 0; i < b->nvox; i++) {
        const Material *m = matdb_get(&g->mats, b->vox[i].mat);
        double mv = m->density * voxel_vol;
        Vec3 c = v3(voxel_center_coord(b->vox[i].x),
                    voxel_center_coord(b->vox[i].y),
                    voxel_center_coord(b->vox[i].z));
        Vec3 d = v3_sub(c, com);
        ix += mv * (d.y * d.y + d.z * d.z);
        iy += mv * (d.x * d.x + d.z * d.z);
        iz += mv * (d.x * d.x + d.y * d.y);
    }
    /* add each voxel's own inertia (solid cube) */
    double self_i = mass * (VOXEL_SIZE * VOXEL_SIZE) / 6.0 / (b->nvox > 0 ? b->nvox : 1);
    ix += self_i * b->nvox * 0.0; /* negligible; kept explicit for clarity */
    b->inv_inertia = v3(ix > 1e-9 ? (float)(1.0 / ix) : 0.0f,
                        iy > 1e-9 ? (float)(1.0 / iy) : 0.0f,
                        iz > 1e-9 ? (float)(1.0 / iz) : 0.0f);
}

static Body *body_alloc(Game *g, const BodyVoxel *vox, int nvox,
                        Quat rot, Vec3 com_world) {
    PhysWorld *pw = g->phys;
    Body *b = calloc(1, sizeof(Body));
    b->id = pw->next_body_id++;
    b->capvox = nvox > 0 ? nvox : 1;
    b->vox = malloc((size_t)b->capvox * sizeof(BodyVoxel));
    if (nvox > 0) memcpy(b->vox, vox, (size_t)nvox * sizeof(BodyVoxel));
    b->nvox = nvox;
    b->touch = calloc((size_t)b->capvox, 1);
    for (int i = 0; i < nvox; i++)
        if (b->vox[i].temp == 0.0f) b->vox[i].temp = AMBIENT_K;
    body_compute_mass(g, b);
    body_compute_occ(b);
    b->rot = rot;
    b->pos = com_world;
    b->dirty_mesh = 1;
    if (pw->nbodies == pw->capbodies) {
        pw->capbodies = pw->capbodies ? pw->capbodies * 2 : 16;
        pw->bodies = realloc(pw->bodies, (size_t)pw->capbodies * sizeof(Body *));
    }
    pw->bodies[pw->nbodies++] = b;
    return b;
}

Body *body_create(Game *g, const BodyVoxel *vox, int nvox) {
    /* Identity placement: the body sits exactly where its local voxel
     * coordinates are. Compute COM first with a scratch pass. */
    Body *b = body_alloc(g, vox, nvox, quat_identity(), v3(0, 0, 0));
    b->pos = b->com_local;
    return b;
}

void body_destroy(Game *g, Body *b) {
    PhysWorld *pw = g->phys;
    for (int i = 0; i < pw->nbodies; i++) {
        if (pw->bodies[i] == b) {
            pw->bodies[i] = pw->bodies[--pw->nbodies];
            break;
        }
    }
    free(b->vox);
    free(b->comps);
    free(b->touch);
    free(b->occ);
    free(b);
}

void body_rebuild(Game *g, Body *b) {
    Vec3 old_com = b->com_local;
    body_compute_mass(g, b);
    /* keep world placement of the voxels: pos is the COM's world spot */
    Vec3 shift_local = v3_sub(b->com_local, old_com);
    b->pos = v3_add(b->pos, quat_rotate(b->rot, shift_local));
    body_compute_occ(b);
    b->dirty_mesh = 1;
    if (b->capvox > 0) {
        b->touch = realloc(b->touch, (size_t)b->capvox);
        memset(b->touch, 0, (size_t)b->capvox);
    }
}

Component *body_add_component(Game *g, Body *b, int voxel_idx, int type,
                              int facing, float param, float param2) {
    Component *existing = body_component_at(b, voxel_idx);
    if (existing) {
        existing->type = (uint8_t)type;
        existing->facing = (uint8_t)facing;
        existing->param = param;
        existing->param2 = param2;
        return existing;
    }
    if (b->ncomp == b->capcomp) {
        b->capcomp = b->capcomp ? b->capcomp * 2 : 8;
        b->comps = realloc(b->comps, (size_t)b->capcomp * sizeof(Component));
    }
    Component *c = &b->comps[b->ncomp++];
    memset(c, 0, sizeof(*c));
    c->voxel = voxel_idx;
    c->type = (uint8_t)type;
    c->facing = (uint8_t)facing;
    c->param = param;
    c->param2 = param2;
    c->condition = 1.0f;
    c->temperature = AMBIENT_K;
    b->dirty_mesh = 1;
    return c;
}

Component *body_component_at(Body *b, int voxel_idx) {
    for (int i = 0; i < b->ncomp; i++)
        if (b->comps[i].voxel == voxel_idx) return &b->comps[i];
    return NULL;
}

/* ------------------------------------------------------------------ */
Vec3 body_local_to_world(const Body *b, Vec3 local_m) {
    return v3_add(b->pos, quat_rotate(b->rot, v3_sub(local_m, b->com_local)));
}

Vec3 body_world_to_local(const Body *b, Vec3 world_m) {
    Vec3 d = quat_rotate(quat_conj(b->rot), v3_sub(world_m, b->pos));
    return v3_add(d, b->com_local);
}

Vec3 body_voxel_world_pos(const Body *b, int idx) {
    Vec3 c = v3(voxel_center_coord(b->vox[idx].x),
                voxel_center_coord(b->vox[idx].y),
                voxel_center_coord(b->vox[idx].z));
    return body_local_to_world(b, c);
}

Vec3 body_point_velocity(const Body *b, Vec3 world_point) {
    Vec3 r = v3_sub(world_point, b->pos);
    return v3_add(b->vel, v3_cross(b->angvel, r));
}

void body_apply_impulse_at(Body *b, Vec3 impulse, Vec3 world_point) {
    if (b->mass <= 0) return;
    b->vel = v3_add(b->vel, v3_scale(impulse, 1.0f / b->mass));
    Vec3 r = v3_sub(world_point, b->pos);
    Quat inv = quat_conj(b->rot);
    Vec3 rl = quat_rotate(inv, r);
    Vec3 jl = quat_rotate(inv, impulse);
    Vec3 tl = v3_cross(rl, jl);
    Vec3 dwl = v3(tl.x * b->inv_inertia.x, tl.y * b->inv_inertia.y,
                  tl.z * b->inv_inertia.z);
    b->angvel = v3_add(b->angvel, quat_rotate(b->rot, dwl));
}

void body_wake(Body *b) {
    b->sleeping = 0;
    b->sleep_timer = 0;
}

/* ------------------------------------------------------------------ */
/* Damage model                                                        */
float impact_stress_mpa(float rho_source, float vn_ms) {
    /* Kinetic energy density of the striking material, concentrated at
     * the contact patch (factor tuned so game-scale impacts against
     * published strength values give believable results; see docs). */
    float v = fabsf(vn_ms);
    return 0.5f * rho_source * v * v / 1.0e6f * 60.0f;
}

float impact_damage_points(const Material *target, const Material *source,
                           float stress_mpa) {
    (void)source;
    float strength;
    if (target->brittleness > 0.8f) {
        /* Brittle solids fail from flaws: their impact strength is the
         * geometric mean of tensile and compressive strength, so glass
         * (very strong in pure compression, weak in tension) shatters
         * while ductile metals use their full compressive strength. */
        strength = sqrtf(target->tensile * target->compressive) * 0.8f;
    } else {
        strength = target->compressive;
    }
    if (strength < 0.05f) strength = 0.05f;
    float ratio = stress_mpa / strength;
    float dmg = 255.0f * powf(ratio, 1.3f);
    if (dmg > 255.0f) dmg = 255.0f;
    return dmg;
}

float material_restitution(const Material *m) {
    if (m->state != MAT_SOLID) return 0.0f;
    /* Only true elastomers bounce; soft soils and foams absorb. The
     * category string is part of the material data. */
    if (strcmp(m->category, "Polymer") == 0 && m->youngs < 0.2f &&
        m->density > 500.0f)
        return 0.75f; /* rubber */
    return 0.05f + 0.10f * (1.0f - m->brittleness);
}

/* ------------------------------------------------------------------ */
void phys_spawn_debris(Game *g, Vec3 pos, const Material *m, int count,
                       Vec3 base_vel, int kind) {
    PhysWorld *pw = g->phys;
    for (int i = 0; i < count; i++) {
        Particle *p = &pw->parts[pw->part_head];
        pw->part_head = (pw->part_head + 1) % pw->capparts;
        if (pw->nparts < pw->capparts) pw->nparts++;
        p->pos = v3_add(pos, v3(rng_range(&g->rng, -0.2f, 0.2f),
                                rng_range(&g->rng, -0.2f, 0.2f),
                                rng_range(&g->rng, -0.2f, 0.2f)));
        p->vel = v3_add(base_vel, v3(rng_range(&g->rng, -1.6f, 1.6f),
                                     rng_range(&g->rng, 0.5f, 2.6f),
                                     rng_range(&g->rng, -1.6f, 1.6f)));
        p->size = rng_range(&g->rng, 0.06f, 0.2f);
        p->r = m->r; p->g = m->g; p->b = m->b;
        p->kind = (uint8_t)kind;
        p->max_life = p->life = rng_range(&g->rng, 6.0f, 16.0f);
        p->spin = rng_range(&g->rng, -4.0f, 4.0f);
    }
}

static void queue_sever(Game *g, int x, int y, int z) {
    PhysWorld *pw = g->phys;
    if (pw->sever_count < 256) {
        pw->sever_queue[pw->sever_count++] = (VoxelCoord){ x, y, z };
    }
}

static int g_radial_depth = 0;

static void release_energy(Game *g, Vec3 pos, const Material *m) {
    if (m->energy_density <= 0 || g_radial_depth >= 4) return;
    g_radial_depth++;
    phys_radial_impulse(g, pos, m->energy_density * 1000.0f,
                        1.5f + cbrtf(m->energy_density) * 0.9f);
    g_radial_depth--;
}

void phys_damage_world_voxel(Game *g, int x, int y, int z, float stress_mpa,
                             const Material *source, Vec3 dir) {
    Voxel v = world_get(g->world, x, y, z);
    if (v.mat == 0) return;
    const Material *target = matdb_get(&g->mats, v.mat);
    if (target->compressive >= 99999.0f) return; /* bedrock-class */
    float dmg = impact_damage_points(target, source, stress_mpa);
    if (dmg < 1.0f) return;
    g->phys->damage_events++;
    /* soil-like compression absorbs moderate hits instead of breaking */
    if (target->compress_to >= 0) {
        float strength = target->compressive;
        if (stress_mpa < 3.0f * strength) {
            Voxel nv = { (uint16_t)target->compress_to,
                         (uint8_t)(dmg * 0.25f), 0 };
            world_set(g->world, x, y, z, nv);
            diag_event("Soil compressed at %d,%d,%d (impact absorbed)", x, y, z);
            return;
        }
    }
    int total = v.damage + (int)dmg;
    if (total >= 255) {
        Vec3 wp = v3(voxel_center_coord(x), voxel_center_coord(y),
                     voxel_center_coord(z));
        phys_spawn_debris(g, wp, target, 3, v3_scale(dir, 1.5f), 0);
        world_set_mat(g->world, x, y, z, 0);
        temps_erase(g->temps, x, y, z);
        release_energy(g, wp, target);
        queue_sever(g, x, y, z);
    } else {
        v.damage = (uint8_t)total;
        world_set(g->world, x, y, z, v);
    }
    /* brittle shatter: a hard hit cracks same-material neighbours even
     * when the struck voxel itself survives */
    if (target->brittleness > 0.75f && dmg > 90.0f) {
        static const int D[6][3] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };
        for (int i = 0; i < 6; i++) {
            int nx = x + D[i][0], ny = y + D[i][1], nz = z + D[i][2];
            Voxel nv2 = world_get(g->world, nx, ny, nz);
            if (nv2.mat != 0 && nv2.mat == v.mat) {
                const Material *nt = matdb_get(&g->mats, nv2.mat);
                float nd = impact_damage_points(nt, source, stress_mpa * 0.45f);
                int nt2 = nv2.damage + (int)nd;
                if (nt2 >= 255) {
                    world_set_mat(g->world, nx, ny, nz, 0);
                    queue_sever(g, nx, ny, nz);
                } else if (nt2 > nv2.damage) {
                    nv2.damage = (uint8_t)nt2;
                    world_set(g->world, nx, ny, nz, nv2);
                }
            }
        }
    }
}

void phys_damage_body_voxel(Game *g, Body *b, int idx, float stress_mpa,
                            const Material *source, Vec3 dir) {
    if (idx < 0 || idx >= b->nvox) return;
    BodyVoxel *bv = &b->vox[idx];
    const Material *target = matdb_get(&g->mats, bv->mat);
    if (target->compressive >= 99999.0f) return;
    float dmg = impact_damage_points(target, source, stress_mpa);
    if (dmg < 1.0f) return;
    g->phys->damage_events++;
    body_wake(b);
    int total = bv->damage + (int)dmg;
    bv->damage = (uint8_t)(total > 255 ? 255 : total);
    b->fracture_pending = 1;
    b->dirty_mesh = 1;
    /* component damage follows its voxel */
    Component *c = body_component_at(b, idx);
    if (c && dmg > 4.0f) {
        c->condition -= dmg / 300.0f;
        if (c->condition < 0) c->condition = 0;
        if (c->condition <= 0.01f)
            diag_event("Component %s destroyed by damage",
                       COMP_NAMES[c->type]);
    }
    if (total >= 255) {
        Vec3 wp = body_voxel_world_pos(b, idx);
        release_energy(g, wp, target);
    }
}

void phys_radial_impulse(Game *g, Vec3 center, float energy_kj, float radius_m) {
    if (energy_kj <= 0) return;
    diag_event("Energy release: %.0f kJ, radius %.1f m", energy_kj, radius_m);
    int r = (int)ceilf(radius_m / VOXEL_SIZE);
    int cx = coord_of_pos(center.x), cy = coord_of_pos(center.y),
        cz = coord_of_pos(center.z);
    float base_stress = energy_kj * 3.0f; /* MPa at centre, tuned */
    for (int x = cx - r; x <= cx + r; x++)
        for (int y = cy - r; y <= cy + r; y++)
            for (int z = cz - r; z <= cz + r; z++) {
                Vec3 wp = v3(voxel_center_coord(x), voxel_center_coord(y),
                             voxel_center_coord(z));
                float d = v3_len(v3_sub(wp, center));
                if (d > radius_m) continue;
                float fall = 1.0f - d / radius_m;
                Voxel v = world_get(g->world, x, y, z);
                if (v.mat != 0) {
                    const Material *tm = matdb_get(&g->mats, v.mat);
                    phys_damage_world_voxel(g, x, y, z,
                                            base_stress * fall * fall, tm,
                                            v3_norm(v3_sub(wp, center)));
                }
            }
    /* push bodies */
    PhysWorld *pw = g->phys;
    for (int bi = 0; bi < pw->nbodies; bi++) {
        Body *b = pw->bodies[bi];
        float d = v3_len(v3_sub(b->pos, center));
        if (d > radius_m + v3_len(v3_sub(b->aabb_max, b->aabb_min))) continue;
        Vec3 dirv = v3_norm(v3_sub(b->pos, center));
        float fall = clampf(1.0f - d / (radius_m * 1.6f), 0.0f, 1.0f);
        float jmag = energy_kj * 22.0f * fall;
        body_apply_impulse_at(b, v3_scale(dirv, jmag), b->pos);
        body_wake(b);
        /* damage exposed voxels near the blast */
        int stride = b->nvox > 600 ? b->nvox / 600 : 1;
        for (int i = 0; i < b->nvox; i += stride) {
            Vec3 wp = body_voxel_world_pos(b, i);
            float dd = v3_len(v3_sub(wp, center));
            if (dd < radius_m) {
                const Material *tm = matdb_get(&g->mats, b->vox[i].mat);
                phys_damage_body_voxel(g, b, i,
                                       base_stress * (1.0f - dd / radius_m), tm,
                                       v3_norm(v3_sub(wp, center)));
            }
        }
    }
}

void phys_fire_projectile(Game *g, Vec3 pos, Vec3 dir, float speed,
                          float energy_kj) {
    PhysWorld *pw = g->phys;
    if (pw->nprojs == pw->capprojs) {
        pw->capprojs = pw->capprojs ? pw->capprojs * 2 : 32;
        pw->projs = realloc(pw->projs, (size_t)pw->capprojs * sizeof(Projectile));
    }
    Projectile *p = &pw->projs[pw->nprojs++];
    p->pos = pos;
    p->vel = v3_scale(v3_norm(dir), speed);
    p->energy_kj = energy_kj;
    p->alive = 1;
    p->steps = 0;
}

/* ------------------------------------------------------------------ */
/* Collision                                                           */
typedef struct {
    int voxel;
    Vec3 point;
    Vec3 normal;
    float vn0; /* approach speed before solving (for damage) */
    float acc_n; /* accumulated normal impulse (clamped PGS) */
    Vec3 acc_t;  /* accumulated friction impulse */
    int cx, cy, cz;
} Contact;

#define MAX_CONTACTS 2048

static void collide_body_world(Game *g, Body *b, float dt, int *damage_budget) {
    (void)dt;
    int stride = b->nvox > 3000 ? (b->nvox + 2999) / 3000 : 1;
    Quat inv = quat_conj(b->rot);
    Contact *list = malloc((size_t)MAX_CONTACTS * sizeof(Contact));
    int nc = 0;
    Vec3 corr = { 0, 0, 0 };
    /* pass 1: gather contacts */
    for (int i = 0; i < b->nvox; i += stride) {
        Vec3 wp = body_voxel_world_pos(b, i);
        int x0 = coord_of_pos(wp.x - 0.25f), x1 = coord_of_pos(wp.x + 0.2499f);
        int y0 = coord_of_pos(wp.y - 0.25f), y1 = coord_of_pos(wp.y + 0.2499f);
        int z0 = coord_of_pos(wp.z - 0.25f), z1 = coord_of_pos(wp.z + 0.2499f);
        for (int cx = x0; cx <= x1; cx++)
        for (int cy = y0; cy <= y1; cy++)
        for (int cz = z0; cz <= z1; cz++) {
            Voxel wv = world_get(g->world, cx, cy, cz);
            if (wv.mat == 0) continue;
            float mnx = cx * VOXEL_SIZE, mny = cy * VOXEL_SIZE,
                  mnz = cz * VOXEL_SIZE;
            float ox = fminf(wp.x + 0.25f, mnx + VOXEL_SIZE) -
                       fmaxf(wp.x - 0.25f, mnx);
            float oy = fminf(wp.y + 0.25f, mny + VOXEL_SIZE) -
                       fmaxf(wp.y - 0.25f, mny);
            float oz = fminf(wp.z + 0.25f, mnz + VOXEL_SIZE) -
                       fmaxf(wp.z - 0.25f, mnz);
            if (ox <= 0 || oy <= 0 || oz <= 0) continue;
            Vec3 n;
            float depth;
            /* Normal selection: a voxel whose centre is above a cell's
             * top face is LANDING on it, even if the smallest overlap
             * axis is horizontal — otherwise the ground cells beside a
             * resting wheel act as walls and brake the vehicle (and
             * inject phantom torques into landed bodies). Side normals
             * apply only when the centre is vertically inside the
             * cell's span, which is where real walls live. */
            if (wp.y >= mny + VOXEL_SIZE) {
                n = v3(0, 1, 0); depth = oy;
            } else if (wp.y <= mny) {
                n = v3(0, -1, 0); depth = oy;
            } else if (ox < oy && ox < oz) {
                n = v3(wp.x > mnx + 0.25f ? 1.0f : -1.0f, 0, 0); depth = ox;
            } else if (oy < oz) {
                n = v3(0, wp.y > mny + 0.25f ? 1.0f : -1.0f, 0); depth = oy;
            } else {
                n = v3(0, 0, wp.z > mnz + 0.25f ? 1.0f : -1.0f); depth = oz;
            }
            b->touch[i] = 1;
            g->phys->contact_count++;
            corr = v3_add(corr, v3_scale(n, depth));
            if (nc < MAX_CONTACTS) {
                Contact *c = &list[nc++];
                c->voxel = i;
                c->point = wp;
                c->normal = n;
                c->vn0 = v3_dot(body_point_velocity(b, wp), n);
                c->acc_n = 0;
                c->acc_t = v3(0, 0, 0);
                c->cx = cx; c->cy = cy; c->cz = cz;
            }
        }
    }
    /* damage from the pre-solve approach speeds */
    for (int k = 0; k < nc; k++) {
        Contact *c = &list[k];
        if (c->vn0 < -1.2f && *damage_budget > 0) {
            (*damage_budget)--;
            const Material *bm = matdb_get(&g->mats, b->vox[c->voxel].mat);
            Voxel wv = world_get(g->world, c->cx, c->cy, c->cz);
            if (wv.mat == 0) continue;
            const Material *wm = matdb_get(&g->mats, wv.mat);
            phys_damage_body_voxel(g, b, c->voxel,
                                   impact_stress_mpa(wm->density, c->vn0),
                                   wm, c->normal);
            phys_damage_world_voxel(g, c->cx, c->cy, c->cz,
                                    impact_stress_mpa(bm->density, c->vn0),
                                    bm, v3_neg(c->normal));
        }
    }
    /* pass 2: sequential impulses with accumulated clamping
     * (Box2D-lite style). Each contact's total normal impulse is
     * clamped to [0, the impulse that would cancel its own approach
     * speed alone], and friction to mu * accumulated normal. Solving
     * with clamps redistributes load across contacts over the
     * iterations instead of letting the first contact fire one huge
     * corner impulse — which is what used to spin landed bodies. */
    for (int iter = 0; iter < 6; iter++) {
        for (int k = 0; k < nc; k++) {
            Contact *c = &list[k];
            Vec3 wp = c->point;
            Vec3 n = c->normal;
            Vec3 rl = quat_rotate(inv, v3_sub(wp, b->pos));
            Vec3 nl = quat_rotate(inv, n);
            Vec3 t = v3_cross(rl, nl);
            t = v3(t.x * b->inv_inertia.x, t.y * b->inv_inertia.y,
                   t.z * b->inv_inertia.z);
            t = v3_cross(t, rl);
            float kn = 1.0f / b->mass + v3_dot(t, nl);
            if (kn < 1e-9f) kn = 1e-9f;
            /* normal impulse with restitution as a target velocity */
            const Material *bm = matdb_get(&g->mats, b->vox[c->voxel].mat);
            Voxel wv = world_get(g->world, c->cx, c->cy, c->cz);
            const Material *wm = matdb_get(&g->mats, wv.mat);
            float e = 0.0f;
            if (c->vn0 < -1.5f) {
                float eb = material_restitution(bm),
                      ew = material_restitution(wm);
                e = eb > ew ? eb : ew;
            }
            float vn_target = -e * c->vn0;
            Vec3 vp = body_point_velocity(b, wp);
            float vn = v3_dot(vp, n);
            float dl = (vn_target - vn) / kn;
            float max_l = fabsf(c->vn0) / kn;
            if (max_l < 1e-6f) max_l = 1e-6f;
            float new_acc = c->acc_n + dl;
            if (new_acc < 0) new_acc = 0;
            if (new_acc > max_l) new_acc = max_l;
            dl = new_acc - c->acc_n;
            c->acc_n = new_acc;
            if (dl != 0) body_apply_impulse_at(b, v3_scale(n, dl), wp);
            /* friction — wheel voxels roll: their patch is managed by
             * the wheel component, so generic friction skips them */
            Component *wc = body_component_at(b, c->voxel);
            if (wc && wc->type == COMP_WHEEL) continue;
            vp = body_point_velocity(b, wp);
            Vec3 vt = v3_sub(vp, v3_scale(n, v3_dot(vp, n)));
            if (v3_len(vt) < 1e-7f) continue;
            /* tangential effective mass along vt (scalar approx via
             * the same lever formula applied to the direction) */
            Vec3 td = v3_scale(vt, 1.0f / v3_len(vt));
            Vec3 tl2 = quat_rotate(inv, td);
            Vec3 tt = v3_cross(rl, tl2);
            tt = v3(tt.x * b->inv_inertia.x, tt.y * b->inv_inertia.y,
                    tt.z * b->inv_inertia.z);
            tt = v3_cross(tt, rl);
            float kt = 1.0f / b->mass + v3_dot(tt, tl2);
            if (kt < 1e-9f) kt = 1e-9f;
            Vec3 dlt = v3_scale(vt, -1.0f / kt);
            Vec3 new_t = v3_add(c->acc_t, dlt);
            float mu = 0.5f * (bm->friction + wm->friction);
            float maxf = mu * c->acc_n;
            float tl_len = v3_len(new_t);
            if (tl_len > maxf && tl_len > 1e-9f)
                new_t = v3_scale(new_t, maxf / tl_len);
            Vec3 apply = v3_sub(new_t, c->acc_t);
            c->acc_t = new_t;
            if (v3_len(apply) > 0) body_apply_impulse_at(b, apply, wp);
        }
    }
    free(list);
    if (nc > 0) {
        Vec3 push = v3_scale(corr, 0.5f / nc);
        float pl = v3_len(push);
        if (pl > 0.25f) push = v3_scale(push, 0.25f / pl);
        b->pos = v3_add(b->pos, push);
        if (v3_len(b->vel) < 0.09f && v3_len(b->angvel) < 0.09f) {
            b->sleep_timer += 1.0f / 60.0f;
            if (b->sleep_timer > 0.75f) {
                b->sleeping = 1;
                b->vel = v3(0, 0, 0);
                b->angvel = v3(0, 0, 0);
            }
        } else {
            b->sleep_timer = 0;
        }
    }
}

static void body_world_aabb(const Body *b, Vec3 *mn, Vec3 *mx) {
    Vec3 c[8];
    for (int i = 0; i < 8; i++) {
        Vec3 lc = v3((i & 1) ? b->aabb_max.x : b->aabb_min.x,
                     (i & 2) ? b->aabb_max.y : b->aabb_min.y,
                     (i & 4) ? b->aabb_max.z : b->aabb_min.z);
        c[i] = body_local_to_world(b, lc);
    }
    *mn = c[0]; *mx = c[0];
    for (int i = 1; i < 8; i++) {
        if (c[i].x < mn->x) mn->x = c[i].x;
        if (c[i].y < mn->y) mn->y = c[i].y;
        if (c[i].z < mn->z) mn->z = c[i].z;
        if (c[i].x > mx->x) mx->x = c[i].x;
        if (c[i].y > mx->y) mx->y = c[i].y;
        if (c[i].z > mx->z) mx->z = c[i].z;
    }
}

static void collide_body_body(Game *g, Body *a, Body *b, int *damage_budget) {
    Vec3 amn, amx, bmn, bmx;
    body_world_aabb(a, &amn, &amx);
    body_world_aabb(b, &bmn, &bmx);
    if (amx.x < bmn.x || bmx.x < amn.x || amx.y < bmn.y || bmx.y < amn.y ||
        amx.z < bmn.z || bmx.z < amn.z)
        return;
    int stride = a->nvox > 1500 ? (a->nvox + 1499) / 1500 : 1;
    for (int i = 0; i < a->nvox; i += stride) {
        Vec3 wp = body_voxel_world_pos(a, i);
        Vec3 lp = body_world_to_local(b, wp);
        /* every voxel of b that a's AABB overlaps in b's local frame */
        int x0 = coord_of_pos(lp.x - 0.25f), x1 = coord_of_pos(lp.x + 0.2499f);
        int y0 = coord_of_pos(lp.y - 0.25f), y1 = coord_of_pos(lp.y + 0.2499f);
        int z0 = coord_of_pos(lp.z - 0.25f), z1 = coord_of_pos(lp.z + 0.2499f);
        for (int vx = x0; vx <= x1; vx++)
        for (int vy = y0; vy <= y1; vy++)
        for (int vz = z0; vz <= z1; vz++) {
        int j = body_voxel_index(b, vx, vy, vz);
        if (j < 0) continue;
        /* penetration in b's local frame */
        Vec3 lc = v3(voxel_center_coord(vx), voxel_center_coord(vy),
                     voxel_center_coord(vz));
        Vec3 d = v3_sub(lp, lc);
        Vec3 nl = v3(0, 0, 0);
        float depth;
        float ax = 0.5f - fabsf(d.x), ay = 0.5f - fabsf(d.y), az = 0.5f - fabsf(d.z);
        if (ax <= 0 || ay <= 0 || az <= 0) continue;
        /* same landing rule as body-vs-world, in b's local frame:
         * centre above the cell's top face means a support contact */
        if (lp.y >= lc.y + 0.25f) { nl = v3(0, 1, 0); depth = ay; }
        else if (lp.y <= lc.y - 0.25f) { nl = v3(0, -1, 0); depth = ay; }
        else if (ax < ay && ax < az) { nl = v3(d.x >= 0 ? 1.0f : -1.0f, 0, 0); depth = ax; }
        else if (ay < az) { nl = v3(0, d.y >= 0 ? 1.0f : -1.0f, 0); depth = ay; }
        else { nl = v3(0, 0, d.z >= 0 ? 1.0f : -1.0f); depth = az; }
        Vec3 n = quat_rotate(b->rot, nl);
        a->touch[i] = 1;
        Vec3 vpa = body_point_velocity(a, wp);
        Vec3 vpb = b->sleeping ? v3(0, 0, 0) : body_point_velocity(b, wp);
        float vn = v3_dot(v3_sub(vpa, vpb), n);
        if (vn < 0) {
            float ima = 1.0f / a->mass;
            float imb = b->sleeping ? 0.0f : 1.0f / b->mass;
            float jimp = -(1.0f + 0.1f) * vn / (ima + imb + 1e-9f);
            body_apply_impulse_at(a, v3_scale(n, jimp), wp);
            if (b->sleeping) {
                if (jimp > b->mass * 0.6f) body_wake(b);
            }
            if (!b->sleeping)
                body_apply_impulse_at(b, v3_scale(n, -jimp), wp);
            if (vn < -1.2f && *damage_budget > 0) {
                (*damage_budget)--;
                const Material *am = matdb_get(&g->mats, a->vox[i].mat);
                const Material *bm2 = matdb_get(&g->mats, b->vox[j].mat);
                phys_damage_body_voxel(g, a, i, impact_stress_mpa(bm2->density, vn), bm2, n);
                phys_damage_body_voxel(g, b, j, impact_stress_mpa(am->density, vn), am, v3_neg(n));
            }
        }
        a->pos = v3_add(a->pos, v3_scale(n, depth * 0.3f));
        }
    }
}

/* ------------------------------------------------------------------ */
/* Fracture and sever                                                  */
static void process_body_fracture(Game *g, Body *b) {
    b->fracture_pending = 0;
    /* Record component anchor coordinates first: voxel indices are
     * about to be remapped by compaction and splitting. */
    int saved_ncomp = b->ncomp;
    Component *saved_comps = NULL;
    VoxelCoord *saved_coords = NULL;
    if (saved_ncomp > 0) {
        saved_comps = malloc((size_t)saved_ncomp * sizeof(Component));
        saved_coords = malloc((size_t)saved_ncomp * sizeof(VoxelCoord));
        for (int i = 0; i < saved_ncomp; i++) {
            saved_comps[i] = b->comps[i];
            BodyVoxel *bv = &b->vox[b->comps[i].voxel];
            saved_coords[i] = (VoxelCoord){ bv->x, bv->y, bv->z };
        }
    }
    b->ncomp = 0;
    /* remove destroyed voxels */
    int w = 0;
    for (int i = 0; i < b->nvox; i++) {
        if (b->vox[i].damage >= 255) {
            Vec3 wp = body_voxel_world_pos(b, i);
            const Material *m = matdb_get(&g->mats, b->vox[i].mat);
            phys_spawn_debris(g, wp, m, 2, b->vel, 0);
            continue;
        }
        if (w != i) b->vox[w] = b->vox[i];
        w++;
    }
    b->nvox = w;
    if (b->nvox == 0) {
        free(saved_comps);
        free(saved_coords);
        body_destroy(g, b);
        return;
    }
    body_compute_occ(b);
    /* connectivity: BFS over remaining voxels */
    uint8_t *vis = calloc((size_t)b->nvox, 1);
    int *stack = malloc((size_t)b->nvox * sizeof(int));
    int *comp_id = malloc((size_t)b->nvox * sizeof(int));
    for (int i = 0; i < b->nvox; i++) comp_id[i] = -1;
    static const int D[6][3] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };
    int ncomp_groups = 0;
    int largest = 0, largest_size = 0;
    for (int s = 0; s < b->nvox; s++) {
        if (vis[s]) continue;
        int sp = 0, size = 0;
        stack[sp++] = s; vis[s] = 1;
        while (sp > 0) {
            int cur = stack[--sp];
            comp_id[cur] = ncomp_groups;
            size++;
            for (int d = 0; d < 6; d++) {
                int nb = body_voxel_index(b, b->vox[cur].x + D[d][0],
                                          b->vox[cur].y + D[d][1],
                                          b->vox[cur].z + D[d][2]);
                if (nb >= 0 && !vis[nb]) { vis[nb] = 1; stack[sp++] = nb; }
            }
        }
        if (size > largest_size) { largest_size = size; largest = ncomp_groups; }
        ncomp_groups++;
    }
    free(vis);
    free(stack);
    Body *spawned[32];
    int nspawned = 0;
    if (ncomp_groups > 1) {
        /* split: largest group stays; others become new bodies */
        diag_event("Body %u fractured into %d pieces", b->id, ncomp_groups);
        for (int grp = 0; grp < ncomp_groups; grp++) {
            if (grp == largest) continue;
            int cnt = 0;
            for (int i = 0; i < b->nvox; i++) if (comp_id[i] == grp) cnt++;
            if (cnt == 0) continue;
            BodyVoxel *sub = malloc((size_t)cnt * sizeof(BodyVoxel));
            int k = 0;
            for (int i = 0; i < b->nvox; i++)
                if (comp_id[i] == grp) sub[k++] = b->vox[i];
            Body *nb = body_alloc(g, sub, cnt, b->rot, b->pos);
            free(sub);
            /* place the new body's COM correctly in the shared frame */
            Vec3 shift = quat_rotate(b->rot, v3_sub(nb->com_local, b->com_local));
            nb->pos = v3_add(b->pos, shift);
            nb->vel = v3_add(b->vel, v3_cross(b->angvel, shift));
            nb->angvel = b->angvel;
            body_wake(nb);
            if (nspawned < 32) spawned[nspawned++] = nb;
        }
        /* keep only the largest group in b */
        int kw = 0;
        for (int i = 0; i < b->nvox; i++)
            if (comp_id[i] == largest) b->vox[kw++] = b->vox[i];
        b->nvox = kw;
        body_wake(b);
    }
    free(comp_id);
    body_rebuild(g, b);
    /* reattach saved components to whichever body now holds their voxel */
    for (int i = 0; i < saved_ncomp; i++) {
        VoxelCoord c = saved_coords[i];
        Body *host = NULL;
        int idx = body_voxel_index(b, c.x, c.y, c.z);
        if (idx >= 0) host = b;
        for (int s = 0; s < nspawned && !host; s++) {
            idx = body_voxel_index(spawned[s], c.x, c.y, c.z);
            if (idx >= 0) host = spawned[s];
        }
        if (!host) continue; /* its voxel was destroyed */
        Component *nc = body_add_component(g, host, idx, saved_comps[i].type,
                                           saved_comps[i].facing,
                                           saved_comps[i].param,
                                           saved_comps[i].param2);
        nc->condition = saved_comps[i].condition;
        nc->temperature = saved_comps[i].temperature;
        nc->state = saved_comps[i].state;
    }
    free(saved_comps);
    free(saved_coords);
}

/* Player-invoked assembly (Assemble mode, prompt section 13): take the
 * connected world component containing the seed voxel and turn it into
 * a rigid body. Same conversion the sever system performs when a
 * structure loses its anchor, but unconditional. Returns the body, or
 * NULL when the seed is empty, bedrock-anchored bedrock itself, or the
 * component is unreasonably large. */
Body *phys_take_component(Game *g, int sx, int sy, int sz) {
    if (!world_solid(g->world, sx, sy, sz)) return NULL;
    Voxel seedv = world_get(g->world, sx, sy, sz);
    if (seedv.mat == g->refs.bedrock) return NULL; /* bedrock stays put */
    const int CAP = 40000;
    VoxelCoord *buf = malloc((size_t)CAP * sizeof(VoxelCoord));
    int touches = 0;
    int n = world_flood_component(g->world, sx, sy, sz, buf, CAP, &touches);
    if (n <= 0 || n > CAP) { free(buf); return NULL; }
    BodyVoxel *bv = malloc((size_t)n * sizeof(BodyVoxel));
    for (int i = 0; i < n; i++) {
        Voxel v = world_get(g->world, buf[i].x, buf[i].y, buf[i].z);
        bv[i].x = (int16_t)buf[i].x;
        bv[i].y = (int16_t)buf[i].y;
        bv[i].z = (int16_t)buf[i].z;
        bv[i].mat = v.mat;
        bv[i].damage = v.damage;
        bv[i].flags = v.flags;
        bv[i].temp = temps_get(g->temps, buf[i].x, buf[i].y, buf[i].z);
    }
    for (int i = 0; i < n; i++) {
        world_set_mat(g->world, buf[i].x, buf[i].y, buf[i].z, 0);
        temps_erase(g->temps, buf[i].x, buf[i].y, buf[i].z);
    }
    Body *nb = body_create(g, bv, n);
    free(bv);
    free(buf);
    if (nb) diag_event("Assembly formed: %d voxels, %.0f kg", n, nb->mass);
    return nb;
}

static void process_sever(Game *g, VoxelCoord seed) {
    static const int D[6][3] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };
    for (int d = 0; d < 6; d++) {
        int sx = seed.x + D[d][0], sy = seed.y + D[d][1], sz = seed.z + D[d][2];
        if (!world_solid(g->world, sx, sy, sz)) continue;
        const int CAP = 40000;
        VoxelCoord *buf = malloc((size_t)CAP * sizeof(VoxelCoord));
        int touches = 0;
        int n = world_flood_component(g->world, sx, sy, sz, buf, CAP, &touches);
        if (n > 0 && n <= CAP && !touches) {
            /* severed: convert to a falling body */
            BodyVoxel *bv = malloc((size_t)n * sizeof(BodyVoxel));
            for (int i = 0; i < n; i++) {
                Voxel v = world_get(g->world, buf[i].x, buf[i].y, buf[i].z);
                bv[i].x = (int16_t)buf[i].x;
                bv[i].y = (int16_t)buf[i].y;
                bv[i].z = (int16_t)buf[i].z;
                bv[i].mat = v.mat;
                bv[i].damage = v.damage;
                bv[i].flags = v.flags;
                bv[i].temp = temps_get(g->temps, buf[i].x, buf[i].y, buf[i].z);
            }
            for (int i = 0; i < n; i++) {
                world_set_mat(g->world, buf[i].x, buf[i].y, buf[i].z, 0);
                temps_erase(g->temps, buf[i].x, buf[i].y, buf[i].z);
            }
            Body *nb = body_create(g, bv, n);
            free(bv);
            diag_event("Severed structure became a body (%d voxels)", n);
            (void)nb;
            free(buf);
            return; /* one conversion per queue entry */
        }
        free(buf);
    }
}

/* ------------------------------------------------------------------ */
static void step_projectiles(Game *g, float dt) {
    PhysWorld *pw = g->phys;
    for (int i = 0; i < pw->nprojs; i++) {
        Projectile *p = &pw->projs[i];
        if (!p->alive) continue;
        p->steps++;
        if (p->steps > 900) { p->alive = 0; continue; }
        p->vel.y -= pw->gravity * 0.3f * dt;
        Vec3 prev = p->pos;
        p->pos = v3_add(p->pos, v3_scale(p->vel, dt));
        /* world hit via raycast along the segment */
        Vec3 seg = v3_sub(p->pos, prev);
        float seglen = v3_len(seg);
        int hx, hy, hz, nx, ny, nz;
        float dist;
        if (seglen > 1e-6f &&
            world_raycast(g->world, prev, seg, seglen, &hx, &hy, &hz,
                          &nx, &ny, &nz, &dist)) {
            Voxel v = world_get(g->world, hx, hy, hz);
            const Material *tm = matdb_get(&g->mats, v.mat);
            float stress = p->energy_kj * 60.0f;
            phys_damage_world_voxel(g, hx, hy, hz, stress, tm,
                                    v3_norm(p->vel));
            phys_radial_impulse(g, p->pos, p->energy_kj * 0.35f, 1.1f);
            phys_spawn_debris(g, p->pos, tm, 4, v3_scale(p->vel, -0.1f), 2);
            p->alive = 0;
            continue;
        }
        /* body hit: point sampling against body AABBs + occupancy */
        for (int bi = 0; bi < pw->nbodies; bi++) {
            Body *b = pw->bodies[bi];
            Vec3 lp = body_world_to_local(b, p->pos);
            if (lp.x < b->aabb_min.x - 0.3f || lp.x > b->aabb_max.x + 0.3f ||
                lp.y < b->aabb_min.y - 0.3f || lp.y > b->aabb_max.y + 0.3f ||
                lp.z < b->aabb_min.z - 0.3f || lp.z > b->aabb_max.z + 0.3f)
                continue;
            int vx = coord_of_pos(lp.x), vy = coord_of_pos(lp.y), vz = coord_of_pos(lp.z);
            int idx = body_voxel_index(b, vx, vy, vz);
            if (idx >= 0) {
                const Material *tm = matdb_get(&g->mats, b->vox[idx].mat);
                phys_damage_body_voxel(g, b, idx, p->energy_kj * 60.0f, tm,
                                       v3_norm(p->vel));
                phys_radial_impulse(g, p->pos, p->energy_kj * 0.3f, 1.0f);
                p->alive = 0;
                break;
            }
        }
    }
    /* compact */
    int w = 0;
    for (int i = 0; i < pw->nprojs; i++)
        if (pw->projs[i].alive) pw->projs[w++] = pw->projs[i];
    pw->nprojs = w;
}

static void step_particles(Game *g, float dt) {
    PhysWorld *pw = g->phys;
    for (int i = 0; i < pw->nparts; i++) {
        Particle *p = &pw->parts[i];
        if (p->life <= 0) continue;
        p->life -= dt;
        if (p->kind == 1) { /* smoke rises */
            p->vel.y += 1.2f * dt;
            p->vel = v3_scale(p->vel, 1.0f - 0.8f * dt);
        } else {
            p->vel.y -= pw->gravity * dt;
        }
        p->pos = v3_add(p->pos, v3_scale(p->vel, dt));
        int cx = coord_of_pos(p->pos.x), cy = coord_of_pos(p->pos.y),
            cz = coord_of_pos(p->pos.z);
        if (world_solid(g->world, cx, cy, cz) && p->vel.y < 0) {
            p->pos.y = (cy + 1) * VOXEL_SIZE + p->size * 0.5f;
            p->vel = v3(0, 0, 0);
        }
        if (p->pos.y < 0.1f) { p->pos.y = 0.1f; p->vel = v3(0, 0, 0); }
    }
}

void phys_step(Game *g, float dt, const ControlState *ctrl) {
    PhysWorld *pw = g->phys;
    int damage_budget = MAX_DAMAGE_CALLS_PER_STEP;

    /* 1. component forces (uses last step's touch flags) */
    for (int i = 0; i < pw->nbodies; i++) {
        Body *b = pw->bodies[i];
        if (b->ncomp > 0 && !b->sleeping)
            comps_update(g, b, ctrl, dt);
        else if (b->ncomp > 0 && b->sleeping && ctrl &&
                 (ctrl->throttle != 0 || ctrl->fire))
            body_wake(b);
    }

    /* 2. integrate + collide */
    for (int i = 0; i < pw->nbodies; i++) {
        Body *b = pw->bodies[i];
        if (b->sleeping) continue;
        memset(b->touch, 0, (size_t)b->nvox);
        b->vel.y -= pw->gravity * dt;
        /* mild air drag */
        b->vel = v3_scale(b->vel, 1.0f - 0.02f * dt);
        b->angvel = v3_scale(b->angvel, 1.0f - 0.05f * dt);
        b->pos = v3_add(b->pos, v3_scale(b->vel, dt));
        b->rot = quat_integrate(b->rot, b->angvel, dt);
        collide_body_world(g, b, dt, &damage_budget);
    }
    /* body-body (awake vs any) */
    for (int i = 0; i < pw->nbodies; i++) {
        Body *a = pw->bodies[i];
        if (a->sleeping) continue;
        for (int j = 0; j < pw->nbodies; j++) {
            if (j == i) continue;
            collide_body_body(g, a, pw->bodies[j], &damage_budget);
        }
    }

    /* 3. projectiles + particles */
    step_projectiles(g, dt);
    step_particles(g, dt);

    /* 4. fracture + sever processing */
    for (int i = pw->nbodies - 1; i >= 0; i--) {
        if (i < pw->nbodies && pw->bodies[i]->fracture_pending)
            process_body_fracture(g, pw->bodies[i]);
    }
    int sever_budget = 2;
    while (pw->sever_count > 0 && sever_budget-- > 0) {
        VoxelCoord s = pw->sever_queue[--pw->sever_count];
        process_sever(g, s);
    }

    g->sim_time += dt;
    g->step_count++;
}
