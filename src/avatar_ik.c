#include "avatar_ik.h"
#include "view_axes.h"
#include <math.h>
#include <stddef.h>

static VrVec3 add(VrVec3 a, VrVec3 b)
{
    return (VrVec3){a.x + b.x, a.y + b.y, a.z + b.z};
}

static VrVec3 scale(VrVec3 v, float k)
{
    return (VrVec3){v.x * k, v.y * k, v.z * k};
}

static VrVec3 subtract(VrVec3 a, VrVec3 b)
{
    return add(a, scale(b, -1));
}

static float dot(VrVec3 a, VrVec3 b)
{
    return a.x*b.x + a.y*b.y + a.z*b.z;
}

static VrVec3 cross(VrVec3 a, VrVec3 b)
{
    return (VrVec3){a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x};
}

static float length(VrVec3 a)
{
    return hypotf(hypotf(a.x, a.y), a.z);
}

static VrVec3 orthogonal(VrVec3 axis)
{
    return cross(axis, fabsf(axis.z) < .8f ? (VrVec3){0,0,1} : (VrVec3){0,1,0});
}

static VrVec3 position(const VrBoneMatrix *m)
{
    return (VrVec3){m->row[0][3], m->row[1][3], m->row[2][3]};
}

typedef struct {
    VrVec3 axis, old_pivot, new_pivot;
    float sine, cosine;
} Shift;

static Shift shift(VrVec3 from, VrVec3 to, VrVec3 source, VrVec3 dest)
{
    float cosine = dot(from, to);
    VrVec3 axis = cross(from, to);
    float sine = length(axis);
    if (sine > .000001f) {
        axis = scale(axis, 1/sine);
        float magnitude = hypotf(sine, cosine);
        sine /= magnitude;
        cosine /= magnitude;
    } else {
        axis = orthogonal(from);
        axis = scale(axis, 1/length(axis));
        sine = 0;
        cosine = cosine < 0 ? -1 : 1;
    }
    return (Shift){axis, source, dest, sine, cosine};
}

static VrVec3 rotate(const Shift *s, VrVec3 v)
{
    return add(add(scale(v, s->cosine), scale(cross(s->axis, v), s->sine)),
        scale(s->axis, dot(s->axis, v) * (1 - s->cosine)));
}

static void apply(VrBoneMatrix *matrix, const Shift *change)
{
    VrVec3 p = add(change->new_pivot, rotate(change, subtract(position(matrix), change->old_pivot)));
    for (int i = 0; i < 3; ++i) {
        VrVec3 basis = {matrix->row[0][i], matrix->row[1][i], matrix->row[2][i]};
        basis = rotate(change, basis);
        matrix->row[0][i] = basis.x;
        matrix->row[1][i] = basis.y;
        matrix->row[2][i] = basis.z;
    }
    matrix->row[0][3] = p.x;
    matrix->row[1][3] = p.y;
    matrix->row[2][3] = p.z;
}

/* Classify before writing so an unsupported skeleton keeps its original pose. */
static bool classify_branches(int branches[], const int parents[], int count,
    const int roots[], int root_count)
{
    for (int i = 0; i < count; ++i) {
        int parent = parents[i];
        if (parent < -1 || parent >= count) return false;
    }
    for (int i = 0; i < count; ++i) {
        int ancestor = i, branch = -1, depth = 0;
        while (ancestor != -1 && depth++ < count) {
            if (branch == -1)
                for (int root = 0; root < root_count; ++root)
                    if (ancestor == roots[root]) branch = root;
            ancestor = parents[ancestor];
        }
        if (ancestor != -1) return false;
        branches[i] = branch;
    }
    return true;
}

static VrVec3 turn_pole(VrVec3 direction, VrVec3 from, VrVec3 to, float blend)
{
    if (blend == 1) return to;
    if (blend == 0) return from;
    /* Rotate about the wrist line. At a half turn, prefer lowering the elbow. */
    VrVec3 tangent = cross(direction, from);
    float sine = dot(tangent, to), cosine = dot(from, to);
    float angle = cosine < 0 && fabsf(sine) <= .000001f ?
        copysignf(3.14159265359f, -tangent.z) : atan2f(sine, cosine);
    angle *= blend;
    return add(scale(from, cosf(angle)), scale(tangent, sinf(angle)));
}

