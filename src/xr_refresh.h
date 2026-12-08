#ifndef SVENVR_XR_REFRESH_H
#define SVENVR_XR_REFRESH_H

#include <openxr/openxr.h>

#define SVENVR_REFRESH_ENV "SVENVR_REFRESH_RATE"
enum { VrRefreshReportSize = 192 };

/* Use only on an instance that enabled XR_FB_display_refresh_rate. A rate
 * request is optional and its success does not mean the display switched. */
XrResult vr_xr_refresh_rate(XrInstance instance, XrSession session, const char *setting,
    char report[VrRefreshReportSize]);

#endif
