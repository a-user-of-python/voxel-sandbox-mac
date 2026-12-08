#include "render/text.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define GL_GLEXT_PROTOTYPES 1
#include <SDL2/SDL.h>
#if defined(__APPLE__)
#include <OpenGL/gl3.h>
#else
#include <GL/gl.h>
#endif

/* 5x7 font, ASCII 32..95 (lowercase folds to uppercase). Each glyph is
 * 7 rows; each row is 5 bits, bit 4 = leftmost pixel. */
static const unsigned char FONT[64][7] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* space */
    {0x04,0x04,0x04,0x04,0x04,0x00,0x04}, /* ! */
    {0x0A,0x0A,0x0A,0x00,0x00,0x00,0x00}, /* " */
    {0x0A,0x0A,0x1F,0x0A,0x1F,0x0A,0x0A}, /* # */
    {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04}, /* $ */
    {0x18,0x19,0x02,0x04,0x08,0x13,0x03}, /* % */
    {0x0C,0x12,0x14,0x08,0x15,0x12,0x0D}, /* & */
    {0x04,0x04,0x08,0x00,0x00,0x00,0x00}, /* ' */
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02}, /* ( */
    {0x08,0x04,0x02,0x02,0x02,0x04,0x08}, /* ) */
    {0x00,0x04,0x15,0x0E,0x15,0x04,0x00}, /* * */
    {0x00,0x04,0x04,0x1F,0x04,0x04,0x00}, /* + */
    {0x00,0x00,0x00,0x00,0x04,0x04,0x08}, /* , */
    {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, /* - */
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}, /* . */
    {0x01,0x01,0x02,0x04,0x08,0x10,0x10}, /* / */
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, /* 0 */
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, /* 1 */
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, /* 2 */
    {0x0E,0x11,0x01,0x06,0x01,0x11,0x0E}, /* 3 */
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, /* 4 */
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, /* 5 */
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, /* 6 */
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, /* 7 */
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, /* 8 */
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, /* 9 */
    {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}, /* : */
    {0x00,0x0C,0x0C,0x00,0x0C,0x04,0x08}, /* ; */
    {0x02,0x04,0x08,0x10,0x08,0x04,0x02}, /* < */
    {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00}, /* = */
    {0x08,0x04,0x02,0x01,0x02,0x04,0x08}, /* > */
    {0x0E,0x11,0x01,0x02,0x04,0x00,0x04}, /* ? */
    {0x0E,0x11,0x17,0x15,0x17,0x10,0x0F}, /* @ */
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, /* A */
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, /* B */
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, /* C */
    {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, /* D */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, /* E */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, /* F */
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, /* G */
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, /* H */
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, /* I */
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, /* J */
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, /* K */
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, /* L */
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, /* M */
    {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, /* N */
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, /* O */
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, /* P */
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, /* Q */
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, /* R */
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, /* S */
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, /* T */
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, /* U */
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, /* V */
    {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, /* W */
    {0x11,0x0A,0x04,0x04,0x04,0x0A,0x11}, /* X */
    {0x11,0x0A,0x04,0x04,0x04,0x04,0x04}, /* Y */
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, /* Z */
    {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E}, /* [ */
    {0x10,0x10,0x08,0x04,0x02,0x01,0x01}, /* \ */
    {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E}, /* ] */
    {0x04,0x0A,0x11,0x00,0x00,0x00,0x00}, /* ^ */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x1F}, /* _ */
};

typedef struct { float x, y, u, v, r, g, b, a; } UiVert;

#define UI_MAX_VERTS 65536
static UiVert g_verts[UI_MAX_VERTS];
static int g_nverts;
static GLuint g_prog, g_vao, g_vbo, g_tex;
static int g_screen_w, g_screen_h;

static const char *UI_VS =
    "#version 330 core\n"
    "layout(location=0) in vec2 aPos;\n"
    "layout(location=1) in vec2 aUv;\n"
    "layout(location=2) in vec4 aCol;\n"
    "uniform vec2 uScreen;\n"
    "out vec2 vUv; out vec4 vCol;\n"
    "void main(){\n"
    "  vec2 ndc = vec2(aPos.x / uScreen.x * 2.0 - 1.0,\n"
    "                  1.0 - aPos.y / uScreen.y * 2.0);\n"
    "  gl_Position = vec4(ndc, 0.0, 1.0);\n"
    "  vUv = aUv; vCol = aCol;\n"
    "}\n";
static const char *UI_FS =
    "#version 330 core\n"
    "in vec2 vUv; in vec4 vCol;\n"
    "uniform sampler2D uTex;\n"
    "out vec4 frag;\n"
    "void main(){\n"
    "  float t = texture(uTex, vUv).r;\n"
    "  frag = vec4(vCol.rgb, vCol.a * t);\n"
    "}\n";

static GLuint compile_shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        fprintf(stderr, "ui shader error: %s\n", log);
        return 0;
    }
    return s;
}

