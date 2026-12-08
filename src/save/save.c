#include "save/save.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "simulation/sim.h"

/* ---- growable byte buffer ------------------------------------------ */
typedef struct { uint8_t *data; size_t len, cap; int oom; } Buf;

static void buf_put(Buf *b, const void *src, size_t n) {
    if (b->len + n > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 4096;
        while (nc < b->len + n) nc *= 2;
        uint8_t *nd = realloc(b->data, nc);
        if (!nd) { b->oom = 1; return; }
        b->data = nd; b->cap = nc;
    }
    memcpy(b->data + b->len, src, n);
    b->len += n;
}
static void buf_u8(Buf *b, uint8_t v) { buf_put(b, &v, 1); }
static void buf_u16(Buf *b, uint16_t v) { buf_put(b, &v, 2); }
static void buf_u32(Buf *b, uint32_t v) { buf_put(b, &v, 4); }
static void buf_i32(Buf *b, int32_t v) { buf_put(b, &v, 4); }
static void buf_i16(Buf *b, int16_t v) { buf_put(b, &v, 2); }
static void buf_f32(Buf *b, float v) { buf_put(b, &v, 4); }

static uint32_t fnv1a(const uint8_t *data, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= data[i]; h *= 16777619u; }
    return h;
}

static int write_file(const char *path, const char *magic, const Buf *payload) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    uint32_t version = 1;
    uint32_t check = fnv1a(payload->data, payload->len);
    int ok = 1;
    if (fwrite(magic, 1, 4, f) != 4) ok = 0;
    if (fwrite(&version, 4, 1, f) != 1) ok = 0;
    if (fwrite(payload->data, 1, payload->len, f) != payload->len) ok = 0;
    if (fwrite(&check, 4, 1, f) != 1) ok = 0;
    if (fclose(f) != 0) ok = 0;
    return ok ? 0 : -1;
}

typedef struct { const uint8_t *data; size_t len, pos; int bad; } Reader;

static void rd(Reader *r, void *dst, size_t n) {
    if (r->pos + n > r->len) { r->bad = 1; memset(dst, 0, n); return; }
    memcpy(dst, r->data + r->pos, n);
    r->pos += n;
}
static uint8_t rd_u8(Reader *r) { uint8_t v; rd(r, &v, 1); return v; }
static uint16_t rd_u16(Reader *r) { uint16_t v; rd(r, &v, 2); return v; }
static uint32_t rd_u32(Reader *r) { uint32_t v; rd(r, &v, 4); return v; }
static int32_t rd_i32(Reader *r) { int32_t v; rd(r, &v, 4); return v; }
static int16_t rd_i16(Reader *r) { int16_t v; rd(r, &v, 2); return v; }
static float rd_f32(Reader *r) { float v; rd(r, &v, 4); return v; }

/* Read + validate a whole file. On success *out holds the payload. */
static int read_file(const char *path, const char *magic, Buf *out) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 12) { fclose(f); return -5; }
    uint8_t *all = malloc((size_t)size);
    if (fread(all, 1, (size_t)size, f) != (size_t)size) {
        free(all); fclose(f); return -5;
    }
    fclose(f);
    if (memcmp(all, magic, 4) != 0) { free(all); return -2; }
    uint32_t version;
    memcpy(&version, all + 4, 4);
    if (version != 1) { free(all); return -3; }
    size_t plen = (size_t)size - 12;
    uint32_t stored;
    memcpy(&stored, all + 8 + plen, 4);
    if (fnv1a(all + 8, plen) != stored) { free(all); return -4; }
    out->data = malloc(plen ? plen : 1);
    memcpy(out->data, all + 8, plen);
    out->len = out->cap = plen;
    out->oom = 0;
    free(all);
    return 0;
}

/* ---- world save ----------------------------------------------------- */
typedef struct { Chunk *c; } ChunkPtr;

static void collect_chunk(Chunk *c, void *ud) {
    Buf *list = ud;
    buf_put(list, &c, sizeof(Chunk *));
}

