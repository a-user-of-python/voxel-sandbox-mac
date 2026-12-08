#include "world/world.h"

#include <stdlib.h>
#include <string.h>

static unsigned hash_chunk(int cx, int cy, int cz) {
    unsigned h = (unsigned)(cx * 73856093) ^ (unsigned)(cy * 19349663) ^
                 (unsigned)(cz * 83492791);
    return h;
}

World *world_create(void) {
    World *w = calloc(1, sizeof(World));
    w->nbuckets = 1024;
    w->buckets = calloc((size_t)w->nbuckets, sizeof(Chunk *));
    return w;
}

void world_destroy(World *w) {
    if (!w) return;
    for (int i = 0; i < w->nbuckets; i++) {
        Chunk *c = w->buckets[i];
        while (c) { Chunk *n = c->next; free(c); c = n; }
    }
    free(w->buckets);
    free(w);
}

Chunk *world_chunk(World *w, int cx, int cy, int cz, int create) {
    unsigned h = hash_chunk(cx, cy, cz) & (unsigned)(w->nbuckets - 1);
    Chunk *c = w->buckets[h];
    while (c) {
        if (c->cx == cx && c->cy == cy && c->cz == cz) return c;
        c = c->next;
    }
    if (!create) return NULL;
    c = calloc(1, sizeof(Chunk));
    c->cx = cx; c->cy = cy; c->cz = cz;
    c->dirty = 1;
    c->next = w->buckets[h];
    w->buckets[h] = c;
    w->chunk_count++;
    return c;
}

static void chunk_coords(int x, int y, int z, int *cx, int *cy, int *cz,
                         int *lx, int *ly, int *lz) {
    *cx = (x >= 0) ? x / CHUNK_N : -((-x + CHUNK_N - 1) / CHUNK_N);
    *cy = (y >= 0) ? y / CHUNK_N : -((-y + CHUNK_N - 1) / CHUNK_N);
    *cz = (z >= 0) ? z / CHUNK_N : -((-z + CHUNK_N - 1) / CHUNK_N);
    *lx = x - *cx * CHUNK_N;
    *ly = y - *cy * CHUNK_N;
    *lz = z - *cz * CHUNK_N;
}

Voxel world_get(const World *w, int x, int y, int z) {
    Voxel air = { 0, 0, 0 };
    int cx, cy, cz, lx, ly, lz;
    chunk_coords(x, y, z, &cx, &cy, &cz, &lx, &ly, &lz);
    /* world_chunk takes World*; the hash lookup itself is read-only */
    Chunk *c = world_chunk((World *)w, cx, cy, cz, 0);
    if (!c) return air;
    return c->v[chunk_index(lx, ly, lz)];
}

int world_mat(const World *w, int x, int y, int z) {
    return world_get(w, x, y, z).mat;
}

int world_solid(const World *w, int x, int y, int z) {
    return world_mat(w, x, y, z) != 0;
}

/* Set by game init: returns the MatState of a material id, so the world
 * can maintain per-chunk fluid counts without depending on materials. */
int (*vxs_mat_state_fn)(int mat) = 0;

static int is_fluid(int mat) {
    if (mat == 0 || !vxs_mat_state_fn) return 0;
    int s = vxs_mat_state_fn(mat);
    return s == 1 || s == 2 || s == 3; /* liquid, gas, powder */
}