static VrVec3 elbow_pole(VrVec3 direction, VrVec3 upper, VrVec3 outward, float blend)
{
    VrVec3 stock = subtract(upper, scale(direction, dot(upper, direction)));
    VrVec3 tracked = subtract(outward, scale(direction, dot(outward, direction)));
    float stock_length = length(stock), tracked_length = length(tracked);
    /* The projected outward axis reverses as the wrist crosses it. Fade to
       the animated elbow inside that cone before the direction becomes unstable. */
    float outward_length = length(outward);
    float confidence = isfinite(tracked_length) && outward_length > .001f ?
        fmaxf(0, fminf(1, (tracked_length / outward_length - .10f) / .25f)) : 0;
    float stock_confidence = fminf(1, stock_length / (.20f * length(upper)));
    if (stock_length <= .01f) {
        /* Prefer a lowered elbow if the animation supplies no bend direction. */
        stock = subtract((VrVec3){0,0,-1}, scale(direction, -direction.z));
        stock_length = length(stock);
        if (stock_length <= .01f) {
            stock = orthogonal(direction);
            stock_length = length(stock);
        }
    }
    stock = scale(stock, 1/stock_length);
    if (confidence == 0) return stock;
    blend *= confidence*confidence*(3 - 2*confidence);
    if (blend > 0) {
        /* De-emphasize the animated pole before its projection passes through
         * zero, where it can reverse even as the tracked wrist moves smoothly. */
        float stable_stock = stock_confidence*stock_confidence*(3 - 2*stock_confidence);
        float animated_weight = 1 - confidence * (1 - stable_stock);
        blend /= blend + (1 - blend)*animated_weight;
    }
    return turn_pole(direction, stock, scale(tracked, 1/tracked_length), blend);
}

