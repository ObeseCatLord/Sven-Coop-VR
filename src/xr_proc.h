#ifndef SVENVR_XR_PROC_H
#define SVENVR_XR_PROC_H

#include <openxr/openxr.h>
#include <stddef.h>

static inline XrResult vr_xr_get_proc(XrInstance instance, const char *name, PFN_xrVoidFunction *out)
{
    *out = NULL;
    XrResult result = xrGetInstanceProcAddr(instance, name, out);
    return result == XR_SUCCESS && !*out ? XR_ERROR_FUNCTION_UNSUPPORTED : result;
}

#endif
