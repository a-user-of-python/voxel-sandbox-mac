#ifndef VXS_BUILDER_H
#define VXS_BUILDER_H

#include "core/game.h"
#include "physics/physics.h"
#include "save/save.h"

/* Construction edit operations with undo/redo (prompt section 5).
 * Every mutating op records its inverse. World edits record per-cell
 * before/after values; body edits record full body snapshots (bodies
 * are the unit of identity), capped by the undo history length. */

typedef struct UndoStack UndoStack;

UndoStack *undo_create(void);
void undo_destroy(UndoStack *u);
int undo_can_undo(const UndoStack *u);
int undo_can_redo(const UndoStack *u);
void undo_apply(Game *g, UndoStack *u);
void redo_apply(Game *g, UndoStack *u);
/* Forget everything (e.g. after loading a world). */
void undo_clear(UndoStack *u);

/* Static-world edits. Return 1 if something changed. */
int build_place_world(Game *g, UndoStack *u, int x, int y, int z, int mat);
int build_remove_world(Game *g, UndoStack *u, int x, int y, int z);
int build_paint_world(Game *g, UndoStack *u, int x, int y, int z, int mat);

/* Assembly edits. build_place_body_voxel targets the body under the
 * given world voxel (creating a new 1-voxel body if target is NULL and
 * the cell is free). Returns the affected body or NULL. */
Body *build_place_body_voxel(Game *g, UndoStack *u, Body *target,
                             int wx, int wy, int wz, int mat);
int build_remove_body_voxel(Game *g, UndoStack *u, Body *b, int idx);
int build_paint_body_voxel(Game *g, UndoStack *u, Body *b, int idx, int mat);
Component *build_place_component(Game *g, UndoStack *u, Body *b, int idx,
                                 int type, int facing, float param,
                                 float param2);
int build_remove_component(Game *g, UndoStack *u, Body *b, int idx);

/* Copy/paste (clipboard is a Blueprint). */
typedef struct { Blueprint bp; int has; } Clipboard;
int build_copy_region(Game *g, Clipboard *clip, VoxelCoord a, VoxelCoord b);
int build_copy_body(Game *g, Clipboard *clip, Body *b);
Body *build_paste(Game *g, UndoStack *u, Clipboard *clip, Vec3 origin,
                  Quat rot);

#endif
