#include "avatar_ik.h"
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
static bool arm_branches(int branches[], const int parents[], int count, VrArmChain arm)
{
    for (int i = 0; i < count; ++i) {
        int parent = parents[i];
        if (parent < -1 || parent >= count) return false;
    }
    for (int i = 0; i < count; ++i) {
        int ancestor = i, branch = -1, depth = 0;
        while (ancestor != -1 && depth++ < count) {
            if (branch == -1) {
                if (ancestor == arm.hand) branch = 2;
                if (ancestor == arm.lower) branch = 1;
                if (ancestor == arm.upper) branch = 0;
            }
            ancestor = parents[ancestor];
        }
        if (ancestor != -1) return false;
        branches[i] = branch;
    }
    return true;
}

bool vr_arm_apply(VrBoneMatrix bones[], VrBoneMatrix lights[], const int parents[], int count,
    VrArmChain arm, VrVec3 target, VrVec3 outward, float blend, float wrist_twist)
{
    if (count < 3 || count > VR_STUDIO_BONES ||
        arm.upper < 0 || arm.upper >= count || arm.lower < 0 || arm.lower >= count ||
        arm.hand < 0 || arm.hand >= count || parents[arm.lower] != arm.upper ||
        parents[arm.hand] != arm.lower || !(blend > 0 && blend <= 1) || !isfinite(wrist_twist))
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
    if (reach > maximum) aimed = scale(aimed, maximum/reach);
    VrVec3 aim = add(scale(old_aim, 1-blend), scale(aimed, blend));
    reach = length(aim);
    float old_reach = length(old_aim);
    VrVec3 direction = reach > .00001f ? scale(aim, 1/reach) :
        (old_reach > .00001f ? scale(old_aim, 1/old_reach) : scale(upper, 1/a));
    reach = fmaxf(minimum, fminf(maximum, reach));
    VrVec3 pole = subtract(outward, scale(direction, dot(outward, direction)));
    VrVec3 old_pole = subtract(upper, scale(direction, dot(upper, direction)));
    if (length(old_pole) > .01f)
        pole = add(scale(pole, blend), scale(old_pole, (1-blend)/length(old_pole)));
    float side = length(pole);
    if (!(side > .001f && isfinite(side))) {
        pole = orthogonal(direction);
        side = length(pole);
    }

    const float along = (a*a - b*b + reach*reach) / (2*reach);
    VrVec3 upper_goal = add(scale(direction, along),
        scale(pole, sqrtf(fmaxf(0, a*a - along*along)) / side));
    VrVec3 lower_goal = subtract(scale(direction, reach), upper_goal);
    VrVec3 elbow = add(shoulder, scale(upper_goal, a/length(upper_goal)));
    Shift changes[2] = {
        shift(scale(upper, 1/a), scale(upper_goal, 1/length(upper_goal)), shoulder, shoulder),
        shift(scale(lower, 1/b), scale(lower_goal, 1/length(lower_goal)), old_elbow, elbow),
    };
    VrVec3 wrist = add(shoulder, scale(direction, reach));
    float angle = remainderf(wrist_twist, 6.28318530718f) * blend;
    Shift twist = {scale(lower_goal, 1/length(lower_goal)), wrist, wrist, sinf(angle), cosf(angle)};

    int branches[VR_STUDIO_BONES];
    if (!arm_branches(branches, parents, count, arm)) return false;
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