int ui2d_init(void) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, UI_VS);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, UI_FS);
    if (!vs || !fs) return -1;
    g_prog = glCreateProgram();
    glAttachShader(g_prog, vs);
    glAttachShader(g_prog, fs);
    glLinkProgram(g_prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    /* font atlas: 16x8 glyphs of 6x8 px in a 96x64 texture; glyphs are
     * drawn as solid-white texture where the glyph has ink, so the
     * shader's .r acts as coverage. Solid quads use the space glyph's
     * empty cell inverted: we reserve cell (15,7) as an all-ones block. */
    static unsigned char atlas[64 * 96];
    memset(atlas, 0, sizeof(atlas));
    for (int g = 0; g < 64; g++) {
        int gx = (g % 16) * 6, gy = (g / 16) * 8;
        for (int row = 0; row < 7; row++)
            for (int col = 0; col < 5; col++)
                if (FONT[g][row] & (0x10 >> col))
                    atlas[(gy + row) * 96 + gx + col] = 255;
    }
    for (int y = 56; y < 64; y++)
        for (int x = 90; x < 96; x++) atlas[y * 96 + x] = 255;
    glGenTextures(1, &g_tex);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, 96, 64, 0, GL_RED,
                 GL_UNSIGNED_BYTE, atlas);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGenVertexArrays(1, &g_vao);
    glGenBuffers(1, &g_vbo);
    glBindVertexArray(g_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(g_verts), NULL, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(UiVert),
                          (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(UiVert),
                          (void *)(2 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(UiVert),
                          (void *)(4 * sizeof(float)));
    glBindVertexArray(0); /* leave no VAO bound: passes own their state */
    return 0;
}

void ui2d_shutdown(void) {
    if (g_prog) glDeleteProgram(g_prog);
    if (g_vbo) glDeleteBuffers(1, &g_vbo);
    if (g_vao) glDeleteVertexArrays(1, &g_vao);
    if (g_tex) glDeleteTextures(1, &g_tex);
}

void ui2d_begin(int w, int h) {
    g_screen_w = w;
    g_screen_h = h;
    g_nverts = 0;
}

static void push_vert(float x, float y, float u, float v, UiColor c) {
    if (g_nverts >= UI_MAX_VERTS) return;
    UiVert *vt = &g_verts[g_nverts++];
    vt->x = x; vt->y = y; vt->u = u; vt->v = v;
    vt->r = c.r; vt->g = c.g; vt->b = c.b; vt->a = c.a;
}

static void push_quad(float x, float y, float w, float h,
                      float u0, float v0, float u1, float v1, UiColor c) {
    push_vert(x, y, u0, v0, c);
    push_vert(x + w, y, u1, v0, c);
    push_vert(x + w, y + h, u1, v1, c);
    push_vert(x, y, u0, v0, c);
    push_vert(x + w, y + h, u1, v1, c);
    push_vert(x, y + h, u0, v1, c);
}

void ui2d_quad(float x, float y, float w, float h, UiColor c) {
    /* the reserved all-ones cell: (15,7) in glyph grid */
    float u0 = 90.0f / 96.0f, v0 = 56.0f / 64.0f;
    float u1 = 96.0f / 96.0f, v1 = 64.0f / 64.0f;
    push_quad(x, y, w, h, u0, v0, u1, v1, c);
}

float ui2d_text_width(const char *s, float scale) {
    return (float)strlen(s) * 6.0f * scale;
}

void ui2d_text(float x, float y, float scale, UiColor c, const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    float cx = x;
    for (const char *p = buf; *p; p++) {
        char ch = *p;
        if (ch == '\n') { cx = x; y += 9.0f * scale; continue; }
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
        if (ch < 32 || ch > 95) ch = '?';
        int g = ch - 32;
        float u0 = ((g % 16) * 6) / 96.0f, v0 = ((g / 16) * 8) / 64.0f;
        float u1 = u0 + 5.0f / 96.0f, v1 = v0 + 7.0f / 64.0f;
        push_quad(cx, y, 5.0f * scale, 7.0f * scale, u0, v0, u1, v1, c);
        cx += 6.0f * scale;
    }
}

void ui2d_flush(void) {
    if (g_nverts == 0) return;
    /* This pass must be fully self-contained; v1.0's was not, twice:
     *
     * 1. Back-face culling. render_init() enables GL_CULL_FACE for the
     *    voxel pass, and this shader's Y-flip (window coords -> NDC)
     *    reverses triangle winding, so with culling on, every UI
     *    triangle was classified as a back face and culled: the HUD,
     *    help overlay and menus rendered NOTHING on any platform,
     *    while the 3D scene (correct winding) drew fine.
     * 2. Vertex attrib state. The pointers below used to be set once
     *    in ui2d_init, but the 3D pass wrote its own attrib pointers
     *    into whichever VAO was bound (this one), leaving the UI draw
     *    reading foreign buffers — including a per-frame deleted VBO —
     *    with the UI's vertex count: garbage on some drivers, a
     *    segfault inside the GL driver on others. Re-specifying the
     *    pointers against the UI VBO on every flush makes the draw
     *    depend only on state this function sets itself. */
    GLboolean cull_was = glIsEnabled(GL_CULL_FACE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(g_prog);
    glUniform2f(glGetUniformLocation(g_prog, "uScreen"),
                (float)g_screen_w, (float)g_screen_h);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glUniform1i(glGetUniformLocation(g_prog, "uTex"), 0);
    glBindVertexArray(g_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(UiVert),
                          (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(UiVert),
                          (void *)(2 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(UiVert),
                          (void *)(4 * sizeof(float)));
    glBufferSubData(GL_ARRAY_BUFFER, 0,
                    (GLsizeiptr)(g_nverts * sizeof(UiVert)), g_verts);
    glDrawArrays(GL_TRIANGLES, 0, g_nverts);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    if (cull_was) glEnable(GL_CULL_FACE);
}