int save_world(Game *g, const char *path, const SaveMeta *meta) {
    Buf payload = { 0 };
    SaveMeta m = meta ? *meta : (SaveMeta){ 0 };
    buf_put(&payload, &m, sizeof(m));
    /* chunks */
    Buf list = { 0 };
    world_foreach_chunk(g->world, collect_chunk, &list);
    int nchunks = (int)(list.len / sizeof(Chunk *));
    buf_u32(&payload, (uint32_t)nchunks);
    Chunk **chunks = (Chunk **)list.data;
    for (int i = 0; i < nchunks; i++) {
        Chunk *c = chunks[i];
        buf_i32(&payload, c->cx); buf_i32(&payload, c->cy); buf_i32(&payload, c->cz);
        /* RLE over the 4096 cells in index order */
        int idx = 0;
        while (idx < CHUNK_VOL) {
            Voxel v = c->v[idx];
            int run = 1;
            while (idx + run < CHUNK_VOL && run < 65535 &&
                   c->v[idx + run].mat == v.mat &&
                   c->v[idx + run].damage == v.damage &&
                   c->v[idx + run].flags == v.flags)
                run++;
            buf_u16(&payload, (uint16_t)run);
            buf_u16(&payload, v.mat);
            buf_u8(&payload, v.damage);
            buf_u8(&payload, v.flags);
            idx += run;
        }
        /* temperatures for this chunk (sparse) */
        Buf tb = { 0 };
        for (int j = 0; j < CHUNK_VOL; j++) {
            int lx = j % CHUNK_N, lz = (j / CHUNK_N) % CHUNK_N,
                ly = j / (CHUNK_N * CHUNK_N);
            float t = temps_get(g->temps, c->cx * CHUNK_N + lx,
                                c->cy * CHUNK_N + ly, c->cz * CHUNK_N + lz);
            if (t != AMBIENT_K) {
                buf_u16(&tb, (uint16_t)j);
                buf_f32(&tb, t);
            }
        }
        buf_u32(&payload, (uint32_t)(tb.len / 6));
        buf_put(&payload, tb.data, tb.len);
        free(tb.data);
    }
    free(list.data);
    /* bodies */
    buf_u32(&payload, (uint32_t)g->phys->nbodies);
    for (int i = 0; i < g->phys->nbodies; i++) {
        Body *b = g->phys->bodies[i];
        buf_f32(&payload, b->pos.x); buf_f32(&payload, b->pos.y); buf_f32(&payload, b->pos.z);
        buf_f32(&payload, b->rot.x); buf_f32(&payload, b->rot.y);
        buf_f32(&payload, b->rot.z); buf_f32(&payload, b->rot.w);
        buf_f32(&payload, b->vel.x); buf_f32(&payload, b->vel.y); buf_f32(&payload, b->vel.z);
        buf_f32(&payload, b->angvel.x); buf_f32(&payload, b->angvel.y); buf_f32(&payload, b->angvel.z);
        buf_u32(&payload, (uint32_t)b->nvox);
        for (int j = 0; j < b->nvox; j++) {
            BodyVoxel *bv = &b->vox[j];
            buf_i16(&payload, bv->x); buf_i16(&payload, bv->y); buf_i16(&payload, bv->z);
            buf_u16(&payload, bv->mat);
            buf_u8(&payload, bv->damage); buf_u8(&payload, bv->flags);
            buf_f32(&payload, bv->temp);
        }
        buf_u32(&payload, (uint32_t)b->ncomp);
        for (int j = 0; j < b->ncomp; j++) {
            Component *cp = &b->comps[j];
            buf_i32(&payload, cp->voxel);
            buf_u8(&payload, cp->type); buf_u8(&payload, cp->facing);
            buf_f32(&payload, cp->param); buf_f32(&payload, cp->param2);
            buf_f32(&payload, cp->condition);
        }
    }
    if (payload.oom) { free(payload.data); return -1; }
    int rc = write_file(path, "VXS1", &payload);
    free(payload.data);
    return rc;
}

