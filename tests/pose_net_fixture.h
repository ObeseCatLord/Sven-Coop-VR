#ifndef SVENVR_TEST_POSE_NET_FIXTURE_H
#define SVENVR_TEST_POSE_NET_FIXTURE_H

#include <stdint.h>

typedef struct {
    int type;
    unsigned char ip[4], unused[16];
    uint32_t steam_id_low, steam_id_high;
    unsigned char padding[2];
    uint16_t port;
} TestAddress;

typedef struct {
    int connected;
    TestAddress local, remote;
    unsigned char remaining[64];
} TestStatus;

typedef struct {
    void (*init)(void);
    void (*status)(TestStatus *);
} TestNetApi;

typedef struct {
    void *prefix[86];
    const TestNetApi *net;
    void *middle[10];
    int (*send)(const char *);
} TestPoseEngine;

#endif
