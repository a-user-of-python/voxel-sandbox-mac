#ifndef VXS_RENDER_H
#define VXS_RENDER_H

#include "core/game.h"
#include "core/vecmath.h"

/* OpenGL 3.3 voxel renderer: per-chunk meshes with face culling,
 * per-vertex ambient occlusion, directional face shading, damage
 * darkening and heat glow; rigid bodies meshed per body; debris and
 * projectiles as points. Transparent materials (liquids, gases) go to
 * a second pass. No dynamic shadow maps (documented limitation). */

int render_init(void);
void render_shutdown(void);

/* Draw the world + bodies + particles. vp is the view-projection
 * matrix; cam_pos drives the mesh-build radius and fog. */
void render_scene(Game *g, const Mat4 *vp, Vec3 cam_pos, int radius_chunks);

/* Wireframe box in world space (selection highlight). */
void render_box_lines(const Mat4 *vp, Vec3 mn, Vec3 mx,
                      float r, float g, float b, float a);

#endif
