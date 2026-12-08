#include "render/render.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>

#define GL_GLEXT_PROTOTYPES 1
#include <SDL2/SDL.h>
#if defined(__APPLE__)
#include <OpenGL/gl3.h>
#else
#include <GL/gl.h>
#endif

#include "materials/materials.h"
#include "physics/physics.h"
#include "simulation/sim.h"

/* ------------------------------------------------------------------ */
/* shaders                                                             */

static const char *VS =
    "#version 330 core\n"
    "layout(location=0) in vec3 aPos;\n"
    "layout(location=1) in vec4 aCol;\n"
    "uniform mat4 uVP;\n"
    "out vec4 vCol; out float vDist;\n"
    "void main(){\n"
    "  vec4 wp = vec4(aPos, 1.0);\n"
    "  gl_Position = uVP * wp;\n"
    "  vDist = gl_Position.w;\n"
    "  vCol = aCol;\n"
    "}\n";
static const char *FS =
    "#version 330 core\n"
    "in vec4 vCol; in float vDist;\n"
    "uniform vec3 uFogColor;\n"
    "uniform float uFogDensity;\n"
    "out vec4 frag;\n"
    "void main(){\n"
    "  float f = 1.0 - exp(-uFogDensity * uFogDensity * vDist * vDist);\n"
    "  vec3 c = mix(vCol.rgb, uFogColor, clamp(f, 0.0, 1.0));\n"
    "  frag = vec4(c, vCol.a);\n"
    "}\n";
static const char *PTS_VS =
    "#version 330 core\n"
    "layout(location=0) in vec3 aPos;\n"
    "layout(location=1) in vec4 aCol;\n"
    "layout(location=2) in float aSize;\n"
    "uniform mat4 uVP;\n"
    "out vec4 vCol;\n"
    "void main(){\n"
    "  vec4 cs = uVP * vec4(aPos, 1.0);\n"
    "  gl_Position = cs;\n"
    "  gl_PointSize = clamp(aSize * 320.0 / max(cs.w, 0.1), 1.0, 64.0);\n"
    "  vCol = aCol;\n"
    "}\n";
static const char *PTS_FS =
    "#version 330 core\n"
    "in vec4 vCol;\n"
    "out vec4 frag;\n"
    "void main(){ frag = vCol; }\n";

static GLuint g_prog, g_pts_prog;
/* The scene pass owns this VAO and binds it for every scene draw, so
 * its attrib pointers are never written into (or read from) another
 * pass's VAO — the shared-state mixup behind the v1.0 UI defect. */
static GLuint g_scene_vao;
static GLint g_u_vp, g_u_fog, g_u_density, g_pts_u_vp;

static GLuint compile(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        fprintf(stderr, "render shader error: %s\n", log);
        return 0;
    }
    return s;
}

static GLuint link_prog(const char *vs_src, const char *fs_src) {
    GLuint vs = compile(GL_VERTEX_SHADER, vs_src);
    GLuint fs = compile(GL_FRAGMENT_SHADER, fs_src);
    if (!vs || !fs) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    return p;
}

int render_init(void) {
    g_prog = link_prog(VS, FS);
    g_pts_prog = link_prog(PTS_VS, PTS_FS);
    if (!g_prog || !g_pts_prog) return -1;
    g_u_vp = glGetUniformLocation(g_prog, "uVP");
    g_u_fog = glGetUniformLocation(g_prog, "uFogColor");
    g_u_density = glGetUniformLocation(g_prog, "uFogDensity");
    g_pts_u_vp = glGetUniformLocation(g_pts_prog, "uVP");
    glGenVertexArrays(1, &g_scene_vao);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    return 0;
}

void render_shutdown(void) {
    if (g_prog) glDeleteProgram(g_prog);
    if (g_pts_prog) glDeleteProgram(g_pts_prog);
    if (g_scene_vao) glDeleteVertexArrays(1, &g_scene_vao);
}

/* ------------------------------------------------------------------ */
/* mesh building                                                       */

typedef struct { float x, y, z, r, g, b, a; } Vert;

typedef struct {
    Vert *v;
    int n, cap;
} VBuf;

static void vb_push(VBuf *b, Vert vt) {
    if (b->n == b->cap) {
        b->cap = b->cap ? b->cap * 2 : 1024;
        b->v = realloc(b->v, (size_t)b->cap * sizeof(Vert));
    }
    b->v[b->n++] = vt;
}

/* face definitions: normal, and the 4 corners (offsets in voxel units)
 * wound counter-clockwise seen from outside */