void world_set(World *w, int x, int y, int z, Voxel v) {
    int cx, cy, cz, lx, ly, lz;
    chunk_coords(x, y, z, &cx, &cy, &cz, &lx, &ly, &lz);
    Chunk *c = world_chunk(w, cx, cy, cz, v.mat != 0);
    if (!c) return;
    int idx = chunk_index(lx, ly, lz);
    Voxel old = c->v[idx];
    if (old.mat == v.mat && old.damage == v.damage && old.flags == v.flags) return;
    if (old.mat != 0) w->solid_voxels--;
    if (v.mat != 0) w->solid_voxels++;
    if ((old.mat != 0) != (v.mat != 0)) {
        c->solid_count += (v.mat != 0) ? 1 : -1;
    }
    c->fluid_count += (is_fluid(v.mat) ? 1 : 0) - (is_fluid(old.mat) ? 1 : 0);
    c->v[idx] = v;
    c->dirty = 1;
    /* mark face-neighbour chunks dirty too (their border faces change) */
    if (lx == 0) { Chunk *n = world_chunk(w, cx - 1, cy, cz, 0); if (n) n->dirty = 1; }
    if (lx == CHUNK_N - 1) { Chunk *n = world_chunk(w, cx + 1, cy, cz, 0); if (n) n->dirty = 1; }
    if (ly == 0) { Chunk *n = world_chunk(w, cx, cy - 1, cz, 0); if (n) n->dirty = 1; }
    if (ly == CHUNK_N - 1) { Chunk *n = world_chunk(w, cx, cy + 1, cz, 0); if (n) n->dirty = 1; }
    if (lz == 0) { Chunk *n = world_chunk(w, cx, cy, cz - 1, 0); if (n) n->dirty = 1; }
    if (lz == CHUNK_N - 1) { Chunk *n = world_chunk(w, cx, cy, cz + 1, 0); if (n) n->dirty = 1; }
}

void world_set_mat(World *w, int x, int y, int z, int mat) {
    Voxel v = world_get(w, x, y, z);
    v.mat = (uint16_t)mat;
    if (mat == 0) { v.damage = 0; v.flags = 0; }
    world_set(w, x, y, z, v);
}

void world_generate_flat(World *w, int bedrock, int stone, int soil) {
    for (int x = -64; x < 64; x++) {
        for (int z = -64; z < 64; z++) {
            for (int y = 0; y <= GROUND_TOP_Y; y++) {
                int m = (y == 0) ? bedrock : (y <= 10 ? stone : soil);
                Voxel v = { (uint16_t)m, 0, 0 };
                world_set(w, x, y, z, v);
            }
        }
    }
}

int world_raycast(const World *w, Vec3 origin, Vec3 dir, float max_dist,
                  int *hx, int *hy, int *hz, int *nx, int *ny, int *nz,
                  float *dist) {
    /* Amanatides & Woo voxel traversal, in voxel units */
    Vec3 o = v3(origin.x / VOXEL_SIZE, origin.y / VOXEL_SIZE, origin.z / VOXEL_SIZE);
    Vec3 d = v3_norm(dir);
    if (v3_len(d) < 1e-9f) return 0;
    int x = (int)floorf(o.x), y = (int)floorf(o.y), z = (int)floorf(o.z);
    int stepx = d.x > 0 ? 1 : -1, stepy = d.y > 0 ? 1 : -1, stepz = d.z > 0 ? 1 : -1;
    float tdx = d.x != 0 ? fabsf(1.0f / d.x) : 1e30f;
    float tdy = d.y != 0 ? fabsf(1.0f / d.y) : 1e30f;
    float tdz = d.z != 0 ? fabsf(1.0f / d.z) : 1e30f;
    float tmx = d.x != 0 ? ((d.x > 0 ? (x + 1 - o.x) : (o.x - x)) * tdx) : 1e30f;
    float tmy = d.y != 0 ? ((d.y > 0 ? (y + 1 - o.y) : (o.y - y)) * tdy) : 1e30f;
    float tmz = d.z != 0 ? ((d.z > 0 ? (z + 1 - o.z) : (o.z - z)) * tdz) : 1e30f;
    int fnx = 0, fny = 0, fnz = 0;
    float t = 0;
    for (int i = 0; i < 4096; i++) {
        if (world_solid(w, x, y, z)) {
            *hx = x; *hy = y; *hz = z;
            *nx = fnx; *ny = fny; *nz = fnz;
            if (dist) *dist = t * VOXEL_SIZE;
            return 1;
        }
        if (tmx < tmy && tmx < tmz) {
            x += stepx; t = tmx; tmx += tdx; fnx = -stepx; fny = 0; fnz = 0;
        } else if (tmy < tmz) {
            y += stepy; t = tmy; tmy += tdy; fnx = 0; fny = -stepy; fnz = 0;
        } else {
            z += stepz; t = tmz; tmz += tdz; fnx = 0; fny = 0; fnz = -stepz;
        }
        if (t * VOXEL_SIZE > max_dist) return 0;
    }
    return 0;
}

