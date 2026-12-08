#include "materials/materials.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* materials.txt format: one material per line, pipe-separated, fields:
 * name|formula|category|state|r,g,b|density|hardness|tensile|compressive|
 * shear|youngs|brittleness|ductility|therm_cond|heat_cap|melt_k|boil_k|
 * melt_to|boil_to|elec_cond|friction|flammability|ignition_k|corrosion|
 * burn_to|compress_to|energy_density
 * Lines starting with # are comments. Trailing fields may be omitted and
 * take the defaults below. melt_to/boil_to/burn_to/compress_to are names,
 * resolved to ids after the whole file is read ("-" or empty = none). */

static void set_defaults(Material *m) {
    memset(m, 0, sizeof(*m));
    m->state = MAT_SOLID;
    m->r = m->g = m->b = 200;
    m->density = 1000.0f;
    m->hardness = 5.0f;
    m->tensile = m->compressive = m->shear = 50.0f;
    m->youngs = 10.0f;
    m->brittleness = 0.5f;
    m->ductility = 0.5f;
    m->therm_cond = 1.0f;
    m->heat_cap = 800.0f;
    m->melt_to = m->boil_to = m->freeze_to = m->condense_to = -1;
    m->burn_to = m->compress_to = -1;
    m->elec_cond = 0.0f;
    m->friction = 0.6f;
}

static char *next_field(char **cursor) {
    if (!*cursor) return NULL;
    char *start = *cursor;
    char *bar = strchr(start, '|');
    if (bar) {
        *bar = '\0';
        *cursor = bar + 1;
    } else {
        *cursor = NULL;
    }
    return start;
}

static float ffield(char **cursor, float dflt) {
    char *f = next_field(cursor);
    if (!f || !*f) return dflt;
    return (float)atof(f);
}

static const char *sfield(char **cursor) {
    char *f = next_field(cursor);
    return f ? f : "";
}

