#include "avatar_ik.h"
#include <math.h>
#include <stdlib.h>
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

static bool opposing_elbows_blend(void)
{
    const int parents[] = {-1, 0, 1, 2};
    const VrBoneMatrix stock[] = {at(0,0,0), at(4,3,0), at(8,0,0), at(9,0,0)};
    const VrVec3 target = {8,0,0}, outward = {0,-1,0};
    VrBoneMatrix previous = stock[1];
    for (unsigned step = 1; step <= 50; ++step) {
        VrBoneMatrix bones[4];
        memcpy(bones, stock, sizeof(bones));
        if (!vr_arm_apply(bones, NULL, parents, 4, (VrArmChain){0,1,2}, target, outward, step / 50.f, 0) ||
            !(distance(&previous, &bones[1]) < .25f) || distance(&stock[2], &bones[2]) > .0001f ||
            fabsf(distance(&bones[0], &bones[1]) - 5) > .0001f ||
            fabsf(distance(&bones[1], &bones[2]) - 5) > .0001f ||
            fabsf(distance(&bones[2], &bones[3]) - 1) > .0001f)
            return false;
        previous = bones[1];
    }
    return fabsf(previous.row[1][3] + 3) < .0001f;
}

static bool arm_crosses_elbow_pole(void)
{
    const int parents[] = {-1, 0, 1, 2};
    const VrBoneMatrix stock[] = {at(0,0,0), at(3,4,0), at(0,8,0), at(0,9,0)};
    const VrVec3 outward = {0,1,0};
    VrBoneMatrix previous = stock[1];
    for (int step = -120; step <= 120; ++step) {
        VrBoneMatrix bones[4];
        memcpy(bones, stock, sizeof(bones));
        VrVec3 target = {step * .025f, 8, 0};
        VrBoneMatrix wrist = at(target.x, target.y, target.z);
        if (!vr_arm_apply(bones, NULL, parents, 4, (VrArmChain){0,1,2}, target, outward, 1, 0) ||
            (step > -120 && !(distance(&previous, &bones[1]) < .3f)) ||
            distance(&wrist, &bones[2]) > .0001f ||
            fabsf(distance(&bones[0], &bones[1]) - 5) > .0001f ||
            fabsf(distance(&bones[1], &bones[2]) - 5) > .0001f ||
            fabsf(distance(&bones[2], &bones[3]) - 1) > .0001f)
            return false;
        previous = bones[1];
    }
    return true;
}

static bool recovery_around_shoulder(void)
{
    const int parents[] = {-1, 0, 1, 2};
    const VrBoneMatrix stock[] = {at(2048,-400,64), at(2052,-397,64),
        at(2056,-400,64), at(2056,-400,66)};
    const VrVec3 outward = {0,1,-.8f};
    for (int offset = -1; offset <= 1; ++offset) {
        VrVec3 target = {2040, -400 + offset*.25f, 64};
        VrBoneMatrix expected = at(target.x, target.y, target.z);
        VrBoneMatrix previous = stock[1];
        for (unsigned step = 1; step <= 100; ++step) {
            VrBoneMatrix bones[4];
            memcpy(bones, stock, sizeof(bones));
            if (!vr_arm_apply(bones, NULL, parents, 4, (VrArmChain){0,1,2}, target, outward, step/100.f, 0) ||
                distance(&bones[0], &bones[2]) < 3.5f ||
                distance(&previous, &bones[1]) > .4f ||
                fabsf(distance(&bones[0], &bones[1]) - 5) > .0005f ||
                fabsf(distance(&bones[1], &bones[2]) - 5) > .0005f ||
                fabsf(distance(&bones[2], &bones[3]) - 2) > .0005f ||
                (step == 100 && distance(&expected, &bones[2]) > .0005f))
                return false;
            previous = bones[1];
        }
    }
    return true;
}

static bool recovery_against_animated_bend(void)
{
    const int parents[] = {-1, 0, 1, 2};
    for (int degrees = -24; degrees <= 24; ++degrees) {
        if (abs(degrees) < 14) continue;
        float side = degrees < 0 ? -1.f : 1.f;
        const VrBoneMatrix stock[] = {at(0,0,0), at(4,3*side,0), at(8,0,0), at(9,0,0)};
        const VrVec3 outward = {0,-side,-.8f};
        float angle = degrees * .01745329252f;
        VrVec3 target = {-8*cosf(angle), -8*sinf(angle), 0};
        VrBoneMatrix expected = at(target.x, target.y, target.z);
        VrBoneMatrix previous = stock[2], previous_elbow = stock[1];
        for (unsigned step = 1; step <= 200; ++step) {
            VrBoneMatrix bones[4];
            memcpy(bones, stock, sizeof(bones));
            if (!vr_arm_apply(bones, NULL, parents, 4, (VrArmChain){0,1,2}, target, outward, step/200.f, 0) ||
                distance(&bones[0], &bones[2]) < 1.6f ||
                distance(&previous, &bones[2]) > .2f ||
                distance(&previous_elbow, &bones[1]) > .3f ||
                fabsf(distance(&bones[0], &bones[1]) - 5) > .0001f ||
                fabsf(distance(&bones[1], &bones[2]) - 5) > .0001f ||
                fabsf(distance(&bones[2], &bones[3]) - 1) > .0001f ||
                (step == 200 && distance(&expected, &bones[2]) > .0001f))
                return false;
            previous = bones[2];
            previous_elbow = bones[1];
        }
    }
    return true;
}