int load_world(Game *g, const char *path, SaveMeta *meta_out) {
    Buf payload = { 0 };
    int rc = read_file(path, "VXS1", &payload);
    if (rc != 0) return rc;
    Reader r = { payload.data, payload.len, 0, 0 };
    SaveMeta m;
    rd(&r, &m, sizeof(m));
    uint32_t nchunks = rd_u32(&r);
    if (nchunks > 200000) { free(payload.data); return -5; }
    /* Parse into a fresh world first; swap in only on full success. */
    World *nw = world_create();
    TempMap *nt = temps_create();
    typedef struct { BodyVoxel *vox; int nvox; Component *comps; int ncomp;
                     Vec3 pos, vel, angvel; Quat rot; } BodyRec;
    BodyRec *recs = NULL;
    int nrecs = 0;
    for (uint32_t i = 0; i < nchunks && !r.bad; i++) {
        int cx = rd_i32(&r), cy = rd_i32(&r), cz = rd_i32(&r);
        Chunk *c = world_chunk(nw, cx, cy, cz, 1);
        int idx = 0;
        while (idx < CHUNK_VOL && !r.bad) {
            uint16_t run = rd_u16(&r);
            uint16_t mat = rd_u16(&r);
            uint8_t dmg = rd_u8(&r), fl = rd_u8(&r);
            if (run == 0) { r.bad = 1; break; }
            for (int k = 0; k < run && idx < CHUNK_VOL; k++, idx++) {
                Voxel v = { mat, dmg, fl };
                c->v[idx] = v;
                if (mat != 0) { c->solid_count++; nw->solid_voxels++; }
            }
        }
        c->fluid_count = 0;
        if (vxs_mat_state_fn) {
            for (int j = 0; j < CHUNK_VOL; j++) {
                int mm = c->v[j].mat;
                if (mm) {
                    int s = vxs_mat_state_fn(mm);
                    if (s >= 1 && s <= 3) c->fluid_count++;
                }
            }
        }
        uint32_t ntemps = rd_u32(&r);
        if (ntemps > CHUNK_VOL) { r.bad = 1; break; }
        for (uint32_t k = 0; k < ntemps; k++) {
            uint16_t j = rd_u16(&r);
            float t = rd_f32(&r);
            int lx = j % CHUNK_N, lz = (j / CHUNK_N) % CHUNK_N,
                ly = j / (CHUNK_N * CHUNK_N);
            temps_set(nt, cx * CHUNK_N + lx, cy * CHUNK_N + ly,
                      cz * CHUNK_N + lz, t);
        }
        c->dirty = 1;
    }
    uint32_t nbodies = rd_u32(&r);
    if (nbodies > 10000) r.bad = 1;
    if (!r.bad) {
        recs = calloc(nbodies ? nbodies : 1, sizeof(BodyRec));
        nrecs = (int)nbodies;
        for (uint32_t i = 0; i < nbodies && !r.bad; i++) {
            BodyRec *br = &recs[i];
            br->pos = v3(rd_f32(&r), rd_f32(&r), rd_f32(&r));
            br->rot.x = rd_f32(&r); br->rot.y = rd_f32(&r);
            br->rot.z = rd_f32(&r); br->rot.w = rd_f32(&r);
            br->vel = v3(rd_f32(&r), rd_f32(&r), rd_f32(&r));
            br->angvel = v3(rd_f32(&r), rd_f32(&r), rd_f32(&r));
            uint32_t nv = rd_u32(&r);
            if (nv > 2000000) { r.bad = 1; break; }
            br->nvox = (int)nv;
            br->vox = malloc((nv ? nv : 1) * sizeof(BodyVoxel));
            for (uint32_t j = 0; j < nv; j++) {
                br->vox[j].x = rd_i16(&r); br->vox[j].y = rd_i16(&r); br->vox[j].z = rd_i16(&r);
                br->vox[j].mat = rd_u16(&r);
                br->vox[j].damage = rd_u8(&r); br->vox[j].flags = rd_u8(&r);
                br->vox[j].temp = rd_f32(&r);
            }
            uint32_t nc = rd_u32(&r);
            if (nc > 100000) { r.bad = 1; break; }
            br->ncomp = (int)nc;
            br->comps = malloc((nc ? nc : 1) * sizeof(Component));
            for (uint32_t j = 0; j < nc; j++) {
                br->comps[j].voxel = rd_i32(&r);
                br->comps[j].type = rd_u8(&r); br->comps[j].facing = rd_u8(&r);
                br->comps[j].param = rd_f32(&r); br->comps[j].param2 = rd_f32(&r);
                br->comps[j].condition = rd_f32(&r);
                br->comps[j].state = 0;
                br->comps[j].temperature = AMBIENT_K;
            }
        }
    }
    if (r.bad) {
        world_destroy(nw);
        temps_destroy(nt);
        for (int i = 0; i < nrecs; i++) { free(recs[i].vox); free(recs[i].comps); }
        free(recs);
        free(payload.data);
        return -5;
    }
    /* success: swap state */
    while (g->phys->nbodies > 0) body_destroy(g, g->phys->bodies[0]);
    world_destroy(g->world);
    temps_destroy(g->temps);
    g->world = nw;
    g->temps = nt;
    g->phys->nprojs = 0;
    g->phys->nparts = 0;
    g->phys->sever_count = 0;
    for (int i = 0; i < nrecs; i++) {
        BodyRec *br = &recs[i];
        Body *b = body_create(g, br->vox, br->nvox);
        b->rot = quat_norm(br->rot);
        /* body_create placed it at identity; move COM to saved position */
        b->pos = br->pos;
        b->vel = br->vel;
        b->angvel = br->angvel;
        for (int j = 0; j < br->ncomp; j++) {
            Component *nc = body_add_component(g, b, br->comps[j].voxel,
                                               br->comps[j].type,
                                               br->comps[j].facing,
                                               br->comps[j].param,
                                               br->comps[j].param2);
            if (nc) nc->condition = br->comps[j].condition;
        }
        free(br->vox);
        free(br->comps);
    }
    free(recs);
    free(payload.data);
    if (meta_out) *meta_out = m;
    return 0;
}