static const int FACES[6][4][3] = {
    { {1,0,0},{1,1,0},{1,1,1},{1,0,1} },   /* +x */
    { {0,0,1},{0,1,1},{0,1,0},{0,0,0} },   /* -x */
    { {0,1,0},{0,1,1},{1,1,1},{1,1,0} },   /* +y */
    { {0,0,1},{0,0,0},{1,0,0},{1,0,1} },   /* -y */
    { {0,0,1},{1,0,1},{1,1,1},{0,1,1} },   /* +z */
    { {1,0,0},{0,0,0},{0,1,0},{1,1,0} },   /* -z */
};
static const int DIRS6[6][3] = {
    {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}
};
static const float FACE_SHADE[6] = { 0.78f, 0.78f, 1.0f, 0.52f, 0.66f, 0.66f };
static const float AO_LEVEL[4] = { 0.45f, 0.65f, 0.82f, 1.0f };

static float mat_alpha(const Material *m) {
    if (m->state == MAT_LIQUID) return 0.78f;
    if (m->state == MAT_GAS) return 0.30f;
    return 1.0f;
}

/* A face is drawn when the neighbour does not fully hide it: air, or a
 * non-solid of a different material. */
static int neighbor_hides(Game *g, int self_mat, int nbr_mat) {
    if (nbr_mat == 0) return 0;
    if (nbr_mat == self_mat) {
        const Material *nm = matdb_get(&g->mats, nbr_mat);
        if (nm->state != MAT_SOLID) return 1; /* merged fluid surface */
        return 1;
    }
    const Material *nm = matdb_get(&g->mats, nbr_mat);
    return nm->state == MAT_SOLID;
}

static void heat_glow(float temp, float *r, float *g, float *b) {
    if (temp < 420.0f) return;
    float t = (temp - 420.0f) / 1100.0f;
    if (t > 1) t = 1;
    *r += t * 0.95f;
    *g += t * t * 0.38f;
    *b += t * t * t * 0.10f;
}

static void emit_face(VBuf *buf, Game *g, const Material *m, int damage,
                      float temp, int flags, int face,
                      float ox, float oy, float oz,
                      int (*solid_at)(void *, int, int, int), void *ctx,
                      int vx, int vy, int vz) {
    float base_r = m->r / 255.0f, base_g = m->g / 255.0f,
          base_b = m->b / 255.0f;
    float alpha = mat_alpha(m);
    float dmg_dark = 1.0f - 0.55f * (damage / 255.0f);
    const int *d = DIRS6[face];
    /* per-vertex AO: sample the two edge neighbours + corner in the
     * plane just outside the face */
    Vert quad[4];
    for (int c = 0; c < 4; c++) {
        const int *cnr = FACES[face][c];
        /* axes tangent to the face */
        int ax = face <= 1 ? 1 : 0;         /* first tangent axis */
        int ay = face <= 3 ? 2 : 1;         /* second tangent axis */
        if (face >= 4) { ax = 0; ay = 1; }
        int off[3] = { d[0], d[1], d[2] };
        int s1[3] = { off[0], off[1], off[2] };
        int s2[3] = { off[0], off[1], off[2] };
        int co[3] = { off[0], off[1], off[2] };
        int t1 = cnr[ax] ? 1 : -1, t2 = cnr[ay] ? 1 : -1;
        s1[ax] += t1; co[ax] += t1;
        s2[ay] += t2; co[ay] += t2;
        int o1 = solid_at(ctx, vx + s1[0], vy + s1[1], vz + s1[2]);
        int o2 = solid_at(ctx, vx + s2[0], vy + s2[1], vz + s2[2]);
        int oc = solid_at(ctx, vx + co[0], vy + co[1], vz + co[2]);
        int ao = (o1 && o2) ? 0 : 3 - (o1 + o2 + oc);
        float shade = FACE_SHADE[face] * AO_LEVEL[ao] * dmg_dark;
        float r = base_r * shade, gg = base_g * shade, bb = base_b * shade;
        heat_glow(temp, &r, &gg, &bb);
        if (flags & VX_FLAG_BURNING) { r += 0.55f; gg += 0.18f; }
        Vert vt;
        vt.x = ox + cnr[0] * VOXEL_SIZE;
        vt.y = oy + cnr[1] * VOXEL_SIZE;
        vt.z = oz + cnr[2] * VOXEL_SIZE;
        vt.r = r; vt.g = gg; vt.b = bb; vt.a = alpha;
        quad[c] = vt;
    }
    /* two triangles, counter-clockwise seen from outside */
    vb_push(buf, quad[0]);
    vb_push(buf, quad[1]);
    vb_push(buf, quad[2]);
    vb_push(buf, quad[0]);
    vb_push(buf, quad[2]);
    vb_push(buf, quad[3]);
}

