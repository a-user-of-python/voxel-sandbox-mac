#include "vehicles/components.h"

#include <stdlib.h>
#include <string.h>

#include "core/diag.h"
#include "simulation/sim.h"

const char *const COMP_NAMES[] = {
    "None", "Seat", "Wheel", "Motor", "Thruster", "Wing",
    "Control Surface", "Battery", "Launcher", "Sensor"
};
const int COMP_TYPE_COUNT = 10;

static const Vec3 FACING[6] = {
    { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }
};

float comp_default_param(int type) {
    switch (type) {
        case COMP_WHEEL: return 2600.0f;    /* N of drive force */
        case COMP_MOTOR: return 40.0f;      /* kW delivered to wheels */
        case COMP_THRUSTER: return 3200.0f; /* N of thrust */
        case COMP_WING: return 3.0f;        /* m^2 */
        case COMP_CONTROL: return 1.2f;     /* m^2 */
        case COMP_BATTERY: return 60.0f;    /* kW supplied */
        case COMP_LAUNCHER: return 30.0f;   /* kJ per projectile */
        default: return 0.0f;
    }
}

float comp_power_draw(const Component *c, const ControlState *ctrl) {
    if (c->condition <= 0.02f) return 0.0f;
    switch (c->type) {
        case COMP_WHEEL: return ctrl ? fabsf(ctrl->throttle) * c->param / 1000.0f * 8.0f : 0.0f;
        case COMP_THRUSTER: return ctrl ? fabsf(ctrl->throttle) * c->param / 1000.0f * 6.0f : 0.0f;
        case COMP_LAUNCHER: return 2.0f;
        case COMP_SENSOR: return 0.2f;
        default: return 0.0f;
    }
}

Body *phys_find_seat_body(Game *g) {
    for (int i = 0; i < g->phys->nbodies; i++) {
        Body *b = g->phys->bodies[i];
        for (int j = 0; j < b->ncomp; j++)
            if (b->comps[j].type == COMP_SEAT) return b;
    }
    return NULL;
}

static void apply_force_dt(Body *b, Vec3 force, Vec3 world_point, float dt) {
    body_apply_impulse_at(b, v3_scale(force, dt), world_point);
}