bool vr_arm_apply(VrBoneMatrix bones[], VrBoneMatrix lights[], const int parents[], int count,
    VrArmChain arm, VrVec3 target, VrVec3 outward, float blend, float wrist_twist)
{
    if (count < 3 || count > VR_STUDIO_BONES ||
        arm.upper < 0 || arm.upper >= count || arm.lower < 0 || arm.lower >= count ||
        arm.hand < 0 || arm.hand >= count || !(blend > 0 && blend <= 1) || !isfinite(wrist_twist))
        return false;

    VrVec3 shoulder = position(&bones[arm.upper]), old_elbow = position(&bones[arm.lower]);
    VrVec3 old_wrist = position(&bones[arm.hand]);
    VrVec3 upper = subtract(old_elbow, shoulder), lower = subtract(old_wrist, old_elbow);
    float a = length(upper), b = length(lower);
    if (!(a > .1f && a < 40 && b > .1f && b < 40)) return false;

    const float maximum = a+b-.02f, minimum = fabsf(a-b)+.02f;
    VrVec3 aimed = subtract(target, shoulder), old_aim = subtract(old_wrist, shoulder);
    float reach = length(aimed);
    if (!isfinite(reach)) return false;
    float target_reach = fminf(reach, maximum);
    if (reach > maximum) aimed = scale(aimed, target_reach/reach);
    VrVec3 aim = add(scale(old_aim, 1-blend), scale(aimed, blend));
    float old_reach = length(old_aim);
    float recovery_weight = 0;
    if (blend < 1 && reach > .01f && old_reach > .01f) {
        VrVec3 stock_direction = scale(old_aim, 1/old_reach);
        VrVec3 tracked_direction = scale(aimed, 1/target_reach);
        float opposition = -dot(stock_direction, tracked_direction);
        if (opposition > .90f) {
            /* A straight recovery between opposite wrists crosses the shoulder
             * and briefly leaves the bend direction undefined. Curve around
             * the animated elbow, keeping both endpoints and the reach clamp. */
            float confidence = fminf(1, (opposition - .90f) * 10.f);
            recovery_weight = confidence*confidence*(3 - 2*confidence);
            float curve = 2 * blend * (1 - blend) * recovery_weight * fminf(old_reach, target_reach);
            VrVec3 bend = elbow_pole(stock_direction, upper, outward, 0);
            /* Use the stock side when the wrists are nearly collinear. As the
             * target moves clearly to one side, bend with that movement so
             * the correction cannot cancel the wrist's lateral travel. */
            VrVec3 side = add(tracked_direction, scale(stock_direction, opposition));
            float lateral = length(side);
            if (lateral > .08f) {
                float steer = fminf(1, (lateral - .08f) / .14f);
                bend = turn_pole(stock_direction, bend, scale(side, 1/lateral),
                    steer*steer*(3 - 2*steer));
            }
            aim = add(aim, scale(bend, curve));
        }
    }
    reach = length(aim);
    VrVec3 direction = reach > .00001f ? scale(aim, 1/reach) :
        (old_reach > .00001f ? scale(old_aim, 1/old_reach) : scale(upper, 1/a));
    reach = fmaxf(minimum, fminf(maximum, reach));
    VrVec3 elbow_reference = upper;
    if (recovery_weight > 0) {
        /* Carry the animated bend along the wrist arc. A projection from the
         * original animation would reverse when the arc passes its elbow. */
        Shift recovery = shift(scale(old_aim, 1/old_reach), direction, shoulder, shoulder);
        float angle = atan2f(recovery.sine, recovery.cosine) * recovery_weight;
        recovery.sine = sinf(angle);
        recovery.cosine = cosf(angle);
        elbow_reference = rotate(&recovery, upper);
    }
    VrVec3 pole = elbow_pole(direction, elbow_reference, outward, blend);

    const float along = (a*a - b*b + reach*reach) / (2*reach);
    VrVec3 upper_goal = add(scale(direction, along),
        scale(pole, sqrtf(fmaxf(0, a*a - along*along))));
    VrVec3 lower_goal = subtract(scale(direction, reach), upper_goal);
    VrVec3 elbow = add(shoulder, scale(upper_goal, a/length(upper_goal)));
    Shift changes[2] = {
        shift(scale(upper, 1/a), scale(upper_goal, 1/length(upper_goal)), shoulder, shoulder),
        shift(scale(lower, 1/b), scale(lower_goal, 1/length(lower_goal)), old_elbow, elbow),
    };
    VrVec3 wrist = add(shoulder, scale(direction, reach));
    /* The caller has unwrapped this angle. Wrapping before weighting would
       make a smooth crossing of +/-pi flip a partly blended wrist. */
    float angle = wrist_twist * blend;
    Shift twist = {scale(lower_goal, 1/length(lower_goal)), wrist, wrist, sinf(angle), cosf(angle)};

    int branches[VR_STUDIO_BONES];
    const int roots[] = {arm.upper, arm.lower, arm.hand};
    if (!classify_branches(branches, parents, count, roots, 3)) return false;
    /* Helper bones can sit between the named joints. Each section still
       gets one rigid transform, so its original links keep their lengths. */
    int elbow_parent = parents[arm.lower], wrist_parent = parents[arm.hand];
    if (elbow_parent < 0 || branches[elbow_parent] != 0 ||
        wrist_parent < 0 || branches[wrist_parent] != 1) return false;
    for (int i = 0; i < count; ++i) {
        if (branches[i] == -1) continue;
        const Shift *change = &changes[branches[i] == 0 ? 0 : 1];
        apply(&bones[i], change);
        if (lights && lights != bones) apply(&lights[i], change);
        if (branches[i] == 2 && angle != 0) {
            apply(&bones[i], &twist);
            if (lights && lights != bones) apply(&lights[i], &twist);
        }
    }
    return true;
}

static Shift head_turn(VrVec3 axis, VrVec3 pivot, float angle)
{
    return (Shift){axis, pivot, pivot, sinf(angle), cosf(angle)};
}

