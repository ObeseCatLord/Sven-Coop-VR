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
    return sqrtf(dot(a, a));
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
    float cosine = fmaxf(-1, fminf(1, dot(from, to)));
    VrVec3 axis = cross(from, to);
    float sine = length(axis);
    if (sine > .0001f)
        axis = scale(axis, 1/sine);
    else {
        axis = orthogonal(from);
        axis = scale(axis, 1/length(axis));
        sine = 0;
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

bool vr_arm_apply(VrBoneMatrix bones[], VrBoneMatrix lights[], const int parents[], int count,
    VrArmChain arm, VrVec3 target, VrVec3 outward, float blend)
{
    if (count < 3 || count > VR_STUDIO_BONES || arm.upper < 0 || arm.lower <= arm.upper ||
        arm.hand <= arm.lower || arm.hand >= count || parents[arm.lower] != arm.upper ||
        parents[arm.hand] != arm.lower || !(blend > 0 && blend <= 1))
        return false;

    VrVec3 shoulder = position(&bones[arm.upper]), old_elbow = position(&bones[arm.lower]);
    VrVec3 old_wrist = position(&bones[arm.hand]);
    VrVec3 upper = subtract(old_elbow, shoulder), lower = subtract(old_wrist, old_elbow);
    float a = length(upper), b = length(lower);
    VrVec3 aim = subtract(add(old_wrist, scale(subtract(target, old_wrist), blend)), shoulder);
    float reach = length(aim);
    if (!(a > .1f && a < 40 && b > .1f && b < 40 && reach > .01f && reach < 100))
        return false;

    VrVec3 direction = scale(aim, 1/reach);
    reach = fmaxf(fabsf(a-b) + .02f, fminf(a+b-.02f, reach));
    VrVec3 pole = subtract(outward, scale(direction, dot(outward, direction)));
    VrVec3 old_pole = subtract(upper, scale(direction, dot(upper, direction)));
    if (length(old_pole) > .01f)
        pole = add(scale(pole, blend), scale(old_pole, (1-blend)/length(old_pole)));
    float side = length(pole);
    if (!(side > .001f)) {
        pole = orthogonal(direction);
        side = length(pole);
    }
    float along = (a*a - b*b + reach*reach) / (2*reach);
    VrVec3 elbow = add(shoulder, add(scale(direction, along),
        scale(pole, sqrtf(fmaxf(0, a*a - along*along)) / side)));
    VrVec3 wrist = add(shoulder, scale(direction, reach));

    Shift changes[2] = {
        shift(scale(upper, 1/a), scale(subtract(elbow, shoulder), 1/a), shoulder, shoulder),
        shift(scale(lower, 1/b), scale(subtract(wrist, elbow), 1/b), old_elbow, elbow),
    };
    for (int i = arm.upper; i < count; ++i) {
        int ancestor = i;
        while (ancestor >= 0 && ancestor != arm.lower && ancestor != arm.upper) {
            int parent = parents[ancestor];
            ancestor = parent < ancestor ? parent : -1;
        }
        if (ancestor != arm.lower && ancestor != arm.upper) continue;
        const Shift *change = &changes[ancestor == arm.lower];
        apply(&bones[i], change);
        if (lights && lights != bones) apply(&lights[i], change);
    }
    return true;
}
