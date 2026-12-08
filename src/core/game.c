#include "core/game.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "physics/physics.h"
#include "simulation/sim.h"

static MatDB *g_state_mats;

static int state_of_mat(int mat) {
    if (!g_state_mats || mat < 0 || mat >= g_state_mats->count) return 0;
    return (int)g_state_mats->items[mat].state;
}

Game *game_create(const char *data_dir, char *err, int err_size) {
    Game *g = calloc(1, sizeof(Game));
    char path[1024];
    snprintf(path, sizeof(path), "%s/materials.txt", data_dir);
    if (matdb_load(&g->mats, path, err, err_size) != 0) {
        free(g);
        return NULL;
    }
    matdb_resolve_refs(&g->mats, &g->refs);
    snprintf(path, sizeof(path), "%s/reactions.txt", data_dir);
    if (reactions_load(&g->reactions, &g->mats, path, err, err_size) != 0) {
        matdb_free(&g->mats);
        free(g);
        return NULL;
    }
    g_state_mats = &g->mats;
    vxs_mat_state_fn = state_of_mat;
    g->world = world_create();
    g->phys = phys_create();
    g->temps = temps_create();
    g->rng.s = 0xC0FFEE11u;
    world_generate_flat(g->world, g->refs.bedrock, g->refs.stone, g->refs.soil);
    return g;
}

void game_reset_world(Game *g) {
    /* destroy bodies */
    while (g->phys->nbodies > 0) body_destroy(g, g->phys->bodies[0]);
    g->phys->nprojs = 0;
    g->phys->nparts = 0;
    g->phys->sever_count = 0;
    temps_clear(g->temps);
    world_destroy(g->world);
    g->world = world_create();
    world_generate_flat(g->world, g->refs.bedrock, g->refs.stone, g->refs.soil);
    g->sim_time = 0;
    g->step_count = 0;
}

void game_destroy(Game *g) {
    if (!g) return;
    while (g->phys->nbodies > 0) body_destroy(g, g->phys->bodies[0]);
    phys_destroy(g->phys);
    temps_destroy(g->temps);
    world_destroy(g->world);
    reactions_free(&g->reactions);
    matdb_free(&g->mats);
    if (g_state_mats == &g->mats) g_state_mats = NULL;
    free(g);
}