static VrVec3 basis_axis(const VrBoneMatrix *bone, unsigned axis)
{
    return (VrVec3){bone->row[0][axis], bone->row[1][axis], bone->row[2][axis]};
}

static bool rigid_basis(const VrBoneMatrix *bone, VrVec3 axes[3])
{
    VrVec3 x = basis_axis(bone, 0), y = basis_axis(bone, 1);
    float size = length(x);
    if (!(size > .01f && isfinite(size))) return false;
    axes[0] = scale(x, 1/size);
    y = subtract(y, scale(axes[0], dot(y, axes[0])));
    size = length(y);
    if (!(size > .01f && isfinite(size))) return false;
    axes[1] = scale(y, 1/size);
    axes[2] = cross(axes[0], axes[1]);
    return dot(axes[2], basis_axis(bone, 2)) > .01f;
}

static void transform_attachment(VrBoneMatrix *bone, const VrBoneMatrix *delta)
{
    VrBoneMatrix result;
    for (unsigned row = 0; row < 3; ++row) {
        for (unsigned col = 0; col < 4; ++col) {
            result.row[row][col] = delta->row[row][0]*bone->row[0][col] +
                delta->row[row][1]*bone->row[1][col] + delta->row[row][2]*bone->row[2][col];
        }
        result.row[row][3] += delta->row[row][3];
    }
    *bone = result;
}

static bool attachment_delta(VrBoneMatrix *delta, const VrAttachmentJoint *joint)
{
    const VrBoneMatrix *before = &joint->before, *after = &joint->after;
    VrVec3 a[3], b[3];
    if (!rigid_basis(before, a) || !rigid_basis(after, b) ||
        !isfinite(length(position(before))) || !isfinite(length(position(after)))) return false;
    const VrVec3 dest_rows[] = {
        {b[0].x, b[1].x, b[2].x}, {b[0].y, b[1].y, b[2].y}, {b[0].z, b[1].z, b[2].z},
    };
    const VrVec3 source_rows[] = {
        {a[0].x, a[1].x, a[2].x}, {a[0].y, a[1].y, a[2].y}, {a[0].z, a[1].z, a[2].z},
    };
    for (unsigned row = 0; row < 3; ++row) {
        VrVec3 rotation = {dot(dest_rows[row], source_rows[0]), dot(dest_rows[row], source_rows[1]),
            dot(dest_rows[row], source_rows[2])};
        delta->row[row][0] = rotation.x;
        delta->row[row][1] = rotation.y;
        delta->row[row][2] = rotation.z;
        delta->row[row][3] = after->row[row][3] - dot(rotation, position(before));
    }
    return true;
}

bool vr_attachment_apply(VrBoneMatrix bones[], VrBoneMatrix lights[], const int parents[], int count,
    const VrAttachmentJoint joints[], unsigned joint_count)
{
    if (count < 1 || count > VR_STUDIO_BONES || joint_count > VR_ATTACHMENT_JOINTS) return false;
    int branch[VR_STUDIO_BONES], order[VR_STUDIO_BONES], stack[VR_STUDIO_BONES];
    for (int i = 0; i < count; ++i) {
        if (parents[i] < -1 || parents[i] >= count) return false;
        branch[i] = -1;
    }
    int ordered = 0;
    bool visited[VR_STUDIO_BONES] = {0};
    for (int i = 0; i < count; ++i) {
        int depth = 0, bone = i;
        while (bone >= 0 && !visited[bone]) {
            if (depth == count) return false;
            stack[depth++] = bone;
            bone = parents[bone];
        }
        while (depth) {
            bone = stack[--depth];
            visited[bone] = true;
            order[ordered++] = bone;
        }
    }

    VrBoneMatrix deltas[VR_ATTACHMENT_JOINTS];
    bool changed = false;
    for (unsigned i = 0; i < joint_count; ++i) {
        int bone = joints[i].bone;
        if (bone >= 0 && bone < count && attachment_delta(&deltas[i], &joints[i])) {
            branch[bone] = i;
            changed = true;
        }
    }
    if (!changed) return false;
    for (int i = 0; i < count; ++i) {
        int bone = order[i], parent = parents[bone];
        int inherited = parent >= 0 ? branch[parent] : -1;
        int own = branch[bone];
        if (own == -1) {
            branch[bone] = inherited;
        } else if (parent >= 0) {
            /* The parent carries this pivot. Rotating about it leaves the link length exact. */
            VrVec3 source = position(&bones[bone]), pivot = source;
            if (inherited != -1) {
                VrBoneMatrix moved = bones[bone];
                transform_attachment(&moved, &deltas[inherited]);
                pivot = position(&moved);
            }
            const float xyz[] = {pivot.x, pivot.y, pivot.z};
            for (int row = 0; row < 3; ++row) {
                float *matrix = deltas[own].row[row];
                matrix[3] = xyz[row] - dot((VrVec3){matrix[0], matrix[1], matrix[2]}, source);
            }
        }
        if (branch[bone] == -1) continue;
        transform_attachment(&bones[bone], &deltas[branch[bone]]);
        if (lights && lights != bones) transform_attachment(&lights[bone], &deltas[branch[bone]]);
    }
    return true;
}