/* --- flood fill ------------------------------------------------------- */
/* Visited set: open-addressing hash of packed coords. */
typedef struct {
    int64_t *keys;
    int cap;
    int count;
} CoordSet;

static int64_t pack_coord(int x, int y, int z) {
    /* x,z: 21 bits each (offset 2^20), y: 14 bits (offset 8192) */
    return ((int64_t)(x + 1048576) << 35) | ((int64_t)(z + 1048576) << 14) |
           (int64_t)(y + 8192);
}

static int set_contains(CoordSet *s, int64_t key) {
    unsigned h = (unsigned)(key * 0x9E3779B97F4A7C15ull >> 32) & (unsigned)(s->cap - 1);
    while (s->keys[h] != -1) {
        if (s->keys[h] == key) return 1;
        h = (h + 1) & (unsigned)(s->cap - 1);
    }
    return 0;
}

static void set_insert(CoordSet *s, int64_t key) {
    unsigned h = (unsigned)(key * 0x9E3779B97F4A7C15ull >> 32) & (unsigned)(s->cap - 1);
    while (s->keys[h] != -1) {
        if (s->keys[h] == key) return;
        h = (h + 1) & (unsigned)(s->cap - 1);
    }
    s->keys[h] = key;
    s->count++;
}

int world_flood_component(const World *w, int sx, int sy, int sz,
                          VoxelCoord *out, int cap, int *touches_bedrock) {
    if (touches_bedrock) *touches_bedrock = 0;
    if (!world_solid(w, sx, sy, sz)) return 0;
    CoordSet s;
    s.cap = 1 << 16;
    s.count = 0;
    s.keys = malloc((size_t)s.cap * sizeof(int64_t));
    for (int i = 0; i < s.cap; i++) s.keys[i] = -1;
    VoxelCoord *stack = malloc((size_t)(cap + 6) * sizeof(VoxelCoord));
    int sp = 0, found = 0;
    stack[sp++] = (VoxelCoord){ sx, sy, sz };
    set_insert(&s, pack_coord(sx, sy, sz));
    static const int D[6][3] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };
    while (sp > 0) {
        VoxelCoord c = stack[--sp];
        if (found < cap) out[found] = c;
        found++;
        if (c.y == 0 && touches_bedrock) *touches_bedrock = 1;
        if (found >= cap && sp == 0) break;
        for (int i = 0; i < 6; i++) {
            int nx = c.x + D[i][0], ny = c.y + D[i][1], nz = c.z + D[i][2];
            int64_t k = pack_coord(nx, ny, nz);
            if (set_contains(&s, k)) continue;
            if (!world_solid(w, nx, ny, nz)) continue;
            set_insert(&s, k);
            if (sp < cap + 6) stack[sp++] = (VoxelCoord){ nx, ny, nz };
            if (s.count >= s.cap / 2) {
                /* visited set full: stop expanding (component is huge) */
                sp = 0;
                found = cap + 1;
                break;
            }
        }
    }
    free(stack);
    free(s.keys);
    return found;
}

void world_foreach_chunk(World *w, void (*fn)(Chunk *, void *), void *ud) {
    for (int i = 0; i < w->nbuckets; i++) {
        Chunk *c = w->buckets[i];
        while (c) { fn(c, ud); c = c->next; }
    }
}
