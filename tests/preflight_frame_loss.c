/* Interpose on the isolated software OpenXR probe after the real runtime begins a frame. */
#include <dlfcn.h>
#include <openxr/openxr.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool injected;
static unsigned empty_ends;

static bool inject_at(const char *function)
{
    const char *mode = getenv("SVENVR_TEST_PREFLIGHT_LOSS");
    return mode && !strcmp(mode, function);
}

XRAPI_ATTR XrResult XRAPI_CALL xrBeginFrame(XrSession session, const XrFrameBeginInfo *info)
{
    if (injected) {
        fputs("Probe began another frame after session loss.\n", stderr);
        _Exit(90);
    }
    PFN_xrBeginFrame real = (PFN_xrBeginFrame)dlsym(RTLD_NEXT, "xrBeginFrame");
    XrResult result = real(session, info);
    if (result != XR_SUCCESS || !inject_at("xrBeginFrame")) return result;
    injected = true;
    return XR_SESSION_LOSS_PENDING;
}

XRAPI_ATTR XrResult XRAPI_CALL xrLocateViews(XrSession session, const XrViewLocateInfo *info,
    XrViewState *state, uint32_t capacity, uint32_t *count, XrView *views)
{
    if (injected) {
        fputs("Probe located views after session loss.\n", stderr);
        _Exit(91);
    }
    if (inject_at("xrLocateViews")) {
        injected = true;
        return XR_ERROR_SESSION_LOST;
    }
    PFN_xrLocateViews real = (PFN_xrLocateViews)dlsym(RTLD_NEXT, "xrLocateViews");
    return real(session, info, state, capacity, count, views);
}

XRAPI_ATTR XrResult XRAPI_CALL xrAcquireSwapchainImage(XrSwapchain chain,
    const XrSwapchainImageAcquireInfo *info, uint32_t *index)
{
    if (injected) {
        fputs("Probe acquired a swapchain image after session loss.\n", stderr);
        _Exit(92);
    }
    PFN_xrAcquireSwapchainImage real = (PFN_xrAcquireSwapchainImage)dlsym(RTLD_NEXT, "xrAcquireSwapchainImage");
    return real(chain, info, index);
}

XRAPI_ATTR XrResult XRAPI_CALL xrEndFrame(XrSession session, const XrFrameEndInfo *info)
{
    if (injected && (info->layerCount || info->layers || ++empty_ends != 1)) {
        fputs("Probe submitted layers or ended the frame twice after session loss.\n", stderr);
        _Exit(93);
    }
    PFN_xrEndFrame real = (PFN_xrEndFrame)dlsym(RTLD_NEXT, "xrEndFrame");
    return real(session, info);
}

XRAPI_ATTR XrResult XRAPI_CALL xrDestroySession(XrSession session)
{
    if (injected && empty_ends != 1) {
        fputs("Probe destroyed the session with a frame still open.\n", stderr);
        _Exit(94);
    }
    if (injected) fputs("Closed the frame empty before destroying the session.\n", stderr);
    PFN_xrDestroySession real = (PFN_xrDestroySession)dlsym(RTLD_NEXT, "xrDestroySession");
    return real(session);
}
