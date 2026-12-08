#include "xr_refresh.h"
#include "xr_proc.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static XrResult request_refresh(XrInstance instance, XrSession session, float preferred, float *selected)
{
    PFN_xrVoidFunction function;
    XrResult result = vr_xr_get_proc(instance, "xrEnumerateDisplayRefreshRatesFB", &function);
    if (result != XR_SUCCESS) return result;
    PFN_xrEnumerateDisplayRefreshRatesFB enumerate = (PFN_xrEnumerateDisplayRefreshRatesFB)function;
    uint32_t count = 0;
    result = enumerate(session, 0, &count, NULL);
    if (result != XR_SUCCESS) return result;
    if (!count) return XR_ERROR_DISPLAY_REFRESH_RATE_UNSUPPORTED_FB;

    float *rates = calloc(count, sizeof(*rates));
    if (!rates) return XR_ERROR_OUT_OF_MEMORY;
    uint32_t written = 0;
    result = enumerate(session, count, &written, rates);
    float nearest = 0, difference = .05f;
    if (result == XR_SUCCESS && written > count) result = XR_ERROR_RUNTIME_FAILURE;
    for (uint32_t i = 0; result == XR_SUCCESS && i < written; ++i) {
        float distance = fabsf(rates[i] - preferred);
        if (rates[i] > 0 && distance < difference) {
            nearest = rates[i];
            difference = distance;
        }
    }
    free(rates);
    if (result != XR_SUCCESS) return result;
    if (!nearest) return XR_ERROR_DISPLAY_REFRESH_RATE_UNSUPPORTED_FB;
    result = vr_xr_get_proc(instance, "xrRequestDisplayRefreshRateFB", &function);
    if (result != XR_SUCCESS) return result;
    PFN_xrRequestDisplayRefreshRateFB request = (PFN_xrRequestDisplayRefreshRateFB)function;
    *selected = nearest;
    return request(session, nearest);
}

XrResult vr_xr_refresh_rate(XrInstance instance, XrSession session, const char *setting,
    char report[VrRefreshReportSize])
{
    PFN_xrVoidFunction function;
    XrResult result = vr_xr_get_proc(instance, "xrGetDisplayRefreshRateFB", &function);
    float current = 0;
    if (result == XR_SUCCESS) {
        PFN_xrGetDisplayRefreshRateFB get = (PFN_xrGetDisplayRefreshRateFB)function;
        result = get(session, &current);
    }
    if (result != XR_SUCCESS || !isfinite(current) || current <= 0) {
        if (result == XR_SUCCESS) result = XR_ERROR_RUNTIME_FAILURE;
        snprintf(report, VrRefreshReportSize, "OpenXR display refresh rate unavailable (%d)", (int)result);
        return result;
    }

    float preferred = 0;
    if (setting && *setting) {
        char *end;
        preferred = strtof(setting, &end);
        if (*end || !isfinite(preferred) || preferred < 0) {
            snprintf(report, VrRefreshReportSize, "OpenXR display refresh %.2f Hz (invalid %s)",
                current, SVENVR_REFRESH_ENV);
            return XR_SUCCESS;
        }
    }
    if (!preferred || fabsf(preferred - current) < .05f) {
        snprintf(report, VrRefreshReportSize, "OpenXR display refresh %.2f Hz", current);
        return XR_SUCCESS;
    }

    float selected = 0;
    result = request_refresh(instance, session, preferred, &selected);
    if (result == XR_SUCCESS)
        snprintf(report, VrRefreshReportSize, "OpenXR display refresh %.2f Hz (requested %.2f Hz)", current, selected);
    else
        snprintf(report, VrRefreshReportSize, "OpenXR display refresh %.2f Hz (%.2f Hz request unavailable, OpenXR %d)",
            current, preferred, (int)result);
    return result;
}