/* ---- blueprints ------------------------------------------------------ */
int blueprint_save(const Blueprint *bp, const char *path) {
    Buf payload = { 0 };
    char name[64] = { 0 };
    strncpy(name, bp->name, 63);
    buf_put(&payload, name, 64);
    buf_u32(&payload, (uint32_t)bp->nvox);
    for (int i = 0; i < bp->nvox; i++) {
        const BodyVoxel *bv = &bp->vox[i];
        buf_i16(&payload, bv->x); buf_i16(&payload, bv->y); buf_i16(&payload, bv->z);
        buf_u16(&payload, bv->mat);
        buf_u8(&payload, bv->damage); buf_u8(&payload, bv->flags);
    }
    buf_u32(&payload, (uint32_t)bp->ncomp);
    for (int i = 0; i < bp->ncomp; i++) {
        const BlueprintComp *cp = &bp->comps[i];
        buf_i32(&payload, cp->anchor.x); buf_i32(&payload, cp->anchor.y);
        buf_i32(&payload, cp->anchor.z);
        buf_i32(&payload, cp->type); buf_i32(&payload, cp->facing);
        buf_f32(&payload, cp->param); buf_f32(&payload, cp->param2);
    }
    if (payload.oom) { free(payload.data); return -1; }
    int rc = write_file(path, "VXBP", &payload);
    free(payload.data);
    return rc;
}

int blueprint_load(Blueprint *bp, const char *path) {
    memset(bp, 0, sizeof(*bp));
    Buf payload = { 0 };
    int rc = read_file(path, "VXBP", &payload);
    if (rc != 0) return rc;
    Reader r = { payload.data, payload.len, 0, 0 };
    rd(&r, bp->name, 64);
    bp->name[63] = '\0';
    uint32_t nv = rd_u32(&r);
    if (nv > 2000000) { free(payload.data); return -5; }
    bp->nvox = (int)nv;
    bp->vox = malloc((nv ? nv : 1) * sizeof(BodyVoxel));
    for (uint32_t i = 0; i < nv; i++) {
        bp->vox[i].x = rd_i16(&r); bp->vox[i].y = rd_i16(&r); bp->vox[i].z = rd_i16(&r);
        bp->vox[i].mat = rd_u16(&r);
        bp->vox[i].damage = rd_u8(&r); bp->vox[i].flags = rd_u8(&r);
        bp->vox[i].temp = AMBIENT_K;
    }
    uint32_t nc = rd_u32(&r);
    if (nc > 100000) { blueprint_free(bp); free(payload.data); return -5; }
    bp->ncomp = (int)nc;
    bp->comps = malloc((nc ? nc : 1) * sizeof(BlueprintComp));
    for (uint32_t i = 0; i < nc; i++) {
        bp->comps[i].anchor.x = rd_i32(&r);
        bp->comps[i].anchor.y = rd_i32(&r);
        bp->comps[i].anchor.z = rd_i32(&r);
        bp->comps[i].type = rd_i32(&r);
        bp->comps[i].facing = rd_i32(&r);
        bp->comps[i].param = rd_f32(&r);
        bp->comps[i].param2 = rd_f32(&r);
    }
    free(payload.data);
    if (r.bad) { blueprint_free(bp); return -5; }
    return 0;
}