/* --- world chunk meshes ------------------------------------------- */

typedef struct ChunkMesh {
    int cx, cy, cz;
    unsigned built_dirty;
    GLuint vbo_opaque, vbo_transp;
    int n_opaque, n_transp;
    struct ChunkMesh *next;
} ChunkMesh;

static ChunkMesh *g_chunk_meshes;

typedef struct { Game *g; } WorldCtx;
static int world_solid_at(void *ctx, int x, int y, int z) {
    WorldCtx *c = ctx;
    Voxel v = world_get(c->g->world, x, y, z);
    if (v.mat == 0) return 0;
    const Material *m = matdb_get(&c->g->mats, v.mat);
    return m->state == MAT_SOLID || m->state == MAT_POWDER;
}

static void build_chunk_mesh(Game *g, Chunk *ch, VBuf *op, VBuf *tr) {
    WorldCtx ctx = { g };
    int bx = ch->cx * CHUNK_N, by = ch->cy * CHUNK_N, bz = ch->cz * CHUNK_N;
    for (int ly = 0; ly < CHUNK_N; ly++)
    for (int lz = 0; lz < CHUNK_N; lz++)
    for (int lx = 0; lx < CHUNK_N; lx++) {
        Voxel v = ch->v[chunk_index(lx, ly, lz)];
        if (v.mat == 0) continue;
        const Material *m = matdb_get(&g->mats, v.mat);
        int gx = bx + lx, gy = by + ly, gz = bz + lz;
        float temp = temps_get(g->temps, gx, gy, gz);
        VBuf *dst = (m->state == MAT_SOLID || m->state == MAT_POWDER)
                        ? op : tr;
        for (int f = 0; f < 6; f++) {
            int nx = gx + DIRS6[f][0], ny = gy + DIRS6[f][1],
                nz = gz + DIRS6[f][2];
            int nm = world_mat(g->world, nx, ny, nz);
            if (neighbor_hides(g, v.mat, nm)) continue;
            emit_face(dst, g, m, v.damage, temp, v.flags, f,
                      gx * VOXEL_SIZE, gy * VOXEL_SIZE, gz * VOXEL_SIZE,
                      world_solid_at, &ctx, gx, gy, gz);
        }
    }
}

static GLuint upload_vbo(const Vert *v, int n) {
    GLuint b;
    glGenBuffers(1, &b);
    glBindBuffer(GL_ARRAY_BUFFER, b);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(n * sizeof(Vert)), v,
                 GL_STATIC_DRAW);
    return b;
}

static ChunkMesh *find_chunk_mesh(int cx, int cy, int cz, int create) {
    for (ChunkMesh *m = g_chunk_meshes; m; m = m->next)
        if (m->cx == cx && m->cy == cy && m->cz == cz) return m;
    if (!create) return NULL;
    ChunkMesh *m = calloc(1, sizeof(ChunkMesh));
    m->cx = cx; m->cy = cy; m->cz = cz;
    m->built_dirty = 0xFFFFFFFFu;
    m->next = g_chunk_meshes;
    g_chunk_meshes = m;
    return m;
}

static void draw_vbo(GLuint vbo, int n) {
    if (!vbo || n == 0) return;
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vert), (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Vert),
                          (void *)(3 * sizeof(float)));
    glDrawArrays(GL_TRIANGLES, 0, n);
}

/* --- body meshes ---------------------------------------------------- */

typedef struct BodyMesh {
    uint32_t id;
    GLuint vbo;
    int n;
    struct BodyMesh *next;
} BodyMesh;

static BodyMesh *g_body_meshes;

typedef struct { Body *b; } BodyCtx;
static int body_solid_at(void *ctx, int x, int y, int z) {
    BodyCtx *c = ctx;
    return body_voxel_index(c->b, x, y, z) >= 0;
}

