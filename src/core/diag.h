#ifndef VXS_DIAG_H
#define VXS_DIAG_H

#include <stddef.h>

/* Diagnostics counters + a small event log the player can inspect to
 * understand *why* something failed (prompt sections 10, 13, 14). */
typedef struct {
    double frame_ms;
    double physics_ms;
    double sim_ms;
    double render_ms;
    int active_chunks;
    int world_voxels;
    int bodies;
    int body_voxels;
    int debris;
    int projectiles;
    int temp_cells;
    size_t memory_bytes;
    /* rolling event log, most recent last */
    char events[8][128];
    int event_head;
} Diag;

extern Diag g_diag;

void diag_event(const char *fmt, ...);
void diag_reset_events(void);

/* Fill the counters from live game state (times are supplied by the
 * caller, which owns the clocks). Defined in diag.c. */
struct Game;
void diag_refresh(struct Game *g, double physics_ms, double sim_ms,
                  double render_ms);

#endif
