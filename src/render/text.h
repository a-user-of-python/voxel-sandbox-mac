#ifndef VXS_TEXT_H
#define VXS_TEXT_H

/* Minimal immediate-mode 2D rendering for the HUD and menus: coloured
 * quads and text in a hand-authored 5x7 pixel font (uppercase; the UI
 * is written in uppercase). Everything is batched into one dynamic
 * buffer per frame and drawn with a single ortho pass after the 3D
 * scene. No external font dependency. */

typedef struct { float r, g, b, a; } UiColor;

#define UI_WHITE  (UiColor){ 1, 1, 1, 1 }
#define UI_BLACK  (UiColor){ 0, 0, 0, 1 }
#define UI_DIM    (UiColor){ 0.62f, 0.66f, 0.72f, 1 }
#define UI_ACCENT (UiColor){ 0.35f, 0.75f, 1.0f, 1 }
#define UI_WARN   (UiColor){ 1.0f, 0.55f, 0.35f, 1 }
#define UI_PANEL  (UiColor){ 0.07f, 0.09f, 0.12f, 0.88f }
#define UI_PANEL2 (UiColor){ 0.13f, 0.16f, 0.21f, 0.95f }

int ui2d_init(void);
void ui2d_shutdown(void);
/* Call once per frame before queuing quads/text. w/h are pixels. */
void ui2d_begin(int w, int h);
void ui2d_quad(float x, float y, float w, float h, UiColor c);
void ui2d_text(float x, float y, float scale, UiColor c, const char *fmt, ...);
/* width in pixels of a string at the given scale */
float ui2d_text_width(const char *s, float scale);
void ui2d_flush(void);

#endif