static void build_body_mesh(Game *g, Body *b, VBuf *buf) {
    BodyCtx ctx = { b };
    for (int i = 0; i < b->nvox; i++) {
        BodyVoxel *v = &b->vox[i];
        const Material *m = matdb_get(&g->mats, v->mat);
        float ox = voxel_center_coord(v->x) - b->com_local.x - 0.25f;
        float oy = voxel_center_coord(v->y) - b->com_local.y - 0.25f;
        float oz = voxel_center_coord(v->z) - b->com_local.z - 0.25f;
        for (int f = 0; f < 6; f++) {
            int nx = v->x + DIRS6[f][0], ny = v->y + DIRS6[f][1],
                nz = v->z + DIRS6[f][2];
            int ni = body_voxel_index(b, nx, ny, nz);
            if (ni >= 0) {
                const Material *nm = matdb_get(&g->mats, b->vox[ni].mat);
                if (nm->state == MAT_SOLID || nm->state == MAT_POWDER)
                    continue;
            }
            emit_face(buf, g, m, v->damage, v->temp, v->flags, f,
                      ox, oy, oz, body_solid_at, &ctx, v->x, v->y, v->z);
        }
    }
}

static BodyMesh *find_body_mesh(uint32_t id, int create) {
    for (BodyMesh *m = g_body_meshes; m; m = m->next)
        if (m->id == id) return m;
    if (!create) return NULL;
    BodyMesh *m = calloc(1, sizeof(BodyMesh));
    m->id = id;
    m->next = g_body_meshes;
    g_body_meshes = m;
    return m;
}

/* --- particles ------------------------------------------------------- */

typedef struct { float x, y, z, r, g, b, a, size; } PtVert;
static GLuint g_pts_vao, g_pts_vbo;

static void draw_particles(Game *g, const Mat4 *vp) {
    PhysWorld *pw = g->phys;
    int cap = pw->nparts + pw->nprojs + 1;
    PtVert *pts = malloc((size_t)cap * sizeof(PtVert));
    int n = 0;
    for (int i = 0; i < pw->nparts; i++) {
        Particle *p = &pw->parts[i];
        if (p->life <= 0) continue;
        float fade = p->life / p->max_life;
        pts[n].x = p->pos.x; pts[n].y = p->pos.y; pts[n].z = p->pos.z;
        pts[n].r = p->r / 255.0f; pts[n].g = p->g / 255.0f;
        pts[n].b = p->b / 255.0f;
        pts[n].a = p->kind == 1 ? 0.35f * fade : 0.95f;
        pts[n].size = p->size * (p->kind == 1 ? (1.6f - fade) : 1.0f);
        n++;
    }
    for (int i = 0; i < pw->nprojs; i++) {
        Projectile *p = &pw->projs[i];
        if (!p->alive) continue;
        pts[n].x = p->pos.x; pts[n].y = p->pos.y; pts[n].z = p->pos.z;
        pts[n].r = 1.0f; pts[n].g = 0.75f; pts[n].b = 0.3f; pts[n].a = 1.0f;
        pts[n].size = 0.16f;
        n++;
    }
    if (n == 0) { free(pts); return; }
    if (!g_pts_vao) {
        glGenVertexArrays(1, &g_pts_vao);
        glGenBuffers(1, &g_pts_vbo);
    }
    glUseProgram(g_pts_prog);
    glUniformMatrix4fv(g_pts_u_vp, 1, GL_FALSE, vp->m);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(g_pts_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_pts_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(n * sizeof(PtVert)), pts,
                 GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(PtVert), (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(PtVert),
                          (void *)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(PtVert),
                          (void *)(7 * sizeof(float)));
    glDrawArrays(GL_POINTS, 0, n);
    glDisable(GL_BLEND);
    free(pts);
}

/* ------------------------------------------------------------------ */

typedef struct { Chunk *ch; } ChunkCollect;
static Chunk *g_collect[8192];
static int g_ncollect;
static void collect_fn(Chunk *ch, void *ud) {
    (void)ud;
    if (g_ncollect < 8192) g_collect[g_ncollect++] = ch;
}

void render_scene(Game *g, const Mat4 *vp, Vec3 cam_pos, int radius_chunks) {
    glBindVertexArray(g_scene_vao);
    glUseProgram(g_prog);
    glUniformMatrix4fv(g_u_vp, 1, GL_FALSE, vp->m);
    glUniform3f(g_u_fog, 0.62f, 0.74f, 0.88f);
    glUniform1f(g_u_density, 0.0038f);

    int ccx = coord_of_pos(cam_pos.x) / CHUNK_N;
    int ccy = coord_of_pos(cam_pos.y) / CHUNK_N;
    int ccz = coord_of_pos(cam_pos.z) / CHUNK_N;

    /* rebuild a few dirty chunk meshes per frame */
    g_ncollect = 0;
    world_foreach_chunk(g->world, collect_fn, NULL);
    int rebuilds = 0;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < g_ncollect; i++) {
            Chunk *ch = g_collect[i];
            int dx = ch->cx - ccx, dy = ch->cy - ccy, dz = ch->cz - ccz;
            if (dx * dx + dy * dy + dz * dz > radius_chunks * radius_chunks)
                continue;
            ChunkMesh *cm = find_chunk_mesh(ch->cx, ch->cy, ch->cz, 1);
            if (pass == 0) {
                if (cm->built_dirty != ch->dirty && rebuilds < 6) {
                    VBuf op = { 0 }, tr = { 0 };
                    build_chunk_mesh(g, ch, &op, &tr);
                    if (cm->vbo_opaque) glDeleteBuffers(1, &cm->vbo_opaque);
                    if (cm->vbo_transp) glDeleteBuffers(1, &cm->vbo_transp);
                    cm->vbo_opaque = op.n ? upload_vbo(op.v, op.n) : 0;
                    cm->vbo_transp = tr.n ? upload_vbo(tr.v, tr.n) : 0;
                    cm->n_opaque = op.n;
                    cm->n_transp = tr.n;
                    cm->built_dirty = ch->dirty;
                    free(op.v);
                    free(tr.v);
                    rebuilds++;
                }
            } else {
                draw_vbo(cm->vbo_opaque, cm->n_opaque);
            }
        }
    }
    /* bodies */
    for (int i = 0; i < g->phys->nbodies; i++) {
        Body *b = g->phys->bodies[i];
        BodyMesh *bm = find_body_mesh(b->id, 1);
        if (b->dirty_mesh || bm->vbo == 0) {
            VBuf buf = { 0 };
            build_body_mesh(g, b, &buf);
            if (bm->vbo) glDeleteBuffers(1, &bm->vbo);
            bm->vbo = buf.n ? upload_vbo(buf.v, buf.n) : 0;
            bm->n = buf.n;
            free(buf.v);
            b->dirty_mesh = 0;
        }
        Mat4 model = mat4_from_quat_pos(b->rot, b->pos);
        Mat4 mvp = mat4_mul(*vp, model);
        glUniformMatrix4fv(g_u_vp, 1, GL_FALSE, mvp.m);
        draw_vbo(bm->vbo, bm->n);
    }
    glUniformMatrix4fv(g_u_vp, 1, GL_FALSE, vp->m);
    /* transparent world pass */
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    for (int i = 0; i < g_ncollect; i++) {
        Chunk *ch = g_collect[i];
        int dx = ch->cx - ccx, dy = ch->cy - ccy, dz = ch->cz - ccz;
        if (dx * dx + dy * dy + dz * dz > radius_chunks * radius_chunks)
            continue;
        ChunkMesh *cm = find_chunk_mesh(ch->cx, ch->cy, ch->cz, 0);
        if (cm) draw_vbo(cm->vbo_transp, cm->n_transp);
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

    draw_particles(g, vp);
}

