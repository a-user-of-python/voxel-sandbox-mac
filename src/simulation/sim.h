#ifndef VXS_SIM_H
#define VXS_SIM_H

#include "core/game.h"

#define AMBIENT_K 293.15f

/* Sparse temperature field for static-world voxels. Only non-ambient
 * voxels are stored; the stored set IS the thermal active set
 * (prompt sections 9, 12, 14). Body voxels carry their temperature
 * inline instead. */
typedef struct TempMap TempMap;

TempMap *temps_create(void);
void temps_destroy(TempMap *t);
void temps_clear(TempMap *t);
float temps_get(TempMap *t, int x, int y, int z); /* AMBIENT_K if absent */
void temps_set(TempMap *t, int x, int y, int z, float kelvin);
void temps_erase(TempMap *t, int x, int y, int z);
int temps_count(TempMap *t);

/* One material-simulation tick (thermal conduction, phase change,
 * reactions, burning, fluids/gases, corrosion). Intended to run at a
 * lower rate than physics (e.g. every 6th physics step) with dt equal
 * to the elapsed simulated time. Work is budgeted per tick. */
void sim_tick(Game *g, float dt);

#endif
