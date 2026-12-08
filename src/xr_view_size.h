#ifndef SVEN_VR_XR_VIEW_SIZE_H
#define SVEN_VR_XR_VIEW_SIZE_H

#include <math.h>
#include <openxr/openxr.h>
#include <stdbool.h>
#include <stdlib.h>

#define VR_EYE_SCALE_ENV "SVENVR_EYE_SCALE"

/* Apply Lambda1VR's scale range. A shared cap preserves the view proportions
 * when one eye or dimension reaches the runtime's maximum. */
static inline bool vr_xr_eye_sizes(const XrViewConfigurationView views[2],
    const XrSystemGraphicsProperties *graphics, const char *setting, XrExtent2Di extents[2])
{
    double scale = 1;
    if (setting && *setting) {
        char *end;
        double value = strtod(setting, &end);
        if (end != setting && !*end && isfinite(value))
            scale = value < .5 ? .5 : value > 2 ? 2 : value;
    }

    const uint32_t recommended[2][2] = {
        {views[0].recommendedImageRectWidth, views[0].recommendedImageRectHeight},
        {views[1].recommendedImageRectWidth, views[1].recommendedImageRectHeight},
    };
    const uint32_t view_limits[2][2] = {
        {views[0].maxImageRectWidth, views[0].maxImageRectHeight},
        {views[1].maxImageRectWidth, views[1].maxImageRectHeight},
    };
    const uint32_t system_limits[2] = {
        graphics->maxSwapchainImageWidth, graphics->maxSwapchainImageHeight
    };
    uint32_t limits[2][2];
    for (unsigned eye = 0; eye < 2; ++eye) {
        for (unsigned axis = 0; axis < 2; ++axis) {
            uint32_t limit = view_limits[eye][axis];
            if (!recommended[eye][axis] || !limit) return false;
            if (system_limits[axis] && system_limits[axis] < limit)
                limit = system_limits[axis];
            if (limit > INT32_MAX) limit = INT32_MAX;
            limits[eye][axis] = limit;
            double allowed = (double)limit / recommended[eye][axis];
            if (allowed < scale) scale = allowed;
        }
    }

    for (unsigned eye = 0; eye < 2; ++eye) {
        int32_t size[2];
        for (unsigned axis = 0; axis < 2; ++axis) {
            double dimension = recommended[eye][axis] * scale;
            size[axis] = dimension > limits[eye][axis] ? (int32_t)limits[eye][axis] :
                dimension < 1 ? 1 : (int32_t)dimension;
        }
        extents[eye] = (XrExtent2Di){size[0], size[1]};
    }
    return true;
}

#endif
