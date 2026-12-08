#ifndef VXS_REACTIONS_H
#define VXS_REACTIONS_H

#include "materials/materials.h"

/* Data-driven pairwise reactions (prompt section 12). */

typedef struct {
    int a, b;
    float min_temp, max_temp;
    float rate;       /* probability per second while conditions hold */
    float energy_kj;  /* heat added to the pair per reaction event */
    int out_a, out_b; /* -2 = unchanged, 0 = consumed to air, else id */
} Reaction;

typedef struct {
    Reaction *items;
    int count;
    int cap;
} ReactionDB;

int reactions_load(ReactionDB *db, const MatDB *mats, const char *path,
                   char *err, int err_size);
void reactions_free(ReactionDB *db);
/* Find a reaction for the unordered pair (a,b); returns index or -1.
 * If found and a/b were swapped relative to the table, *swapped is set. */
int reactions_find(const ReactionDB *db, int a, int b, int *swapped);

#endif
