#include "xr_view_size.h"

static bool same_size(XrExtent2Di size, int32_t width, int32_t height)
{
    return size.width == width && size.height == height;
}

int main(void)
{
    XrViewConfigurationView views[2] = {
        {.recommendedImageRectWidth = 1000, .recommendedImageRectHeight = 1200,
            .maxImageRectWidth = 2000, .maxImageRectHeight = 2400},
        {.recommendedImageRectWidth = 1200, .recommendedImageRectHeight = 1300,
            .maxImageRectWidth = 2400, .maxImageRectHeight = 2600},
    };
    XrSystemGraphicsProperties limits = {0};
    XrExtent2Di extents[2];
    const char *defaults[] = {NULL, "", "bogus", "1.25x", "nan", "inf"};
    for (unsigned i = 0; i < sizeof(defaults)/sizeof(*defaults); ++i)
        if (!vr_xr_eye_sizes(views, &limits, defaults[i], extents) ||
            !same_size(extents[0], 1000, 1200) || !same_size(extents[1], 1200, 1300)) return 1;

    if (!vr_xr_eye_sizes(views, &limits, ".75", extents) ||
        !same_size(extents[0], 750, 900) || !same_size(extents[1], 900, 975)) return 2;
    if (!vr_xr_eye_sizes(views, &limits, "0.1", extents) ||
        !same_size(extents[0], 500, 600) || !same_size(extents[1], 600, 650)) return 3;
    if (!vr_xr_eye_sizes(views, &limits, "5", extents) ||
        !same_size(extents[0], 2000, 2400) || !same_size(extents[1], 2400, 2600)) return 4;

    views[1].maxImageRectWidth = 1800;
    if (!vr_xr_eye_sizes(views, &limits, "2", extents) ||
        !same_size(extents[0], 1500, 1800) || !same_size(extents[1], 1800, 1950)) return 5;
    limits.maxSwapchainImageHeight = 1625;
    if (!vr_xr_eye_sizes(views, &limits, "2", extents) ||
        !same_size(extents[0], 1250, 1500) || !same_size(extents[1], 1500, 1625)) return 6;

    views[1].recommendedImageRectHeight = 0;
    if (vr_xr_eye_sizes(views, &limits, "2", extents)) return 7;
    return 0;
}
