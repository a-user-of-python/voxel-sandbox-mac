#include "materials/reactions.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *next_field(char **cursor) {
    if (!*cursor) return NULL;
    char *start = *cursor;
    char *bar = strchr(start, '|');
    if (bar) { *bar = '\0'; *cursor = bar + 1; } else { *cursor = NULL; }
    return start;
}

int reactions_load(ReactionDB *db, const MatDB *mats, const char *path,
                   char *err, int err_size) {
    db->items = NULL; db->count = 0; db->cap = 0;
    FILE *f = fopen(path, "r");
    if (!f) {
        snprintf(err, err_size, "cannot open reactions file: %s", path);
        return -1;
    }
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        char *cr = strchr(line, '\r');
        if (cr) *cr = '\0';
        if (line[0] == '#' || line[0] == '\0') continue;
        char *cur = line;
        const char *na = next_field(&cur);
        const char *nb = next_field(&cur);
        if (!na || !nb) continue;
        int a = matdb_find(mats, na);
        int b = matdb_find(mats, nb);
        if (a < 0 || b < 0) continue; /* tolerate forward references */
        Reaction r;
        r.a = a; r.b = b;
        const char *s;
        s = next_field(&cur); r.min_temp = s ? (float)atof(s) : 0.0f;
        s = next_field(&cur); r.max_temp = s ? (float)atof(s) : 4000.0f;
        s = next_field(&cur); r.rate = s ? (float)atof(s) : 0.1f;
        s = next_field(&cur); r.energy_kj = s ? (float)atof(s) : 0.0f;
        s = next_field(&cur);
        r.out_a = (!s || strcmp(s, "-") == 0) ? -2 : matdb_find(mats, s);
        s = next_field(&cur);
        r.out_b = (!s || strcmp(s, "-") == 0) ? -2 : matdb_find(mats, s);
        if (db->count == db->cap) {
            db->cap = db->cap ? db->cap * 2 : 32;
            db->items = realloc(db->items, (size_t)db->cap * sizeof(Reaction));
            if (!db->items) { snprintf(err, err_size, "out of memory"); fclose(f); return -1; }
        }
        db->items[db->count++] = r;
    }
    fclose(f);
    return 0;
}

void reactions_free(ReactionDB *db) {
    free(db->items);
    db->items = NULL; db->count = db->cap = 0;
}

int reactions_find(const ReactionDB *db, int a, int b, int *swapped) {
    for (int i = 0; i < db->count; i++) {
        if (db->items[i].a == a && db->items[i].b == b) {
            if (swapped) *swapped = 0;
            return i;
        }
        if (db->items[i].a == b && db->items[i].b == a) {
            if (swapped) *swapped = 1;
            return i;
        }
    }
    return -1;
}
