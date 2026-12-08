#include "construction/builder.h"

#include <stdlib.h>
#include <string.h>

#include "simulation/sim.h"

#define UNDO_MAX 100

typedef struct {
    VoxelCoord c;
    Voxel before, after;
} CellChange;

typedef enum { UE_WORLD, UE_BODY } UEKind;

typedef struct {
    UEKind kind;
    CellChange *cells;
    int ncells;
    uint32_t body_id;
    Blueprint before, after;
    int has_before, has_after;
} UndoEntry;

struct UndoStack {
    UndoEntry entries[UNDO_MAX];
    int count;  /* entries stored */
    int cursor; /* entries[0..cursor) are applied (undoable) */
};

UndoStack *undo_create(void) { return calloc(1, sizeof(UndoStack)); }

static void entry_free(UndoEntry *e) {
    free(e->cells);
    e->cells = NULL;
    blueprint_free(&e->before);
    blueprint_free(&e->after);
}

void undo_destroy(UndoStack *u) {
    if (!u) return;
    for (int i = 0; i < u->count; i++) entry_free(&u->entries[i]);
    free(u);
}

void undo_clear(UndoStack *u) {
    for (int i = 0; i < u->count; i++) entry_free(&u->entries[i]);
    u->count = 0;
    u->cursor = 0;
}

int undo_can_undo(const UndoStack *u) { return u->cursor > 0; }
int undo_can_redo(const UndoStack *u) { return u->cursor < u->count; }

static UndoEntry *push_entry(UndoStack *u) {
    /* truncate redo tail */
    for (int i = u->cursor; i < u->count; i++) entry_free(&u->entries[i]);
    u->count = u->cursor;
    if (u->count == UNDO_MAX) {
        entry_free(&u->entries[0]);
        memmove(&u->entries[0], &u->entries[1],
                (UNDO_MAX - 1) * sizeof(UndoEntry));
        u->count--;
        u->cursor--;
    }
    UndoEntry *e = &u->entries[u->count++];
    memset(e, 0, sizeof(*e));
    u->cursor = u->count;
    return e;
}

static void push_world(UndoStack *u, CellChange *cells, int n) {
    if (!u || n == 0) { free(cells); return; }
    UndoEntry *e = push_entry(u);
    e->kind = UE_WORLD;
    e->cells = cells;
    e->ncells = n;
}

static Body *find_body(Game *g, uint32_t id) {
    for (int i = 0; i < g->phys->nbodies; i++)
        if (g->phys->bodies[i]->id == id) return g->phys->bodies[i];
    return NULL;
}

static void push_body_snap(Game *g, UndoStack *u, Body *before_body,
                           const Blueprint *before, Body *after_body) {
    if (!u) return;
    UndoEntry *e = push_entry(u);
    e->kind = UE_BODY;
    e->body_id = after_body ? after_body->id
                            : (before_body ? before_body->id : 0);
    if (before) {
        e->has_before = 1;
        e->before = *before; /* takes ownership */
    }
    if (after_body) {
        e->has_after = 1;
        blueprint_capture_body(after_body, &e->after, "undo");
    }
}

/* Restore a body to a blueprint snapshot (or delete it if no snapshot). */
static void restore_body(Game *g, uint32_t id, const Blueprint *snap,
                         int has_snap) {
    Body *b = find_body(g, id);
    if (!has_snap) {
        if (b) body_destroy(g, b);
        return;
    }
    if (!b) {
        b = body_create(g, snap->vox, snap->nvox);
        b->id = id;
    } else {
        free(b->vox);
        b->capvox = snap->nvox > 0 ? snap->nvox : 1;
        b->vox = malloc((size_t)b->capvox * sizeof(BodyVoxel));
        if (snap->nvox > 0)
            memcpy(b->vox, snap->vox, (size_t)snap->nvox * sizeof(BodyVoxel));
        b->nvox = snap->nvox;
        b->ncomp = 0;
        body_rebuild(g, b);
    }
    for (int i = 0; i < snap->ncomp; i++) {
        int idx = body_voxel_index(b, snap->comps[i].anchor.x,
                                   snap->comps[i].anchor.y,
                                   snap->comps[i].anchor.z);
        if (idx >= 0)
            body_add_component(g, b, idx, snap->comps[i].type,
                               snap->comps[i].facing, snap->comps[i].param,
                               snap->comps[i].param2);
    }
    b->dirty_mesh = 1;
}

