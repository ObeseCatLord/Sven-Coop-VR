#ifndef SVENVR_AVATAR_H
#define SVENVR_AVATAR_H

typedef int (*VrStudioInit)(int version, void **interface, const void *engine);

const void *vr_avatar_prepare_engine(const void *engine, int version);
void vr_avatar_init(void);
void vr_avatar_reset(void);
void vr_avatar_poll(void);
int vr_avatar_studio_interface(VrStudioInit original, int version, void **interface,
    const void *engine);

#endif
