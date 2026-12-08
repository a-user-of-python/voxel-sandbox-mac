#ifndef VXS_MATERIALS_H
#define VXS_MATERIALS_H

#include <stdint.h>

/* Data-driven material definitions (prompt section 4). Loaded from
 * data/materials.txt; adding a material never requires engine changes.
 * Material id 0 is always "Air" (empty). */

typedef enum {
    MAT_SOLID = 0,
    MAT_LIQUID = 1,
    MAT_GAS = 2,
    MAT_POWDER = 3
} MatState;

typedef struct {
    char name[40];
    char formula[20];
    char category[24];
    uint8_t r, g, b;
    MatState state;
    float density;      /* kg/m^3 */
    float hardness;     /* 0..10, Mohs-like */
    float tensile;      /* MPa */
    float compressive;  /* MPa */
    float shear;        /* MPa */
    float youngs;       /* GPa */
    float brittleness;  /* 0..1 */
    float ductility;    /* 0..1 */
    float therm_cond;   /* W/(m*K) */
    float heat_cap;     /* J/(kg*K) */
    float melt_k;       /* 0 = does not melt */
    float boil_k;       /* 0 = does not boil */
    int melt_to;        /* material id when heated past melt_k, -1 none */
    int boil_to;        /* material id when heated past boil_k, -1 none */
    int freeze_to;      /* reverse of melt_to, resolved at load */
    int condense_to;    /* reverse of boil_to, resolved at load */
    float elec_cond;    /* 0..1 relative electrical conductivity */
    float friction;     /* friction coefficient 0..1.5 */
    float flammability; /* 0..1 */
    float ignition_k;   /* 0 = never ignites */
    float corrosion;    /* 0..1 susceptibility */
    int burn_to;        /* material left after burning out, -1 = air */
    int compress_to;    /* material when compressed by impacts, -1 none */
    float energy_density; /* MJ per voxel released when this material is
                             destroyed while burning/triggered; abstract
                             game value for fictional energy materials,
                             0 for ordinary matter */
} Material;

typedef struct {
    Material *items;
    int count;
    int cap;
} MatDB;

/* Well-known materials the engine logic references by name. Resolved
 * after load; any may be -1 if the data file lacks them. */
typedef struct {
    int air, bedrock, stone, soil, soil_compressed, sand, gravel;
    int wood, glass, water, ice, steam, ash, char_mat, snow;
    int lava; /* molten rock */
} MatRefs;

int matdb_load(MatDB *db, const char *path, char *err, int err_size);
void matdb_free(MatDB *db);
int matdb_find(const MatDB *db, const char *name); /* -1 if absent */
void matdb_resolve_refs(const MatDB *db, MatRefs *refs);
const Material *matdb_get(const MatDB *db, int id);

/* Effective strength (MPa) of a material against a stress kind:
 * 0=tensile 1=compressive 2=shear. */
float mat_strength(const Material *m, int kind);

#endif
