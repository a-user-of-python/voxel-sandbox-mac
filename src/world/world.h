#ifndef VXS_WORLD_H
#define VXS_WORLD_H

#include <stdint.h>
#include "core/vecmath.h"

/* Chunked static voxel world (prompt sections 3, 9, 14).
 * Voxel size 0.5 m. Voxel coordinates are integers; the world-space
 * centre of voxel (x,y,z) is ((x+0.5)*VS, (y+0.5)*VS, (z+0.5)*VS).
 * y=0 is bedrock; the flat test world's surface top voxel is y=14. */

#define VOXEL_SIZE 0.5f
#define CHUNK_N 16
#define CHUNK_VOL (CHUNK_N * CHUNK_N * CHUNK_N)
#define GROUND_TOP_Y 14

#define VX_FLAG_BURNING 0x01

typedef struct {
    uint16_t mat;   /* material id, 0 = air */
    uint8_t damage; /* 0 = pristine, 255 = destroyed */
    uint8_t flags;  /* VX_FLAG_* */
} Voxel;

typedef struct Chunk {
    int cx, cy, cz;
    Voxel v[CHUNK_VOL];
    int solid_count;
    int fluid_count; /* liquid/gas/powder voxels (for the sim's live list) */
    unsigned dirty;  /* mesh rebuild counter flag for the renderer */
    struct Chunk *next;
} Chunk;

typedef struct World {
    Chunk **buckets;
    int nbuckets;
    int chunk_count;
    long solid_voxels;
} World;

static inline int chunk_index(int lx, int ly, int lz) {
    return (ly * CHUNK_N + lz) * CHUNK_N + lx;
}
static inline float voxel_center_coord(int c) { return (c + 0.5f) * VOXEL_SIZE; }
static inline int coord_of_pos(float p) { return (int)floorf(p / VOXEL_SIZE); }

extern int (*vxs_mat_state_fn)(int mat);

World *world_create(void);
void world_destroy(World *w);
Chunk *world_chunk(World *w, int cx, int cy, int cz, int create);
Voxel world_get(const World *w, int x, int y, int z);
int world_mat(const World *w, int x, int y, int z);
void world_set(World *w, int x, int y, int z, Voxel v);
void world_set_mat(World *w, int x, int y, int z, int mat);
int world_solid(const World *w, int x, int y, int z);

/* Flat, undamaged test world (prompt section 3). refs: bedrock/stone/soil
 * material ids. Extent: x,z in [-64, 64) voxels. */
void world_generate_flat(World *w, int bedrock, int stone, int soil);

/* DDA raycast in world space. On hit returns 1 and fills the hit voxel,
 * the face normal (voxel units) and the distance travelled. */
int world_raycast(const World *w, Vec3 origin, Vec3 dir, float max_dist,
                  int *hx, int *hy, int *hz, int *nx, int *ny, int *nz,
                  float *dist);

/* Flood-fill the face-connected solid component containing the seed.
 * Fills up to cap coordinates; returns the total found (may exceed cap).
 * Sets *touches_bedrock if any voxel in the component has y == 0. */
typedef struct { int x, y, z; } VoxelCoord;
int world_flood_component(const World *w, int sx, int sy, int sz,
                          VoxelCoord *out, int cap, int *touches_bedrock);

void world_foreach_chunk(World *w, void (*fn)(Chunk *, void *), void *ud);

#endif