void undo_apply(Game *g, UndoStack *u) {
    if (!undo_can_undo(u)) return;
    UndoEntry *e = &u->entries[--u->cursor];
    if (e->kind == UE_WORLD) {
        for (int i = e->ncells - 1; i >= 0; i--) {
            world_set(g->world, e->cells[i].c.x, e->cells[i].c.y,
                      e->cells[i].c.z, e->cells[i].before);
            if (e->cells[i].before.mat == 0)
                temps_erase(g->temps, e->cells[i].c.x, e->cells[i].c.y,
                            e->cells[i].c.z);
        }
    } else {
        restore_body(g, e->body_id, &e->before, e->has_before);
    }
}

void redo_apply(Game *g, UndoStack *u) {
    if (!undo_can_redo(u)) return;
    UndoEntry *e = &u->entries[u->cursor++];
    if (e->kind == UE_WORLD) {
        for (int i = 0; i < e->ncells; i++) {
            world_set(g->world, e->cells[i].c.x, e->cells[i].c.y,
                      e->cells[i].c.z, e->cells[i].after);
            if (e->cells[i].after.mat == 0)
                temps_erase(g->temps, e->cells[i].c.x, e->cells[i].c.y,
                            e->cells[i].c.z);
        }
    } else {
        restore_body(g, e->body_id, &e->after, e->has_after);
    }
}

/* ------------------------------------------------------------------ */
static CellChange *one_cell(Game *g, int x, int y, int z, Voxel after) {
    CellChange *c = malloc(sizeof(CellChange));
    c[0].c = (VoxelCoord){ x, y, z };
    c[0].before = world_get(g->world, x, y, z);
    c[0].after = after;
    world_set(g->world, x, y, z, after);
    return c;
}

int build_place_world(Game *g, UndoStack *u, int x, int y, int z, int mat) {
    if (world_mat(g->world, x, y, z) != 0) return 0;
    Voxel v = { (uint16_t)mat, 0, 0 };
    push_world(u, one_cell(g, x, y, z, v), 1);
    return 1;
}

int build_remove_world(Game *g, UndoStack *u, int x, int y, int z) {
    if (world_mat(g->world, x, y, z) == 0) return 0;
    Voxel v = { 0, 0, 0 };
    push_world(u, one_cell(g, x, y, z, v), 1);
    temps_erase(g->temps, x, y, z);
    return 1;
}

int build_paint_world(Game *g, UndoStack *u, int x, int y, int z, int mat) {
    Voxel old = world_get(g->world, x, y, z);
    if (old.mat == 0 || old.mat == mat) return 0;
    Voxel v = { (uint16_t)mat, old.damage, old.flags };
    push_world(u, one_cell(g, x, y, z, v), 1);
    return 1;
}

/* ------------------------------------------------------------------ */
Body *build_place_body_voxel(Game *g, UndoStack *u, Body *target,
                             int wx, int wy, int wz, int mat) {
    Blueprint before;
    int has_before = 0;
    if (target) {
        blueprint_capture_body(target, &before, "undo");
        has_before = 1;
    }
    Body *b = target;
    if (!b) {
        if (world_mat(g->world, wx, wy, wz) != 0) return NULL;
        BodyVoxel bv = { (int16_t)wx, (int16_t)wy, (int16_t)wz,
                         (uint16_t)mat, 0, 0, AMBIENT_K };
        b = body_create(g, &bv, 1);
    } else {
        Vec3 center = v3(voxel_center_coord(wx), voxel_center_coord(wy),
                         voxel_center_coord(wz));
        Vec3 lp = body_world_to_local(b, center);
        int lx = coord_of_pos(lp.x), ly = coord_of_pos(lp.y),
            lz = coord_of_pos(lp.z);
        if (body_voxel_index(b, lx, ly, lz) >= 0) {
            if (has_before) blueprint_free(&before);
            return NULL;
        }
        if (b->nvox == b->capvox) {
            b->capvox = b->capvox ? b->capvox * 2 : 16;
            b->vox = realloc(b->vox, (size_t)b->capvox * sizeof(BodyVoxel));
            b->touch = realloc(b->touch, (size_t)b->capvox);
        }
        BodyVoxel *bv = &b->vox[b->nvox++];
        bv->x = (int16_t)lx; bv->y = (int16_t)ly; bv->z = (int16_t)lz;
        bv->mat = (uint16_t)mat; bv->damage = 0; bv->flags = 0;
        bv->temp = AMBIENT_K;
        body_rebuild(g, b);
        body_wake(b);
    }
    if (u) {
        if (has_before) {
            Blueprint bb = before;
            push_body_snap(g, u, target, &bb, b);
        } else {
            push_body_snap(g, u, NULL, NULL, b);
        }
    } else if (has_before) {
        blueprint_free(&before);
    }
    return b;
}

