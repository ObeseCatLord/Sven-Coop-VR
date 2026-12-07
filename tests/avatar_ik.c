#include "avatar_ik.h"
#include <math.h>
#include <string.h>

static VrBoneMatrix at(float x, float y, float z)
{
    return (VrBoneMatrix){{{1,0,0,x}, {0,1,0,y}, {0,0,1,z}}};
}

static float distance(const VrBoneMatrix *a, const VrBoneMatrix *b)
{
    return hypotf(hypotf(a->row[0][3]-b->row[0][3], a->row[1][3]-b->row[1][3]),
        a->row[2][3]-b->row[2][3]);
}

int main(void)
{
    const int parents[] = {-1, 0, 1, 2, 3, 0};
    VrBoneMatrix bones[] = {at(0,0,0), at(0,0,15), at(12,0,15),
        at(22,0,15), at(24,0,15), at(0,0,-15)};
    VrBoneMatrix lights[6], original[6];
    memcpy(lights, bones, sizeof(bones));
    memcpy(original, bones, sizeof(bones));

    if (!vr_arm_apply(bones, lights, parents, 6, (VrArmChain){1,2,3},
            (VrVec3){8,8,26}, (VrVec3){0,1,-.5f}, 1))
        return 1;
    VrBoneMatrix target = at(8,8,26);
    if (distance(&bones[3], &target) > .001f ||
        fabsf(distance(&bones[1], &bones[2])-12) > .001f ||
        fabsf(distance(&bones[2], &bones[3])-10) > .001f ||
        fabsf(distance(&bones[3], &bones[4])-2) > .001f)
        return 2;
    if (memcmp(lights, bones, sizeof(bones)) ||
        memcmp(&bones[0], &original[0], sizeof(*bones)) ||
        memcmp(&bones[5], &original[5], sizeof(*bones)))
        return 3;
    if (vr_arm_apply(bones, lights, parents, 6, (VrArmChain){1,2,5},
            (VrVec3){8,8,26}, (VrVec3){0,1,0}, 1))
        return 4;

    memcpy(bones, original, sizeof(bones));
    if (!vr_arm_apply(bones, NULL, parents, 6, (VrArmChain){1,2,3},
            (VrVec3){-40,0,15}, (VrVec3){1,0,0}, 1))
        return 5;
    float reach = distance(&bones[1], &bones[3]);
    return isfinite(reach) && reach < 22 && reach > 21.95f ? 0 : 6;
}
