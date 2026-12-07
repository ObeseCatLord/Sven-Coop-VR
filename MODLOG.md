# Development log

## First OpenXR adapter

- The Linux client and OpenGL renderer are fingerprinted against the local Steam installation of Sven Co-op 5.26. A local debugger confirmed the real client callback, the offset of `nextView`, and a render loop that reads it. One stock camera branch resets that field after the callback. A normal stereo run remains a release gate.
- With the lab’s FMOD and transparent HUD diagnostic shims, `svencoop1` reached its playable camera and submitted separate eye passes. A second test with the transparent HUD intact faulted inside the client’s `HUD_DrawTransparentTriangles` before Sven completed the frame. The transparent HUD shim is excluded from the adapter.
- The 32-bit Linux adapter ran in Sven with a simulated Monado headset and opened an OpenXR session at 896 × 1007 per eye. The quad layer was submitted, the real game loaded a private local LAN map, and the stock view callback ran. The system's stock game crashed during FMOD device initialization. The lab used a private no-device shim to reach the map. It is excluded from the build.
- The shared WGL target cross-compiled with MinGW for i386. The installation includes `client.dll` with `V_CalcRefdef` and `CL_CreateMove` exports, but it lacks the Windows launcher and hardware renderer needed to test game integration.
- A simulated API test covers the bindings for both Steam Frame hands. The foveation test exercises the mandatory Vulkan extension group, the guard for a backend that consumes fragment density maps, and optional extensions. A mock OpenXR test covers Vulkan swapchain creation, density images, profile application and cleanup when an image is missing. These tests leave the live Steam Frame graphics path unverified.
