#include "core/diag.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "core/game.h"
#include "physics/physics.h"
#include "simulation/sim.h"

Diag g_diag;

void diag_refresh(Game *g, double physics_ms, double sim_ms,
                  double render_ms) {
    g_diag.physics_ms = physics_ms;
    g_diag.sim_ms = sim_ms;
    g_diag.render_ms = render_ms;
    g_diag.active_chunks = g->world->chunk_count;
    g_diag.world_voxels = (int)g->world->solid_voxels;
    g_diag.bodies = g->phys->nbodies;
    int bv = 0;
    size_t mem = (size_t)g->world->chunk_count * sizeof(Chunk);
    for (int i = 0; i < g->phys->nbodies; i++) {
        bv += g->phys->bodies[i]->nvox;
        mem += (size_t)g->phys->bodies[i]->capvox * sizeof(BodyVoxel);
    }
    g_diag.body_voxels = bv;
    g_diag.debris = g->phys->nparts;
    g_diag.projectiles = g->phys->nprojs;
    g_diag.temp_cells = temps_count(g->temps);
    g_diag.memory_bytes = mem;
}

void diag_event(const char *fmt, ...) {
    char *slot = g_diag.events[g_diag.event_head % 8];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(slot, 128, fmt, ap);
    va_end(ap);
    g_diag.event_head++;
}

void diag_reset_events(void) {
    memset(g_diag.events, 0, sizeof(g_diag.events));
    g_diag.event_head = 0;
}