void blueprint_free(Blueprint *bp) {
    free(bp->vox);
    free(bp->comps);
    bp->vox = NULL; bp->comps = NULL;
    bp->nvox = bp->ncomp = 0;
}

int blueprint_capture_body(Body *b, Blueprint *bp, const char *name) {
    memset(bp, 0, sizeof(*bp));
    strncpy(bp->name, name, 63);
    bp->nvox = b->nvox;
    bp->vox = malloc((size_t)(b->nvox ? b->nvox : 1) * sizeof(BodyVoxel));
    memcpy(bp->vox, b->vox, (size_t)b->nvox * sizeof(BodyVoxel));
    bp->ncomp = b->ncomp;
    bp->comps = malloc((size_t)(b->ncomp ? b->ncomp : 1) * sizeof(BlueprintComp));
    for (int i = 0; i < b->ncomp; i++) {
        BodyVoxel *bv = &b->vox[b->comps[i].voxel];
        bp->comps[i].anchor = (VoxelCoord){ bv->x, bv->y, bv->z };
        bp->comps[i].type = b->comps[i].type;
        bp->comps[i].facing = b->comps[i].facing;
        bp->comps[i].param = b->comps[i].param;
        bp->comps[i].param2 = b->comps[i].param2;
    }
    return 0;
}

int blueprint_capture_region(Game *g, VoxelCoord a, VoxelCoord b,
                             Blueprint *bp, const char *name) {
    memset(bp, 0, sizeof(*bp));
    strncpy(bp->name, name, 63);
    int x0 = a.x < b.x ? a.x : b.x, x1 = a.x < b.x ? b.x : a.x;
    int y0 = a.y < b.y ? a.y : b.y, y1 = a.y < b.y ? b.y : a.y;
    int z0 = a.z < b.z ? a.z : b.z, z1 = a.z < b.z ? b.z : a.z;
    int cap = 1024;
    bp->vox = malloc((size_t)cap * sizeof(BodyVoxel));
    bp->nvox = 0;
    for (int x = x0; x <= x1; x++)
        for (int y = y0; y <= y1; y++)
            for (int z = z0; z <= z1; z++) {
                Voxel v = world_get(g->world, x, y, z);
                if (v.mat == 0) continue;
                if (bp->nvox == cap) {
                    cap *= 2;
                    bp->vox = realloc(bp->vox, (size_t)cap * sizeof(BodyVoxel));
                }
                BodyVoxel *bv = &bp->vox[bp->nvox++];
                bv->x = (int16_t)(x - x0); bv->y = (int16_t)(y - y0);
                bv->z = (int16_t)(z - z0);
                bv->mat = v.mat; bv->damage = v.damage; bv->flags = v.flags;
                bv->temp = temps_get(g->temps, x, y, z);
            }
    return 0;
}

Body *blueprint_spawn(Game *g, const Blueprint *bp, Vec3 origin, Quat rot) {
    if (bp->nvox == 0) return NULL;
    Body *b = body_create(g, bp->vox, bp->nvox);
    b->rot = rot;
    b->pos = v3_add(origin, quat_rotate(rot, b->com_local));
    for (int i = 0; i < bp->ncomp; i++) {
        int idx = body_voxel_index(b, bp->comps[i].anchor.x,
                                   bp->comps[i].anchor.y,
                                   bp->comps[i].anchor.z);
        if (idx >= 0)
            body_add_component(g, b, idx, bp->comps[i].type,
                               bp->comps[i].facing, bp->comps[i].param,
                               bp->comps[i].param2);
    }
    return b;
}