static int preserves_skeleton(void)
{
    const int parents[] = {-1, 0, 1, 4, 2, 0, 7, 5, 6, 0};
    const VrBoneMatrix stock[] = {at(2048,60,12), at(2048,66,25), at(2057,66,25),
        at(2069,68,25), at(2067,66,25), at(2048,54,25), at(2067,54,25),
        at(2057,54,25), at(2070,53,25), at(2048,60,1)};
    const VrArmChain left = {1,2,4}, right = {5,7,6};
    const VrVec3 goals[] = {{32767,32767,-32768}, {-32768,32767,32767},
        {2048,66,25}, {2030,66.0001f,25}, {2058,61,35}};
    const float blends[] = {.02f, .3f, .6f, 1};
    VrBoneMatrix bones[10], lights[10];

    for (unsigned t = 0; t < sizeof(goals)/sizeof(*goals); ++t) {
        for (unsigned j = 0; j < sizeof(blends)/sizeof(*blends); ++j) {
            memcpy(bones, stock, sizeof(bones));
            memcpy(lights, stock, sizeof(lights));
            VrVec3 mirror = {goals[t].x, 120-goals[t].y, goals[t].z};
            if (!vr_arm_apply(bones, lights, parents, 10, left, goals[t],
                    (VrVec3){0,1,-.8f}, blends[j], 1.57079632679f) ||
                !vr_arm_apply(bones, lights, parents, 10, right, mirror,
                    (VrVec3){0,-1,-.8f}, blends[j], -1.57079632679f))
                return 7;
            if (memcmp(bones, lights, sizeof(bones)) ||
                memcmp(&bones[0], &stock[0], sizeof(*bones)) ||
                memcmp(&bones[9], &stock[9], sizeof(*bones)))
                return 8;
            for (int k = 1; k < 10; ++k) {
                int parent = parents[k];
                float expected = distance(&stock[k], &stock[parent]);
                if (!(fabsf(distance(&bones[k], &bones[parent])-expected) < .001f))
                    return 9;
                for (int col = 0; col < 3; ++col)
                    for (int other = 0; other < 3; ++other) {
                        float dot = 0;
                        for (int row = 0; row < 3; ++row)
                            dot += bones[k].row[row][col] * bones[k].row[row][other];
                        if (!(fabsf(dot-(col == other ? 1 : 0)) < .00001f))
                            return 10;
                    }
            }
        }
    }
    const int malformed[] = {-1, 0, 1, 3, 2, 0, 7, 5, 6, 0};
    memcpy(bones, stock, sizeof(bones));
    if (vr_arm_apply(bones, NULL, malformed, 10, left, goals[0],
            (VrVec3){0,1,0}, 1, 0) || memcmp(bones, stock, sizeof(bones)))
        return 11;
    return 0;
}

static bool arm_with_helper_bones(void)
{
    const int parents[] = {-1, 0, 1, 2, 3, 4, 5, 0};
    const VrBoneMatrix stock[] = {at(0,0,0), at(0,0,6), at(3,1,5), at(8,0,6),
        at(10,-1,5), at(14,0,6), at(15,1,6), at(0,0,12)};
    VrBoneMatrix bones[8], lights[8];
    const VrArmChain arm = {1, 3, 5};
    for (unsigned step = 1; step <= 20; ++step) {
        memcpy(bones, stock, sizeof(bones));
        memcpy(lights, stock, sizeof(lights));
        if (!vr_arm_apply(bones, lights, parents, 8, arm, (VrVec3){40, 13, 20},
                (VrVec3){0, -1, -.8f}, step / 20.f, 1.2f) ||
            memcmp(bones, lights, sizeof(bones)) ||
            memcmp(&bones[7], &stock[7], sizeof(*bones)))
            return false;
        for (unsigned i = 1; i < 8; ++i)
            if (!(fabsf(distance(&bones[i], &bones[parents[i]]) -
                distance(&stock[i], &stock[parents[i]])) < .0005f)) return false;
    }
    if (distance(&bones[5], &stock[5]) < 4 || fabsf(distance(&bones[1], &bones[5]) - 13.98f) > .001f)
        return false;

    int unrelated[] = {-1, 0, 1, 2, 1, 4, 5, 0};
    memcpy(bones, stock, sizeof(bones));
    memcpy(lights, stock, sizeof(lights));
    return !vr_arm_apply(bones, lights, unrelated, 8, arm, (VrVec3){5,8,11},
        (VrVec3){0,-1,0}, 1, 0) &&
        !memcmp(bones, stock, sizeof(bones)) && !memcmp(lights, stock, sizeof(lights));
}

