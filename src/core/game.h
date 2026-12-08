#ifndef VXS_GAME_H
#define VXS_GAME_H

#include "core/vecmath.h"
#include "materials/materials.h"
#include "materials/reactions.h"
#include "world/world.h"

typedef struct PhysWorld PhysWorld;
typedef struct TempMap TempMap;

/* The whole simulation state. Everything (physics, thermal, chemistry,
 * construction) reads and writes this one shared state — prompt §8. */
typedef struct Game {
    MatDB mats;
    MatRefs refs;
    ReactionDB reactions;
    World *world;
    PhysWorld *phys;
    TempMap *temps;
    Rng rng;
    double sim_time;
    int step_count;
} Game;

/* data_dir: directory containing materials.txt / reactions.txt. */
Game *game_create(const char *data_dir, char *err, int err_size);
void game_destroy(Game *g);
/* Back to the flat, undamaged test world; bodies and temperatures cleared. */
void game_reset_world(Game *g);

#endif
