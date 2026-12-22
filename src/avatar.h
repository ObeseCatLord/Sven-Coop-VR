#ifndef SVENVR_AVATAR_H
#define SVENVR_AVATAR_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "gameplay_haptics.h"

typedef int (*VrStudioInit)(int version, void **interface, const void *engine);
typedef struct { float origin[3], angles[3]; } VrViewmodelPose;

const void *vr_avatar_prepare_engine(const void *engine, int version, bool monitor_gameplay);
int vr_avatar_active_weapon(void);
/* Bit N is set while Sven's numbered text menu accepts choice N+1. */
unsigned vr_avatar_menu_slots(void);
void vr_avatar_menu_answered(void);
bool vr_avatar_flashlight_on(void);
int vr_avatar_local_flashlight_player(void);
VrGameplayFeedback vr_avatar_take_feedback(void);
void vr_avatar_reset_local_hud(void);
void vr_avatar_init(void);
void vr_avatar_reset(void);
void vr_avatar_poll(bool in_world);
void vr_avatar_begin_stereo_frame(void);
void vr_avatar_end_stereo_frame(void);
/* Returns the connection of any pending unsubscribe, or zero. */
uint32_t vr_avatar_request_viewing(bool viewing);
void vr_avatar_format_pose_status(char *out, size_t size);
void vr_avatar_report_pose_players(void (*print)(const char *));
int vr_avatar_studio_interface(VrStudioInit original, int version, void **interface,
    const void *engine, bool viewmodel);
#ifdef SVENVR_HAVE_WORLD
#include "studio_mesh.h"
const char *vr_avatar_model_name(int index);
void vr_avatar_capture_studio(VrStudioFrame *frame, const void *viewmodel);
#endif
void vr_avatar_bind_viewmodel(const void *engine, int version, bool tracked_stereo);
void vr_avatar_hide_viewmodel(void *entity);
void vr_avatar_set_viewmodel(void *entity, const VrViewmodelPose *pose, bool left_handed);
void vr_avatar_begin_scope_sample(bool enabled);
bool vr_avatar_scope_sample(float center[3], float *diameter);

#endif