void comps_update(Game *g, Body *b, const ControlState *ctrl, float dt) {
    ControlState zero = { 0, 0, 0, 0, 0, 0, 0 };
    int has_seat = 0;
    for (int i = 0; i < b->ncomp; i++)
        if (b->comps[i].type == COMP_SEAT) has_seat = 1;
    if (!has_seat || !ctrl) ctrl = &zero;

    /* power budget: batteries supply, machines draw (§6, one net/body) */
    float supply = 0, demand = 0, motor_kw = 0, wheel_demand_kw = 0;
    int nwheels = 0;
    for (int i = 0; i < b->ncomp; i++) {
        Component *c = &b->comps[i];
        if (c->condition <= 0.02f) continue;
        if (c->type == COMP_BATTERY) supply += c->param;
        if (c->type == COMP_MOTOR) motor_kw += c->param * c->condition;
        if (c->type == COMP_WHEEL) {
            nwheels++;
            wheel_demand_kw += comp_power_draw(c, ctrl);
        }
        demand += comp_power_draw(c, ctrl);
    }
    float power_factor = 1.0f;
    if (demand > 0.01f)
        power_factor = supply <= 0 ? 0.0f : clampf(supply / demand, 0.0f, 1.0f);
    float motor_factor = 1.0f;
    if (wheel_demand_kw > 0.01f)
        motor_factor = clampf(motor_kw / wheel_demand_kw, 0.0f, 1.0f);

    if (has_seat && ctrl->throttle != 0 && supply <= 0 && b->ncomp > 0) {
        static int warn_cooldown = 0;
        if (warn_cooldown-- <= 0) {
            diag_event("Machine has no battery power: components idle");
            warn_cooldown = 600;
        }
    }

    Vec3 right, up, fwd;
    quat_to_axes(b->rot, &right, &up, &fwd);

    for (int i = 0; i < b->ncomp; i++) {
        Component *c = &b->comps[i];
        if (c->condition <= 0.02f) continue;
        Vec3 wp = body_voxel_world_pos(b, c->voxel);
        Vec3 fdir = quat_rotate(b->rot, FACING[c->facing <= 5 ? c->facing : 0]);
        switch (c->type) {
            case COMP_WHEEL: {
                if (!b->touch[c->voxel]) break;
                Vec3 dir = fwd;
                if (c->param2 > 0.5f && ctrl->steer != 0) {
                    /* steerable wheel: rotate drive dir around body up */
                    float ang = ctrl->steer * 0.55f;
                    float ca = cosf(ang), sa = sinf(ang);
                    dir = v3_add(v3_scale(fwd, ca), v3_scale(right, sa));
                }
                float f = ctrl->throttle * c->param * motor_factor *
                          power_factor * c->condition;
                if (ctrl->brake) f = 0;
                apply_force_dt(b, v3_scale(dir, f), wp, dt);
                /* rolling resistance: a wheel's patch rolls instead of
                 * sliding, so the generic contact friction skips wheel
                 * voxels; this small drag is what the drive force works
                 * against */
                {
                    Vec3 vpw = body_point_velocity(b, wp);
                    float roll = v3_dot(vpw, dir);
                    float wshare = b->mass / (nwheels > 0 ? nwheels : 1);
                    apply_force_dt(b, v3_scale(dir, -roll * wshare * 1.1f),
                                   wp, dt);
                }
                /* lateral grip: kill sideways slip at this wheel */
                Vec3 vp = body_point_velocity(b, wp);
                float lat = v3_dot(vp, right);
                float share = b->mass / (nwheels > 0 ? nwheels : 1);
                float j = -lat * share * 0.45f;
                j = clampf(j, -share * 14.0f, share * 14.0f);
                if (c->param2 > 0.5f) j *= 0.55f; /* steered wheels scrub less */
                body_apply_impulse_at(b, v3_scale(right, j), wp);
                break;
            }
            case COMP_THRUSTER: {
                float th = ctrl->throttle;
                /* waste heat: sustained full thrust overheats the engine,
                 * heat degrades condition, condition degrades thrust —
                 * failure emerges from state, not a script (§11) */
                float heat_in = fabsf(th) * (c->param / 3200.0f) * 55.0f;
                float cool = (c->temperature - AMBIENT_K) * 0.08f + 2.0f;
                c->temperature += (heat_in - cool) * dt;
                if (c->temperature < AMBIENT_K) c->temperature = AMBIENT_K;
                if (c->temperature > 720.0f) {
                    float before = c->condition;
                    c->condition -= (c->temperature - 720.0f) / 720.0f * dt * 0.45f;
                    if (c->condition < 0) c->condition = 0;
                    if (before > 0.05f && c->condition <= 0.05f)
                        diag_event("Thruster overheated and failed (%.0f K)",
                                   c->temperature);
                }
                c->state = c->temperature;
                /* the engine heats its own voxel; heat then conducts
                 * into the airframe through the thermal sim (§8) */
                b->vox[c->voxel].temp = c->temperature;
                float f = th * c->param * c->condition * power_factor;
                apply_force_dt(b, v3_scale(fdir, f), wp, dt);
                break;
            }
            case COMP_WING:
            case COMP_CONTROL: {
                Vec3 vp = body_point_velocity(b, wp);
                float speed = v3_len(vp);
                if (speed < 0.6f) break;
                Vec3 vhat = v3_scale(vp, 1.0f / speed);
                Vec3 normal = fdir; /* wing surface normal (facing) */
                float sin_a = clampf(v3_dot(v3_neg(vhat), normal), -1.0f, 1.0f);
                float alpha = asinf(sin_a);
                float cl = 3.0f * sinf(alpha) * cosf(alpha);
                if (c->type == COMP_CONTROL) {
                    float defl = (c->param2 < 0.5f) ? ctrl->pitch
                                 : (c->param2 < 1.5f) ? ctrl->roll : ctrl->yaw;
                    /* Pitch channel follows the pilot convention
                     * (positive input = nose up): an elevator at the
                     * tail must push the tail DOWN to raise the nose,
                     * so its lift increment is negative. Roll/yaw
                     * surfaces add lift on their own side; the torque
                     * emerges from their position on the airframe. */
                    cl += (c->param2 < 0.5f ? -defl : defl) * 1.1f;
                }
                float area = c->param;
                float q = 0.5f * 1.225f * speed * speed * area;
                Vec3 lift_dir = v3_sub(normal, v3_scale(vhat, v3_dot(normal, vhat)));
                float ll = v3_len(lift_dir);
                if (ll > 1e-5f) {
                    lift_dir = v3_scale(lift_dir, 1.0f / ll);
                    apply_force_dt(b, v3_scale(lift_dir, q * cl * c->condition), wp, dt);
                }
                float cd = 0.02f + 1.3f * sin_a * sin_a;
                apply_force_dt(b, v3_scale(vhat, -q * cd), wp, dt);
                break;
            }
            case COMP_LAUNCHER: {
                c->state -= dt;
                if (ctrl->fire && c->state <= 0 && supply > 0) {
                    Vec3 origin = v3_add(wp, v3_scale(fdir, 0.9f));
                    phys_fire_projectile(g, origin, fdir, 65.0f, c->param);
                    c->state = c->param2 > 0.05f ? c->param2 : 0.8f;
                    diag_event("Launcher fired (%.0f kJ)", c->param);
                }
                break;
            }
            case COMP_SENSOR: {
                c->state = v3_len(b->vel);
                break;
            }
            default:
                break;
        }
    }
}