static void copy_str(char *dst, size_t cap, const char *src) {
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

int matdb_find(const MatDB *db, const char *name) {
    for (int i = 0; i < db->count; i++)
        if (strcmp(db->items[i].name, name) == 0) return i;
    return -1;
}

const Material *matdb_get(const MatDB *db, int id) {
    if (id < 0 || id >= db->count) return &db->items[0];
    return &db->items[id];
}

float mat_strength(const Material *m, int kind) {
    switch (kind) {
        case 0: return m->tensile;
        case 1: return m->compressive;
        default: return m->shear;
    }
}

typedef struct { int id; char melt[40], boil[40], burn[40], compress[40]; } Pending;

int matdb_load(MatDB *db, const char *path, char *err, int err_size) {
    db->items = NULL; db->count = 0; db->cap = 0;
    FILE *f = fopen(path, "r");
    if (!f) {
        snprintf(err, err_size, "cannot open materials file: %s", path);
        return -1;
    }
    Pending *pending = NULL;
    int npending = 0, cappending = 0;
    char line[1024];
    int lineno = 0;
    while (fgets(line, sizeof(line), f)) {
        lineno++;
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        char *cr = strchr(line, '\r');
        if (cr) *cr = '\0';
        if (line[0] == '#' || line[0] == '\0') continue;
        Material m;
        set_defaults(&m);
        char *cur = line;
        copy_str(m.name, sizeof(m.name), sfield(&cur));
        copy_str(m.formula, sizeof(m.formula), sfield(&cur));
        copy_str(m.category, sizeof(m.category), sfield(&cur));
        const char *st = sfield(&cur);
        if (strcmp(st, "liquid") == 0) m.state = MAT_LIQUID;
        else if (strcmp(st, "gas") == 0) m.state = MAT_GAS;
        else if (strcmp(st, "powder") == 0) m.state = MAT_POWDER;
        else m.state = MAT_SOLID;
        const char *col = sfield(&cur);
        int r = 200, g = 200, b = 200;
        if (sscanf(col, "%d,%d,%d", &r, &g, &b) == 3) {
            m.r = (uint8_t)r; m.g = (uint8_t)g; m.b = (uint8_t)b;
        }
        m.density = ffield(&cur, m.density);
        m.hardness = ffield(&cur, m.hardness);
        m.tensile = ffield(&cur, m.tensile);
        m.compressive = ffield(&cur, m.compressive);
        m.shear = ffield(&cur, m.shear);
        m.youngs = ffield(&cur, m.youngs);
        m.brittleness = ffield(&cur, m.brittleness);
        m.ductility = ffield(&cur, m.ductility);
        m.therm_cond = ffield(&cur, m.therm_cond);
        m.heat_cap = ffield(&cur, m.heat_cap);
        m.melt_k = ffield(&cur, 0.0f);
        m.boil_k = ffield(&cur, 0.0f);
        const char *melt_name = sfield(&cur);
        const char *boil_name = sfield(&cur);
        m.elec_cond = ffield(&cur, 0.0f);
        m.friction = ffield(&cur, 0.6f);
        m.flammability = ffield(&cur, 0.0f);
        m.ignition_k = ffield(&cur, 0.0f);
        m.corrosion = ffield(&cur, 0.0f);
        const char *burn_name = sfield(&cur);
        const char *compress_name = sfield(&cur);
        m.energy_density = ffield(&cur, 0.0f);

        if (db->count == db->cap) {
            db->cap = db->cap ? db->cap * 2 : 64;
            db->items = realloc(db->items, (size_t)db->cap * sizeof(Material));
            if (!db->items) { snprintf(err, err_size, "out of memory"); fclose(f); return -1; }
        }
        int id = db->count;
        db->items[db->count++] = m;
        if (npending == cappending) {
            cappending = cappending ? cappending * 2 : 64;
            pending = realloc(pending, (size_t)cappending * sizeof(Pending));
        }
        Pending *p = &pending[npending++];
        p->id = id;
        copy_str(p->melt, sizeof(p->melt), melt_name);
        copy_str(p->boil, sizeof(p->boil), boil_name);
        copy_str(p->burn, sizeof(p->burn), burn_name);
        copy_str(p->compress, sizeof(p->compress), compress_name);
        (void)lineno;
    }
    fclose(f);
    if (db->count == 0) {
        snprintf(err, err_size, "no materials parsed from %s", path);
        return -1;
    }
    for (int i = 0; i < npending; i++) {
        Pending *p = &pending[i];
        Material *m = &db->items[p->id];
        if (p->melt[0] && strcmp(p->melt, "-") != 0) m->melt_to = matdb_find(db, p->melt);
        if (p->boil[0] && strcmp(p->boil, "-") != 0) m->boil_to = matdb_find(db, p->boil);
        if (p->burn[0] && strcmp(p->burn, "-") != 0) m->burn_to = matdb_find(db, p->burn);
        if (p->compress[0] && strcmp(p->compress, "-") != 0) m->compress_to = matdb_find(db, p->compress);
        if (m->melt_to >= 0) db->items[m->melt_to].freeze_to = p->id;
        if (m->boil_to >= 0) db->items[m->boil_to].condense_to = p->id;
    }
    free(pending);
    return 0;
}

void matdb_free(MatDB *db) {
    free(db->items);
    db->items = NULL; db->count = db->cap = 0;
}

void matdb_resolve_refs(const MatDB *db, MatRefs *refs) {
    refs->air = 0;
    refs->bedrock = matdb_find(db, "Bedrock");
    refs->stone = matdb_find(db, "Stone");
    refs->soil = matdb_find(db, "Soil");
    refs->soil_compressed = matdb_find(db, "Compressed Soil");
    refs->sand = matdb_find(db, "Sand");
    refs->gravel = matdb_find(db, "Gravel");
    refs->wood = matdb_find(db, "Wood");
    refs->glass = matdb_find(db, "Glass");
    refs->water = matdb_find(db, "Water");
    refs->ice = matdb_find(db, "Ice");
    refs->steam = matdb_find(db, "Steam");
    refs->ash = matdb_find(db, "Ash");
    refs->char_mat = matdb_find(db, "Char");
    refs->snow = matdb_find(db, "Snow");
    refs->lava = matdb_find(db, "Molten Rock");
}