static int head_heading(void)
{
    const int parents[] = {-1, 0, 1, 0};
    const VrBoneMatrix stock[] = {at(0,0,20),
        {{{0,0,1,0}, {0,1,0,0}, {-1,0,0,30}}},
        at(2,0,31), at(0,3,26)};
    VrBoneMatrix bones[4], lights[4];
    memcpy(bones, stock, sizeof(bones));
    memcpy(lights, stock, sizeof(lights));
    if (!vr_head_apply(bones, lights, parents, 4, 1, 0, 1.0471975512f, NULL, .5f, 0) ||
        fabsf(bones[1].row[0][2] - .8660254f) > .0001f ||
        fabsf(bones[1].row[1][2] - .5f) > .0001f ||
        memcmp(bones, lights, sizeof(bones)) ||
        memcmp(&bones[0], &stock[0], sizeof(*bones)) ||
        memcmp(&bones[3], &stock[3], sizeof(*bones)) ||
        distance(&bones[1], &stock[1]) > .0001f ||
        fabsf(distance(&bones[1], &bones[2]) - distance(&stock[1], &stock[2])) > .0001f)
        return 13;

    memcpy(bones, stock, sizeof(bones));
    const int loop[] = {-1, 0, 2, 0};
    if (vr_head_apply(bones, NULL, loop, 4, 1, 0, .5f, NULL, 1, 0) ||
        memcmp(bones, stock, sizeof(bones))) return 14;
    if (vr_head_apply(bones, NULL, parents, 4, 1, 0, 3.14159265359f, NULL, 1, 0) ||
        memcmp(bones, stock, sizeof(bones))) return 15;
    const VrHeadTilt tilt = {.pitch = .5235987756f, .roll = .5235987756f};
    memcpy(lights, stock, sizeof(lights));
    if (!vr_head_apply(bones, lights, parents, 4, 1, 0, 0, &tilt, 1, 1) ||
        fabsf(bones[1].row[2][2] - .5f) > .0001f ||
        fabsf(bones[1].row[1][0] - .5f) > .0001f ||
        distance(&bones[1], &stock[1]) > .0001f ||
        fabsf(distance(&bones[1], &bones[2]) - distance(&stock[1], &stock[2])) > .0001f ||
        memcmp(bones, lights, sizeof(bones))) return 16;
    return 0;
}

static int articulated_attachment(void)
{
    /* A held rig can be shorter than its owner, with any valid bone ordering. */
    const int parents[] = {2, 3, -1, 0, 2, 4};
    const VrBoneMatrix stock[] = {at(1,0,0), at(9,0,0), at(0,0,0), at(6,0,0), at(0,0,8), at(2,0,8)};
    const VrAttachmentJoint joints[] = {
        {0, {{{1,0,0,1}, {0,1,0,0}, {0,0,1,0}}}, {{{0,-1,0,1}, {1,0,0,0}, {0,0,1,0}}}},
        {3, {{{1,0,0,13}, {0,1,0,0}, {0,0,1,0}}}, {{{0,1,0,1}, {-1,0,0,12}, {0,0,1,0}}}},
        {1, {{{1,0,0,23}, {0,1,0,0}, {0,0,1,0}}}, {{{1,0,0,1}, {0,1,0,2}, {0,0,1,0}}}},
        {4, {{{1,0,0,0}, {0,1,0,0}, {0,0,1,16}}}, {{{0,-1,0,0}, {1,0,0,0}, {0,0,1,16}}}},
    };
    VrBoneMatrix bones[6], lights[6];
    memcpy(bones, stock, sizeof(bones));
    memcpy(lights, stock, sizeof(lights));
    if (!vr_attachment_apply(bones, lights, parents, 6, joints, 4) || memcmp(bones, lights, sizeof(bones)) ||
        memcmp(&bones[2], &stock[2], sizeof(*bones)) || bones[3].row[0][3] != 1 ||
        bones[3].row[1][3] != 5 || bones[3].row[2][3] != 0 ||
        bones[1].row[0][3] != 1 || bones[1].row[1][3] != 2 ||
        bones[5].row[0][3] != 0 || bones[5].row[1][3] != 2 || bones[5].row[2][3] != 8)
        return 17;
    for (unsigned i = 0; i < 6; ++i) {
        int parent = parents[i];
        if (parent >= 0 && fabsf(distance(&bones[i], &bones[parent]) -
            distance(&stock[i], &stock[parent])) > .001f) return 18;
    }

    const int broken[] = {3,3,-1,0,2,4};
    memcpy(bones, stock, sizeof(bones));
    if (vr_attachment_apply(bones, NULL, broken, 6, joints, 4) || memcmp(bones, stock, sizeof(bones)))
        return 19;
    return 0;
}