static VrWristRotation rotation_from_axes(const VrVec3 axes[3])
{
    /* Convert a column basis through its largest quaternion component. */
    const VrVec3 x = axes[0], y = axes[1], z = axes[2];
    const float component[] = {1+x.x-y.y-z.z, 1-x.x+y.y-z.z, 1-x.x-y.y+z.z, 1+x.x+y.y+z.z};
    unsigned largest = 0;
    for (unsigned i = 1; i < 4; ++i)
        if (component[i] > component[largest]) largest = i;
    const float v = .5f*sqrtf(component[largest]), d = 4*v;
    switch (largest) {
    case 0: return (VrWristRotation){v, (y.x+x.y)/d, (x.z+z.x)/d, (y.z-z.y)/d};
    case 1: return (VrWristRotation){(y.x+x.y)/d, v, (z.y+y.z)/d, (z.x-x.z)/d};
    case 2: return (VrWristRotation){(x.z+z.x)/d, (z.y+y.z)/d, v, (x.y-y.x)/d};
    default: return (VrWristRotation){(y.z-z.y)/d, (z.x-x.z)/d, (x.y-y.x)/d, v};
    }
}

VrWristRotation vr_wrist_rotation(bool left, float pitch, float yaw, float roll)
{
    float right[3], up[3], forward[3];
    vr_world_view_axes(pitch, yaw, roll, right, up, forward);
    float side = left ? -1 : 1;
    /* Bip01 +X points toward the fingers. Its thumb is toward +Z on the right hand. */
    const VrVec3 axes[] = {{up[0], up[1], up[2]},
        {side*right[0], side*right[1], side*right[2]},
        {side*forward[0], side*forward[1], side*forward[2]}};
    return rotation_from_axes(axes);
}

VrWristRotation vr_wrist_interpolate(VrWristRotation from, VrWristRotation to, float blend)
{
    float sign = from.x*to.x + from.y*to.y + from.z*to.z + from.w*to.w < 0 ? -1.f : 1.f;
    float weight = blend*sign;
    VrWristRotation q = {(1-blend)*from.x + weight*to.x, (1-blend)*from.y + weight*to.y,
        (1-blend)*from.z + weight*to.z, (1-blend)*from.w + weight*to.w};
    float inverse = 1/hypotf(hypotf(q.x, q.y), hypotf(q.z, q.w));
    return (VrWristRotation){q.x*inverse, q.y*inverse, q.z*inverse, q.w*inverse};
}

