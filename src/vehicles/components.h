#ifndef VXS_COMPONENTS_H
#define VXS_COMPONENTS_H

#include "physics/physics.h"

/* Functional components (prompt sections 5, 6, 11). Components are
 * attached to body voxels and act on their body through the shared
 * physics path — forces are applied at the component's real position,
 * so torque, structural damage and failure all emerge naturally. */

/* Player/test control input for the possessed body. */
typedef struct ControlState {
    float throttle; /* -1..1 drive / collective thrust */
    float steer;    /* -1..1 */
    float pitch;    /* -1..1 */
    float roll;     /* -1..1 */
    float yaw;      /* -1..1 */
    int brake;
    int fire;
} ControlState;

extern const char *const COMP_NAMES[];
extern const int COMP_TYPE_COUNT;

/* Default param for a component type (used by the build UI). */
float comp_default_param(int type);
/* Power draw in kW when active (batteries supply, others draw). */
float comp_power_draw(const Component *c, const ControlState *ctrl);

/* Per-step component behaviour for one body. Called by phys_step before
 * integration; uses Body.touch flags from the previous step. */
void comps_update(Game *g, Body *b, const ControlState *ctrl, float dt);

/* The body a player would control: the one with a seat. NULL if none. */
Body *phys_find_seat_body(Game *g);

#endif