static int wrist_orientation(void)
{
    const int parents[] = {-1, 0, 1, 2, 3};
    const VrBoneMatrix stock[] = {at(0,0,0), at(0,0,15), at(12,0,15), at(22,0,15), at(26,0,15)};
    VrBoneMatrix world[5], light[5];
    const float radians = .01745329252f;
    /* Nearly vertical grip headings on both sides of the yaw wrap still take the short arc. */
    for (unsigned left = 0; left < 2; ++left) {
        memcpy(world, stock, sizeof(world));
        memcpy(light, stock, sizeof(light));
        VrWristRotation before = vr_wrist_rotation(left, -89*radians, 179*radians, 45*radians);
        VrWristRotation after = vr_wrist_rotation(left, -89*radians, -179*radians, 45*radians);
        VrWristRotation between = vr_wrist_interpolate(before, after, .5f);
        if (!vr_wrist_apply(world, light, parents, 5, 3, between, 1) ||
            memcmp(world, light, sizeof(world)) || memcmp(world, stock, 3*sizeof(*world)) ||
            distance(&world[3], &stock[3]) > .0001f ||
            fabsf(distance(&world[4], &world[3]) - 4) > .0001f ||
            fabsf(world[3].row[2][2] - (left ? -.9998477f : .9998477f)) > .0001f)
            return 20;
        float hand_dot = 0;
        for (unsigned row = 0; row < 3; ++row)
            hand_dot += (world[4].row[row][3] - world[3].row[row][3])*world[3].row[row][0];
        if (fabsf(hand_dot - 4) > .0001f) return 21;
    }
    return 0;
}

int main(void)
{
    if (!opposing_elbows_blend()) return 22;
    if (!arm_crosses_elbow_pole()) return 23;
    if (!recovery_against_animated_bend()) return 25;
    if (!recovery_around_shoulder()) return 24;
    const int parents[] = {-1, 0, 1, 2, 3, 0};
    VrBoneMatrix bones[] = {at(0,0,0), at(0,0,15), at(12,0,15),
        at(22,0,15), at(24,0,15), at(0,0,-15)};
    VrBoneMatrix lights[6], original[6];
    memcpy(lights, bones, sizeof(bones));
    memcpy(original, bones, sizeof(bones));

    if (!vr_arm_apply(bones, lights, parents, 6, (VrArmChain){1,2,3},
            (VrVec3){8,8,26}, (VrVec3){0,1,-.5f}, 1, 0))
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
            (VrVec3){8,8,26}, (VrVec3){0,1,0}, 1, 0))
        return 4;

    memcpy(bones, original, sizeof(bones));
    if (!vr_arm_apply(bones, NULL, parents, 6, (VrArmChain){1,2,3},
            (VrVec3){-40,0,15}, (VrVec3){1,0,0}, 1, 0))
        return 5;
    float reach = distance(&bones[1], &bones[3]);
    if (!(isfinite(reach) && reach < 22 && reach > 21.95f)) return 6;
    VrBoneMatrix plain[6];
    memcpy(plain, original, sizeof(plain));
    memcpy(bones, original, sizeof(bones));
    VrArmChain arm = {1,2,3};
    VrVec3 goal = {8,8,26}, pole = {0,1,-.5f};
    if (!vr_arm_apply(plain, NULL, parents, 6, arm, goal, pole, 1, 0) ||
        !vr_arm_apply(bones, NULL, parents, 6, arm, goal, pole, 1, 1.57079632679f) ||
        distance(&bones[3], &plain[3]) > .001f ||
        memcmp(bones, plain, 3*sizeof(*bones)) ||
        memcmp(&bones[3], &plain[3], sizeof(*bones)) == 0 ||
        fabsf(distance(&bones[3], &bones[4])-2) > .001f)
        return 12;
    int result = preserves_skeleton();
    if (!result && !arm_with_helper_bones()) return 24;
    if (!result) result = head_heading();
    if (!result) result = articulated_attachment();
    return result ? result : wrist_orientation();
}
