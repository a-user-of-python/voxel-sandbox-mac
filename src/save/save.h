#ifndef VXS_SAVE_H
#define VXS_SAVE_H

#include "core/game.h"
#include "physics/physics.h"

/* Versioned binary saves with checksum validation (prompt section 15).
 * Error codes: 0 ok, -1 I/O, -2 bad magic, -3 bad version,
 * -4 checksum mismatch, -5 corrupt/truncated data. On any load error
 * the current game state is left untouched. */

typedef struct {
    float player_pos[3];
    float player_yaw, player_pitch;
    int32_t reserved[8];
} SaveMeta;

int save_world(Game *g, const char *path, const SaveMeta *meta);
int load_world(Game *g, const char *path, SaveMeta *meta_out);

/* A blueprint: voxels + components in a local frame, anchors stored as
 * coordinates so it survives any indexing. */
typedef struct {
    VoxelCoord anchor;
    int type, facing;
    float param, param2;
} BlueprintComp;

typedef struct {
    char name[64];
    BodyVoxel *vox;
    int nvox;
    BlueprintComp *comps;
    int ncomp;
} Blueprint;

int blueprint_save(const Blueprint *bp, const char *path);
int blueprint_load(Blueprint *bp, const char *path);
void blueprint_free(Blueprint *bp);
int blueprint_capture_body(Body *b, Blueprint *bp, const char *name);
int blueprint_capture_region(Game *g, VoxelCoord a, VoxelCoord b,
                             Blueprint *bp, const char *name);
/* Spawn a blueprint as a new body whose local origin sits at origin. */
Body *blueprint_spawn(Game *g, const Blueprint *bp, Vec3 origin, Quat rot);

#endif