void render_box_lines(const Mat4 *vp, Vec3 mn, Vec3 mx,
                      float r, float g, float b, float a) {
    static const int E[12][2] = {
        {0,1},{1,3},{3,2},{2,0},{4,5},{5,7},{7,6},{6,4},
        {0,4},{1,5},{2,6},{3,7}
    };
    Vert lv[24];
    Vec3 c[8] = {
        { mn.x, mn.y, mn.z }, { mx.x, mn.y, mn.z },
        { mn.x, mx.y, mn.z }, { mx.x, mx.y, mn.z },
        { mn.x, mn.y, mx.z }, { mx.x, mn.y, mx.z },
        { mn.x, mx.y, mx.z }, { mx.x, mx.y, mx.z }
    };
    for (int i = 0; i < 12; i++) {
        for (int k = 0; k < 2; k++) {
            Vec3 p = c[E[i][k]];
            lv[i * 2 + k] = (Vert){ p.x, p.y, p.z, r, g, b, a };
        }
    }
    /* persistent VBO (v1.0 created and deleted one per call, leaving
     * the bound VAO referencing a deleted buffer object) */
    static GLuint vbo;
    if (!vbo) glGenBuffers(1, &vbo);
    glBindVertexArray(g_scene_vao);
    glUseProgram(g_prog);
    glUniformMatrix4fv(g_u_vp, 1, GL_FALSE, vp->m);
    glUniform1f(g_u_density, 0.0f);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(lv), lv, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vert), (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Vert),
                          (void *)(3 * sizeof(float)));
    glDisable(GL_DEPTH_TEST);
    glDrawArrays(GL_LINES, 0, 24);
    glEnable(GL_DEPTH_TEST);
    glUniform1f(g_u_density, 0.0038f);
}
