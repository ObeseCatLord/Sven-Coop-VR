#ifndef SVENVR_XR_PROC_H
#define SVENVR_XR_PROC_H

#include <openxr/openxr.h>
#include <stddef.h>
#include <stdbool.h>

static inline bool vr_xr_session_lost(XrResult result)
{
    return result == XR_SESSION_LOSS_PENDING || result == XR_ERROR_SESSION_LOST ||
        result == XR_ERROR_INSTANCE_LOST;
}

static inline XrResult vr_xr_get_proc(XrInstance instance, const char *name, PFN_xrVoidFunction *out)
{
    *out = NULL;
    XrResult result = xrGetInstanceProcAddr(instance, name, out);
    return result == XR_SUCCESS && !*out ? XR_ERROR_FUNCTION_UNSUPPORTED : result;
}

#endif
