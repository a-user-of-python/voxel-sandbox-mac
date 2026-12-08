#ifndef VXS_PHYSICS_H
#define VXS_PHYSICS_H

#include "core/game.h"
#include "core/vecmath.h"

/* Rigid-body voxel assemblies, collision, damage, fracture, projectiles
 * and debris — prompt sections 8, 9, 10. */

typedef struct {
    int16_t x, y, z;  /* local voxel coords */
    uint16_t mat;
    uint8_t damage;   /* 0..255 */
    uint8_t flags;    /* VX_FLAG_* */
    float temp;       /* kelvin */
} BodyVoxel;

/* Component types (see vehicles/components.h for behaviour). */
enum {
    COMP_NONE = 0,
    COMP_SEAT = 1,
    COMP_WHEEL = 2,
    COMP_MOTOR = 3,
    COMP_THRUSTER = 4,
    COMP_WING = 5,
    COMP_CONTROL = 6,   /* control surface */
    COMP_BATTERY = 7,
    COMP_LAUNCHER = 8,
    COMP_SENSOR = 9
};

typedef struct {
    int32_t voxel;     /* index into Body.vox */
    uint8_t type;
    uint8_t facing;    /* 0..5: +x,-x,+y,-y,+z,-z in body frame */
    float param;       /* type-specific: power, area, energy... */
    float param2;      /* steering flag for wheels, channel for control */
    float state;       /* runtime: heat, cooldown, measured speed... */
    float condition;   /* 1 = perfect, 0 = destroyed */
    float temperature; /* kelvin, for engines */
} Component;

typedef struct Body {
    uint32_t id;
    BodyVoxel *vox;
    int nvox, capvox;
    Component *comps;
    int ncomp, capcomp;
    uint8_t *touch;    /* per-voxel: touched world/other body last step */
    Vec3 pos;          /* centre of mass, world space */
    Quat rot;
    Vec3 vel, angvel;
    float mass;
    Vec3 com_local;    /* COM in local voxel-centre metres */
    Vec3 inv_inertia;  /* diagonal, local frame, about COM */
    Vec3 aabb_min, aabb_max; /* local voxel-centre metres */
    int sleeping;
    float sleep_timer;
    int dirty_mesh;
    int fracture_pending;
    int *occ;          /* occupancy hash: packed local coord -> index+1 */
    int occ_cap;
} Body;

typedef struct {
    Vec3 pos, vel;
    float energy_kj;
    int alive;
    int steps;
} Projectile;

typedef struct {
    Vec3 pos, vel;
    float size;
    uint8_t r, g, b;
    uint8_t kind; /* 0 debris, 1 smoke, 2 ember */
    float life, max_life;
    float spin;
} Particle;

#define PHYS_MAX_DEBRIS 4096

typedef struct PhysWorld {
    Body **bodies;
    int nbodies, capbodies;
    Projectile *projs;
    int nprojs, capprojs;
    Particle *parts;
    int nparts, capparts;
    int part_head;
    uint32_t next_body_id;
    float gravity; /* m/s^2, downward */
    long contact_count;
    long damage_events;
    /* world voxels removed since last check; sever checks are queued */
    VoxelCoord sever_queue[256];
    int sever_count;
} PhysWorld;

Body *phys_take_component(Game *g, int sx, int sy, int sz);
PhysWorld *phys_create(void);
void phys_destroy(PhysWorld *pw);

/* Create a body from voxels (takes ownership of the array copy semantics:
 * the array is copied). Computes mass/COM/inertia/occupancy. */
Body *body_create(Game *g, const BodyVoxel *vox, int nvox);
void body_destroy(Game *g, Body *b);
void body_rebuild(Game *g, Body *b); /* after structural edits */
int body_voxel_index(const Body *b, int x, int y, int z); /* -1 none */
Vec3 body_voxel_world_pos(const Body *b, int idx);
Vec3 body_local_to_world(const Body *b, Vec3 local_m);
Vec3 body_world_to_local(const Body *b, Vec3 world_m);
Vec3 body_point_velocity(const Body *b, Vec3 world_point);
void body_apply_impulse_at(Body *b, Vec3 impulse, Vec3 world_point);
void body_wake(Body *b);
Component *body_add_component(Game *g, Body *b, int voxel_idx, int type,
                              int facing, float param, float param2);
Component *body_component_at(Body *b, int voxel_idx);

/* Damage model: returns damage points (0..255 scale) that an impact of
 * the given stress (MPa) deals to target, given the striking material.
 * Material traits (brittleness/ductility/compression) are applied. */
float impact_damage_points(const Material *target, const Material *source,
                           float stress_mpa);
float impact_stress_mpa(float rho_source, float vn_ms);
float material_restitution(const Material *m);

/* Apply damage energy to one world voxel / body voxel. Handles
 * destruction, debris, energy release and fracture queueing. */
void phys_damage_world_voxel(Game *g, int x, int y, int z, float stress_mpa,
                             const Material *source, Vec3 dir);
void phys_damage_body_voxel(Game *g, Body *b, int idx, float stress_mpa,
                            const Material *source, Vec3 dir);
void phys_spawn_debris(Game *g, Vec3 pos, const Material *m, int count,
                       Vec3 base_vel, int kind);
void phys_radial_impulse(Game *g, Vec3 center, float energy_kj, float radius_m);
void phys_fire_projectile(Game *g, Vec3 pos, Vec3 dir, float speed,
                          float energy_kj);

/* One fixed physics step. ctrl may be NULL (no machine input). */
struct ControlState;
void phys_step(Game *g, float dt, const struct ControlState *ctrl);

#endif
