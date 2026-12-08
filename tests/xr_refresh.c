#include "xr_refresh.h"
#include <math.h>
#include <string.h>

static unsigned enumerations, requests;
static float current = 72, requested;
static XrResult get_result = XR_SUCCESS, enumerate_result = XR_SUCCESS, request_result = XR_SUCCESS;

static XrResult XRAPI_CALL get(XrSession session, float *rate)
{
    (void)session;
    *rate = current;
    return get_result;
}

static XrResult XRAPI_CALL enumerate(XrSession session, uint32_t capacity, uint32_t *count, float *rates)
{
    (void)session;
    ++enumerations;
    const float available[] = {72, 89.99f, 120};
    *count = sizeof(available) / sizeof(*available);
    if (enumerate_result != XR_SUCCESS) return enumerate_result;
    if (!capacity) return XR_SUCCESS;
    if (capacity < *count) return XR_ERROR_SIZE_INSUFFICIENT;
    memcpy(rates, available, sizeof(available));
    return XR_SUCCESS;
}

static XrResult XRAPI_CALL request(XrSession session, float rate)
{
    (void)session;
    ++requests;
    requested = rate;
    return request_result;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetInstanceProcAddr(XrInstance instance, const char *name, PFN_xrVoidFunction *function)
{
    (void)instance;
    if (!strcmp(name, "xrGetDisplayRefreshRateFB")) *function = (PFN_xrVoidFunction)get;
    else if (!strcmp(name, "xrEnumerateDisplayRefreshRatesFB")) *function = (PFN_xrVoidFunction)enumerate;
    else if (!strcmp(name, "xrRequestDisplayRefreshRateFB")) *function = (PFN_xrVoidFunction)request;
    else return XR_ERROR_FUNCTION_UNSUPPORTED;
    return XR_SUCCESS;
}

int main(void)
{
    char report[VrRefreshReportSize];
    if (vr_xr_refresh_rate(XR_NULL_HANDLE, XR_NULL_HANDLE, NULL, report) != XR_SUCCESS ||
        !strstr(report, "72.00 Hz") || requests || enumerations) return 1;
    if (vr_xr_refresh_rate(XR_NULL_HANDLE, XR_NULL_HANDLE, "0", report) != XR_SUCCESS ||
        vr_xr_refresh_rate(XR_NULL_HANDLE, XR_NULL_HANDLE, "72.02", report) != XR_SUCCESS ||
        requests || enumerations) return 2;
    if (vr_xr_refresh_rate(XR_NULL_HANDLE, XR_NULL_HANDLE, "nan", report) != XR_SUCCESS ||
        !strstr(report, "invalid") || requests || enumerations) return 3;
    if (vr_xr_refresh_rate(XR_NULL_HANDLE, XR_NULL_HANDLE, "90", report) != XR_SUCCESS ||
        !strstr(report, "72.00 Hz") || !strstr(report, "requested 89.99 Hz") ||
        requests != 1 || enumerations != 2 || requested != 89.99f) return 4;
    if (vr_xr_refresh_rate(XR_NULL_HANDLE, XR_NULL_HANDLE, "144", report) != XR_ERROR_DISPLAY_REFRESH_RATE_UNSUPPORTED_FB ||
        !strstr(report, "request unavailable") || requests != 1 || enumerations != 4) return 5;
    request_result = XR_SESSION_LOSS_PENDING;
    if (vr_xr_refresh_rate(XR_NULL_HANDLE, XR_NULL_HANDLE, "120", report) != XR_SESSION_LOSS_PENDING ||
        requests != 2 || enumerations != 6) return 6;
    enumerate_result = XR_ERROR_SESSION_LOST;
    if (vr_xr_refresh_rate(XR_NULL_HANDLE, XR_NULL_HANDLE, "120", report) != XR_ERROR_SESSION_LOST ||
        requests != 2 || enumerations != 7) return 7;
    get_result = XR_SESSION_LOSS_PENDING;
    if (vr_xr_refresh_rate(XR_NULL_HANDLE, XR_NULL_HANDLE, "120", report) != XR_SESSION_LOSS_PENDING ||
        requests != 2 || enumerations != 7) return 8;
    get_result = XR_SUCCESS;
    current = NAN;
    if (vr_xr_refresh_rate(XR_NULL_HANDLE, XR_NULL_HANDLE, "120", report) != XR_ERROR_RUNTIME_FAILURE ||
        requests != 2 || enumerations != 7) return 9;
    return 0;
}