static void remove_body_voxel_raw(Game *g, Body *b, int idx) {
    /* record component anchors, drop comps on the removed voxel */
    VoxelCoord anchor = { b->vox[idx].x, b->vox[idx].y, b->vox[idx].z };
    int cw = 0;
    for (int i = 0; i < b->ncomp; i++) {
        BodyVoxel *bv = &b->vox[b->comps[i].voxel];
        if (bv->x == anchor.x && bv->y == anchor.y && bv->z == anchor.z)
            continue;
        b->comps[cw] = b->comps[i];
        if (b->comps[cw].voxel > idx) b->comps[cw].voxel--;
        cw++;
    }
    b->ncomp = cw;
    memmove(&b->vox[idx], &b->vox[idx + 1],
            (size_t)(b->nvox - idx - 1) * sizeof(BodyVoxel));
    b->nvox--;
    if (b->nvox == 0) {
        body_destroy(g, b);
        return;
    }
    body_rebuild(g, b);
    body_wake(b);
}

int build_remove_body_voxel(Game *g, UndoStack *u, Body *b, int idx) {
    if (!b || idx < 0 || idx >= b->nvox) return 0;
    Blueprint before;
    blueprint_capture_body(b, &before, "undo");
    uint32_t id = b->id;
    remove_body_voxel_raw(g, b, idx);
    if (u) {
        Body *after = find_body(g, id);
        UndoEntry *e = push_entry(u);
        e->kind = UE_BODY;
        e->body_id = id;
        e->has_before = 1;
        e->before = before;
        if (after) {
            e->has_after = 1;
            blueprint_capture_body(after, &e->after, "undo");
        }
    } else {
        blueprint_free(&before);
    }
    return 1;
}

int build_paint_body_voxel(Game *g, UndoStack *u, Body *b, int idx, int mat) {
    if (!b || idx < 0 || idx >= b->nvox || b->vox[idx].mat == mat) return 0;
    Blueprint before;
    int snap = (u != NULL);
    if (snap) blueprint_capture_body(b, &before, "undo");
    b->vox[idx].mat = (uint16_t)mat;
    body_rebuild(g, b);
    if (snap) push_body_snap(g, u, b, &before, b);
    return 1;
}

Component *build_place_component(Game *g, UndoStack *u, Body *b, int idx,
                                 int type, int facing, float param,
                                 float param2) {
    if (!b || idx < 0 || idx >= b->nvox) return NULL;
    Blueprint before;
    int snap = (u != NULL);
    if (snap) blueprint_capture_body(b, &before, "undo");
    Component *c = body_add_component(g, b, idx, type, facing, param, param2);
    if (snap) push_body_snap(g, u, b, &before, b);
    return c;
}

int build_remove_component(Game *g, UndoStack *u, Body *b, int idx) {
    if (!b) return 0;
    int found = -1;
    for (int i = 0; i < b->ncomp; i++)
        if (b->comps[i].voxel == idx) found = i;
    if (found < 0) return 0;
    Blueprint before;
    int snap = (u != NULL);
    if (snap) blueprint_capture_body(b, &before, "undo");
    memmove(&b->comps[found], &b->comps[found + 1],
            (size_t)(b->ncomp - found - 1) * sizeof(Component));
    b->ncomp--;
    b->dirty_mesh = 1;
    if (snap) push_body_snap(g, u, b, &before, b);
    return 1;
}

/* ------------------------------------------------------------------ */
int build_copy_region(Game *g, Clipboard *clip, VoxelCoord a, VoxelCoord b) {
    blueprint_free(&clip->bp);
    int rc = blueprint_capture_region(g, a, b, &clip->bp, "clipboard");
    clip->has = (rc == 0 && clip->bp.nvox > 0);
    return clip->has;
}

int build_copy_body(Game *g, Clipboard *clip, Body *b) {
    (void)g;
    blueprint_free(&clip->bp);
    blueprint_capture_body(b, &clip->bp, "clipboard");
    clip->has = clip->bp.nvox > 0;
    return clip->has;
}

Body *build_paste(Game *g, UndoStack *u, Clipboard *clip, Vec3 origin,
                  Quat rot) {
    if (!clip->has) return NULL;
    Body *b = blueprint_spawn(g, &clip->bp, origin, rot);
    if (b && u) push_body_snap(g, u, NULL, NULL, b);
    return b;
}