bool vr_wrist_apply(VrBoneMatrix bones[], VrBoneMatrix lights[], const int parents[], int count,
    int hand, VrWristRotation rotation, float blend)
{
    if (count < 1 || count > VR_STUDIO_BONES || hand < 0 || hand >= count ||
        !(blend > 0 && blend <= 1)) return false;
    VrVec3 axes[3];
    if (!rigid_basis(&bones[hand], axes)) return false;
    VrWristRotation q = vr_wrist_interpolate(rotation_from_axes(axes), rotation, blend);
    VrAttachmentJoint joint = {.bone = hand, .before = bones[hand], .after = bones[hand]};
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    const float rows[3][3] = {
        {1-2*(y*y+z*z), 2*(x*y-z*w), 2*(x*z+y*w)},
        {2*(x*y+z*w), 1-2*(x*x+z*z), 2*(y*z-x*w)},
        {2*(x*z-y*w), 2*(y*z+x*w), 1-2*(x*x+y*y)},
    };
    for (unsigned i = 0; i < 3; ++i)
        for (unsigned j = 0; j < 3; ++j) joint.after.row[i][j] = rows[i][j];
    return vr_attachment_apply(bones, lights, parents, count, &joint, 1);
}

static unsigned head_tilt(Shift turns[3], VrVec3 forward, VrVec3 pivot,
    const VrHeadTilt *tilt, float blend)
{
    if (!tilt || !isfinite(tilt->pitch) || !isfinite(tilt->roll)) return 1;
    forward = rotate(&turns[0], forward);
    float yaw = atan2f(forward.y, forward.x);
    VrVec3 right = {sinf(yaw), -cosf(yaw), 0};
    float elevation = atan2f(forward.z, hypotf(forward.x, forward.y));
    float pitch = fmaxf(-1.04719755f, fminf(1.04719755f, tilt->pitch));
    turns[1] = head_turn(right, pivot, (pitch-elevation)*blend);

    /* Tilt relative to the animated head to keep each model's rest orientation. */
    forward = rotate(&turns[1], forward);
    float roll = fmaxf(-.78539816f, fminf(.78539816f, tilt->roll));
    turns[2] = head_turn(scale(forward, 1/length(forward)), pivot, roll*blend);
    return 3;
}

bool vr_head_apply(VrBoneMatrix bones[], VrBoneMatrix lights[], const int parents[], int count,
    int head, float body_yaw, float tracked_yaw, const VrHeadTilt *tilt, float blend, float tilt_weight)
{
    if (count < 2 || count > VR_STUDIO_BONES || head < 0 || head >= count ||
        parents[head] < 0 || !(blend > 0 && blend <= 1) ||
        !isfinite(body_yaw) || !isfinite(tracked_yaw))
        return false;

    /* The stock Bip01 Head models point their local +Z axis forward. */
    VrVec3 forward = basis_axis(&bones[head], 2);
    float horizontal = hypotf(forward.x, forward.y);
    if (!(horizontal >= .15f) || !isfinite(length(forward))) return false;
    const float pi = 3.14159265359f;
    float relative = remainderf(tracked_yaw - body_yaw, 2*pi);
    const float neck_limit = 1.4835298642f;
    float limited = copysignf(fminf(fabsf(relative), neck_limit), relative);
    /* Near a fully backward heading, blend out the turn to avoid a left/right flip. */
    float coverage = fminf(1, (pi - fabsf(relative)) / .6108652382f);
    float current = atan2f(forward.y, forward.x);
    float angle = remainderf(body_yaw + limited - current, 2*pi) * blend * coverage;
    if (!(tilt_weight > 0)) tilt = NULL;
    if (!tilt && !(fabsf(angle) > .00001f)) return false;

    int branches[VR_STUDIO_BONES];
    if (!classify_branches(branches, parents, count, &head, 1)) return false;
    VrVec3 pivot = position(&bones[head]);
    if (!isfinite(pivot.x) || !isfinite(pivot.y) || !isfinite(pivot.z)) return false;
    Shift turns[3] = {head_turn((VrVec3){0, 0, 1}, pivot, angle)};
    unsigned turn_count = head_tilt(turns, forward, pivot, tilt, blend * tilt_weight);
    for (int i = 0; i < count; ++i) {
        if (branches[i] != 0) continue;
        for (unsigned turn = 0; turn < turn_count; ++turn) {
            if (fabsf(turns[turn].sine) <= .00001f && turns[turn].cosine > 0) continue;
            apply(&bones[i], &turns[turn]);
            if (lights && lights != bones) apply(&lights[i], &turns[turn]);
        }
    }
    return true;
}
