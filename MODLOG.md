# Development log

## First OpenXR adapter

- The Linux client and OpenGL renderer are fingerprinted against the local Steam installation of Sven Co-op 5.26. A local debugger confirmed the real client callback, the offset of `nextView`, and a render loop that reads it. One stock camera branch resets that field after the callback. A normal stereo run remains a release gate.
- With the lab’s FMOD and transparent HUD diagnostic shims, `svencoop1` reached its playable camera and submitted separate eye passes. A second test with the transparent HUD intact faulted inside the client’s `HUD_DrawTransparentTriangles` before Sven completed the frame. The transparent HUD shim is excluded from the adapter.
- The 32-bit Linux adapter ran in Sven with a simulated Monado headset and opened an OpenXR session at 896 × 1007 per eye. The quad layer was submitted, the real game loaded a private local LAN map, and the stock view callback ran. The system's stock game crashed during FMOD device initialization. The lab used a private no-device shim to reach the map. It is excluded from the build.
- The shared WGL target cross-compiled with MinGW for i386. The installation includes `client.dll` with `V_CalcRefdef` and `CL_CreateMove` exports, but it lacks the Windows launcher and hardware renderer needed to test game integration.
- A simulated API test covers the bindings for both Steam Frame hands. The foveation test exercises the mandatory Vulkan extension group, the guard for a backend that consumes fragment density maps, and optional extensions. A mock OpenXR test covers Vulkan swapchain creation, density images, profile application and cleanup when an image is missing. These tests leave the live Steam Frame graphics path unverified.

## Local dedicated-server networking

- Ran the Sven Co-op 5.26 dedicated server and two real Linux clients on loopback in `svencoop1`. The diagnostic sender supplied a stationary left hand and a synthetic right-hand wave to the real client pose transport. The receiving client opted in with `cmd .svenvrwatch 1`.
- The live client reported a 36-byte Sven network address with the remote address at offset 40 and the port at offset 34 within that address. Correcting those offsets let the client queue poses only to the configured game endpoint.
- The server logged acceptance from the sender's slot and delivery to the observer's slot. The observer logged receipt and showed both arm overlays. Consecutive captures showed the right wrist changing height while the original player animation continued. Pausing the sending process cleared the overlays, and resuming it restored them.
- The local clients used the existing FMOD and transparent HUD diagnostics. The trial verified the actual in-game connection and beam overlay with synthetic input. Full player model IK, a live headset wave, internet server behavior, Windows integration and Steam Frame standalone remain open.

## Player-model IK on a modded observer

- Routed hand targets through Sven 5.26's documented TextMsg message for opted-in clients. The Linux observer verified the configured server, subscription, player generation and sequence before storing the target.
- The Sven renderer exposed the Studio v10 header, world bone matrices and lighting matrices at the verified draw callback. The adapter solved the upper and lower arms with their animated lengths and restored the matrices after drawing.
- In a two-client local dedicated-server trial on `svencoop1`, the observer logged a received model pose followed by application to the Studio mesh. Consecutive captures showed the remote player's actual right arm change height while its torso and legs retained their original animation. Pausing the synthetic sender restored the stock pose. The test used the lab-only FMOD and transparent HUD workarounds.
- A third client then supplied both hand poses through a running Monado OpenXR session with simulated WMR controllers. That client joined the same dedicated server and submitted separate stereo gameplay frames. The server logged its poses from slot 3, and the observer logged applying the received slot 3 pose to the real player mesh. The animated wave captures used the synthetic sender, while the Monado run separately proved the live OpenXR action-to-model path.
- Hardened the arm solver against overreach, near-collinear rotations, and malformed bone hierarchies. The same bone lengths are preserved throughout the pose blend. Regression checks cover both arms and their descendants, and an isolated two-client Sven session applied out-of-reach targets to the remote model.

## Native Linux audio and controls

- Reproduced Sven's FMOD Ex double free in a standalone probe using the stock 32-bit library and ALSA's full device list. The minimal PipeWire configuration avoided the failing enumeration path. The game opened actual PipeWire playback nodes and submitted separate OpenXR eye passes in a local listen game and after joining an unmodified LAN dedicated server with stock audio and HUD code. The launcher now exposes the same configuration through `SVENVR_AUDIO=pipewire`.
- Added a left-handed mode, body/head/hand-relative walking, smooth turning alongside snap turning, and recentering. Control math tests check movement independently of aim yaw, stick deadzones and diagonal speed, snap hysteresis, smooth-turn frame bounds, and turning while the user is physically off-center. Monitor-only observers can disable the OpenXR session and keep model IK.
- In a second two-client LAN trial, both clients ran with stock HUD and audio code through the PipeWire launcher option. The simulated OpenXR sender submitted stereo eye passes, the AngelScript relay accepted and forwarded its hand pose, and the monitor-only observer logged receipt of the remote model pose. The earlier trial separately confirmed application to the Studio mesh.

## Windows game adapter

- Obtained the authentic 5.26 Windows binary depot through Steam and verified the renderer’s client resolver, OpenGL projection and SDL swap imports. The MinGW adapter forwards the stock SDL exports and connects the shared desktop VR code through those game entry points.
- The installed proxy and the original SDL library loaded together under Proton. Sven logged the renderer hook and resolution of the client initialization, movement, view and Studio callbacks. It initialized stock audio and rendered its desktop menu. With a simulated Monado headset, the Proton OpenXR bridge failed to initialize during loader negotiation. The 32-bit Windows loader reported `XR_ERROR_RUNTIME_UNAVAILABLE`. Native Windows headset output remains unverified.
- GE-Proton 11-14 resolved the host Monado runtime but rejected the WGL graphics binding at session creation. The adapter now retries with D3D11, uses the adapter selected by OpenXR, and transfers Sven’s OpenGL images into the acquired projection or menu textures. In the final software-rendered Monado test, the Windows game registered both simulated controllers, submitted its floating menu, joined the SvenVR LAN server, and submitted separate world passes for both eyes in `svencoop1`. The server accepted the Windows client's controller pose.
- The Linux observer subscribed, the dedicated server logged forwarding Windows slot 1 to observer slot 2, and the observer logged receipt of the model pose. The timed mixed-platform run ended before it logged applying that pose to a mesh.

## Vulkan foveated world targets

- The Vulkan backend can create per-eye framebuffers pairing each runtime color image with its own fragment-density map. It begins the render pass with the required color and density layouts and can include caller-owned depth attachments. The tests capture the Vulkan calls for regular and subsampled attachments and check rollback after a partial allocation failure.
- The stock game’s Windows and Linux adapters still render through OpenGL. The Vulkan tests exercise pass configuration with simulated API calls. Steam Frame hardware and foveated game rendering remain unverified.

## Physical crouch

- The shared desktop adapter can use the headset's tracked height to set Sven's stock duck button. Entry and release use different thresholds. The camera subtracts the overlapping portion of the tracked drop and Sven's duck view-height change while leaving the collision hull and stock movement under Sven's control.
- In the Windows client on GE-Proton with a private Monado remote headset, the game joined a local dedicated server and submitted both eye passes. The input trace recorded crouch at a 36 cm head drop, held it at 27 cm, and released it at 15 cm. The automated locomotion test checks those transitions, tracking loss, and the camera compensation math.

## Controller navigation in floating menus

- The submitted panel and controller ray use the same dimensions and offset. The XR image includes a pointer marker. Input holds a drag at the panel edge and releases it on lost tracking or focus. Off-hand stick scrolling repeats at a controlled rate.
- The Windows Sven client on GE-Proton and simulated Monado dismissed a LAN server's message of the day with the tracked pointer. Both thumbsticks opened the pause menu over the live game. The trace recorded scroll and a captured drag released at the panel edge. Clicking Resume restored the stereo world view. The Linux adapter compiles the same menu code.

## Graphics test isolation

- On December 7, 2026 at 13:59:23 local time, the NVIDIA kernel driver reported `Xid 51 BAD_TSG`, followed by `Xid 154` requesting a PCI function reset. The Gamescope and Monado lab logs show that the tests selected the host RTX 4090. The logs establish the driver failure and the test's access to the GPU. They do not identify the exact triggering command.
- Automated graphics tests now require the isolated runner. It supplies a private device filesystem and Xvfb server, clears inherited graphics settings, pins software GL and the optional software Vulkan ICD, and stops if isolation is unavailable.

## IK reconnects and two-handed aim

- Model viewing restores its subscription when play resumes on the configured server after a reconnect or map change. The isolated regression test feeds a pose through the actual client message and Studio callbacks with a mock player model. It verifies a fresh subscription, rejection of the old subscription's pose, fixed arm lengths, matrix restoration, and expiry.
- The desktop controls now follow Lambda1VR's default off-hand grip gesture for two-handed aim. The controller test covers the engagement range, close-grip fallback, and a fresh squeeze after tracking loss. Both desktop targets build. Verification in this change used the GPU-isolated CPU/mock suite.

## Quick crouch jump and controller fallbacks

- Match Lambda1VR's jump gesture using Sven's existing jump and duck command bits. A quick second press holds duck until release. Menus, focus loss and lost aim tracking clear the gesture and require a fresh press. Tests cover ordinary jumps, a second press before the deadline, holding and releasing duck, cancellation, and clock rollover.
- Suggest HTC Vive and OpenXR Simple Controller bindings. The Vive trackpad axes require touch, and Simple Controller Select drives the existing trigger input. The mocked action tests verify both hands. The Linux and Windows adapters build, and all nine Linux desktop checks passed in the GPU-isolated runner. Physical controller validation is pending.

## Weapon grip and flashlight controls

- A short dominant grip tap reloads, and a hold before pulling the trigger selects secondary fire. Each trigger pull keeps its attack mode until released. The existing dedicated inputs still work on controllers that expose them. Cancellation and analog input thresholds are covered by the isolated tests.
- Releasing the off-hand second face button requests the stock flashlight impulse. Verified that Sven 5.26's Linux and Windows client callbacks both store the impulse byte at command offset 32. The adapter writes the same field and preserves a pending stock impulse. Both adapters built and all nine desktop tests passed inside the isolated runner. The new gestures still need live gameplay validation.

## Tracked first-person models

- The desktop adapter places the first-person weapon at the dominant controller's grip in the same calibrated world coordinates as the headset. It uses the aim pose and the braced direction for two-handed aim. The Studio draw wrapper identifies the actual viewmodel and restores its origin and angles after each draw. Remote-player IK still uses its existing draw path.
- Verified the stock viewmodel API slot and position and angle offsets in both Sven 5.26 clients. Mock tests cover pitch, yaw, roll, braced direction, invalid input, applying the same pose to both passes, restoring stock state, and leaving event-only and other entity draws alone.
- The isolated Monado null compositor initialized with software Vulkan. The stock client stopped at Steam authentication inside the private sandbox, before it could draw the weapon. Grip placement and weapon animations in gameplay still need validation.

## Relative multiplayer hand poses

- Updated observers request player-relative samples from the optional server plugin. Wrist targets are reconstructed from the current Studio entity origin and remain attached to a teammate moving between updates. Existing observers still get world-space samples, existing senders use the same request format, and updated observers can receive either format.
- Mocked Studio tests cover upgrading formats, interpolation against a moving entity with fractional coordinates, an invalid offset, and exact arm lengths. Windows and Linux builds and the isolated desktop tests passed.
- An isolated Sven 5.26 dedicated server compiled the updated AngelScript, loaded `svencoop1`, and reported SvenVR active in `as_plugins`. The live server check covered compilation and activation. Two-client coverage of the new format remains pending.

## Calibrated hand offsets and tracking loss

- Stereo senders now derive remote hand offsets from the same tracking origin, body yaw, and view height used for the first-person weapon. This preserves physical leaning and crouching in the transmitted targets. Per-hand range checks keep an invalid controller sample from preventing delivery of the other hand.
- After one hand loses tracking, the observer holds its last interpolated target while blending that arm back to its stock pose. Other valid arms keep updating. The mocked Studio test verifies loss over several packets, the halfway pose, full recovery to stock animation, and fixed upper-arm and forearm lengths throughout. Linux and Windows builds and nine isolated desktop tests passed.

## Networked wrist twist

- Updated clients send controller roll for each tracked hand after the server responds to a capability probe. The server sends extended data only to observers that request it. Older senders, servers, and viewers continue to use the hand-position formats.
- The Studio solver twists each hand and its descendants rigidly around the forearm after solving the elbow and wrist. The wrist target and all segment lengths are preserved. Tests cover both arms, hand descendants, lighting matrices, continuous pose updates, fallback and expiration of the capability, and receipt of an extended pose.
- Linux and Windows builds passed, as did all nine desktop tests inside the isolated runner. An isolated stock Sven 5.26 dedicated server compiled the updated script and listed it active on `svencoop1`. Wrist twist still needs a live two-client gameplay check.

## Room-scale camera collision

- Verified client engine table slot 59 (`PM_TraceLine`) in the Linux and Windows Sven 5.26 binaries. Both clients use the solid-entity point trace and read the hit fraction at offset 16. The adapter traces the head center and each eye from Sven’s stock camera to the tracked location before either eye renders. It applies the earliest collision to both eyes, with a small retreat from contact.
- The isolated locomotion test checks clear space, an oblique wall that hits one eye first, preservation of stereo separation, a solid trace start, and invalid tracking coordinates. Both desktop adapters built and all nine isolated desktop tests passed. Actual map geometry, moving brush entities, and headset comfort still need gameplay validation.

## Movement comfort mask

- Added Lambda1VR-style edge masking during artificial movement and smooth turning. A frame-time-based fade reproduces the 60 Hz transition rate and shares one mask level across both stereo images. The mask applies only to the submitted eye images, including the Windows staging path.
- Both desktop adapters built and all nine CPU tests passed inside the isolated runner. The software OpenGL probe additionally verified every pixel at disabled, partial, and full mask levels on llvmpipe, including odd image dimensions, preserved alpha, and restored GL state. In-headset comfort still needs testing.

## Networked head yaw

- Scanned 98 installed Studio player models with the `Bip01 Head` bone. Its local +Z axis pointed forward in each model’s reference pose. The observer uses the existing headset-heading field to align that axis in yaw. The rotation stays within a neck angle limit, leaves the head pivot fixed, preserves the stock pitch and roll, and fades out when poses stop.
- Isolated tests cover the packet-to-mesh path, heading interpolation across ±180°, a malformed hierarchy, fixed head and arm lengths, lighting transforms, and restoration of the original matrices. Both desktop adapters built. Live two-client head tracking still needs validation.

## OpenXR Vulkan device setup

- Added `XR_KHR_vulkan_enable2` device creation. The runtime chooses the physical device and adds its interop requirements. The adapter detects the Vulkan density-map extension and features, requests a graphics queue, and exposes the features it enabled to the foveated eye-rendering code. It uses subsampled attachments only when needed and supported by the caller.
- All ten desktop tests passed inside the isolated runner. Tests cover runtime version negotiation, selecting a graphics queue, ordinary Vulkan fallback, subsampled and ordinary density-map attachments, and cleanup after device creation fails. A private Monado instance opened a Vulkan session on Lavapipe and reported 13 swapchain formats. The software driver did not offer fragment-density maps. The stock Sven renderer still needs to be connected to a Vulkan world pass.

## Vulkan presentation for OpenGL frames

- Added an optional Vulkan OpenXR transport for the stock OpenGL renderer. Each eye and the panel use a fenced staging buffer. Transfers return the acquired image to the OpenXR color-attachment layout before release. Normal GL and D3D11 selection remains available.
- The software probe used the adapter’s capture path to submit stereo and panel layers to Monado, with OpenGL on llvmpipe and Vulkan on Lavapipe. It verified the captured top and bottom pixels and flipped row order. Linux and both Windows build configurations compiled and linked. The Vulkan-enabled Windows build used a local import library for cross-compilation. Stock-game Vulkan presentation, native Windows execution, and on-device Steam Frame testing remain pending. Vulkan presentation of an OpenGL image does not exercise the native foveated world renderer.

## Native Vulkan static map draw

- Added a bounds-checked BSP v30 mesh reader for the static world model and a native Vulkan vertex/color pipeline for the eye render pass. The reader follows signed surfedges, triangulates world faces, and uses a baked light sample for diagnostic coloring. Special surfaces and dynamic brush models are skipped.
- The isolated software probe submitted 3,257 triangles per eye from the locally installed `svencoop1` BSP through Monado and Lavapipe. This was a top-down static draw in an ordinary Vulkan eye pass. The gameplay adapter still uses Sven’s OpenGL world renderer. The same draw pipeline can be built against the density-map eye pass, but its foveated behavior awaits a runtime that exposes the required features.

## Game camera for the native static map renderer

- The experimental Vulkan world renderer gets the current map through the Sven 5.26 client API and uses the same collision-corrected head positions as stock stereo. Each eye uses its own OpenXR field of view and a depth attachment for the acquired image. The OpenGL gameplay path stays the default.
- Twelve Linux desktop CPU and mock tests passed in the isolated runner. The Linux adapter and both Windows build variants compiled. A simulated Monado headset accepted depth-tested Vulkan eye draws from the installed `svencoop1` map. A second software probe verified OpenGL capture into Vulkan eye and menu swapchains. The probes used private Xvfb, llvmpipe and Lavapipe with no host GPU device access. Native-renderer gameplay, Steam Frame foveation, and dynamic world objects remain unverified or pending.

## OpenXR foveation for the experimental Vulkan renderer

- With native world rendering enabled, the adapter requests the advertised foveation extensions, enables fragment density maps on the runtime-selected device, and creates a complete pair of foveated swapchains. It applies an eye-tracked or fixed profile, pairs each color image with its density map and a device-local depth view, and submits the same swapchains it drew. It keeps ordinary Vulkan available for fallback and for uploading OpenGL captures.
- Linux and both Windows builds compiled. Thirteen isolated Linux desktop tests passed, including mock checks for rolling back a failed second swapchain and selecting foveated, ordinary, or menu layers at submission. Monado and Lavapipe verified the ordinary stereo and menu fallback with the host GPU devices hidden. Real density-map rendering and standalone Steam Frame gameplay remain unverified.

## Textured static Vulkan world

- Added palette decoding for embedded BSP and referenced WAD3 textures. The Vulkan world pass samples a shared material and lightmap atlas, wraps surface UVs, and clips masked texels. It uses the first baked RGB light style per face. Missing textures and incomplete lightmaps retain the basic material or lighting fallback.
- The isolated CPU fixture checked embedded and WAD3 sources, alpha masking, wrapped gutters, interpolated lightmap coordinates, and a missing-palette fallback. The installed `svencoop1` map produced 3,257 triangles, 196 material tiles and 1,148 lightmaps. A simulated Monado headset accepted both Vulkan eye frames on Lavapipe with the host GPU devices hidden. The probe checks submission and decoded content. Visual parity, headsets, and live foveation remain unverified.

## Inline brush entities in the native stereo world

- The stock Linux and Windows renderers pass the normal entity type, the interpolated client entity, and its model name to `HUD_AddEntity`. In the verified 5.26 i386 binaries, the entity's effects and render mode are at offsets `0x2ec` and `0x2f8`. Its render origin and angles start at `0xb48` and `0xb54`. The adapter preserves the stock callback's result and collects normal opaque or alpha-masked `*n` brush entities for the current frame.
- The BSP reader retains a separate mesh range for each inline model. The native stereo pass applies the entity's render pose using the brush transform convention in Team Beef's Xash3D renderer, keeps a shared material atlas and draws the instances into both eyes. Hidden models, alpha-blended brushes, Studio models and sprites are excluded.
- Fourteen CPU and mock tests passed inside the isolated runner. Linux and both Windows builds compiled. The installed `svencoop1` map yielded 221 inline submodels and 9,082 inline triangles. The private Monado and Lavapipe test submitted a transformed model using that geometry in both eyes. The transform input was synthetic. The Sven client callback during live gameplay and on-device foveation still need validation.

## BSP visibility for Vulkan stereo

- The native world pass resolves the collision-corrected eye origins to BSP leaves, unions their potentially visible face sets, and samples above or below the camera for the secondary leaf near a water boundary. Both eyes draw the same cached face spans. Missing or invalid visibility data and solid camera positions fall back to the full world. Inline brush poses remain independent of the static world’s visibility list. [Valve BSP fields](https://github.com/ValveSoftware/halflife/blob/master/utils/common/bspfile.h) · [Xash3D surface visibility](https://github.com/FWGS/xash3d-fwgs/blob/master/ref/gl/gl_rsurf.c)
- The isolated simulated headset test at the `svencoop1` spawn submitted 365 of 3,257 world triangles per eye in six draws. It also submitted a transformed inline brush and checked the fallback stereo and menu transport. Tests used Lavapipe and llvmpipe in private Xvfb with the host GPU devices hidden. The triangle reduction measures geometry submitted at one view. GPU frame-time and Steam Frame behavior still need measurement.

## Co-op headset nods and tilts

- The optional SvenVR pose protocol now negotiates pitch and roll alongside the existing heading and wrist data. A headset-only update keeps the remote head moving when neither controller is tracked, while both arms return to their stock animation. Older peers retain their supported packet formats.
- The Studio renderer applies a bounded pitch and a roll relative to the animated head with rigid rotations about the same pivot. The pose tests verify the packet fields, downgrade, head-only updates, invalid-angle rejection, bone lengths, and restoration of stock animation. All fifteen isolated Linux tests passed, the focused tests passed AddressSanitizer and UndefinedBehaviorSanitizer, and both Windows variants built.
- The stock dedicated server compiled and loaded the plugin on `svencoop1` in private loopback isolation with no host GPU devices. A loopback server-discovery query timed out. The earlier LAN wave reached a remote Studio mesh, while nods and tilts from one live client to another still need validation.

## Left-handed tracked viewmodels

- In both verified Sven 5.26 i386 renderers, a positive numeric `cl_righthand` value for the current viewmodel selects the mirror branch. That branch disables face culling and negates the lateral vertex component. This matches the Team Beef Xash3D viewmodel convention. The adapter registers the cvar if absent and selects its numeric value only around the tracked Studio draw. It restores the previous value and the original entity pose after each eye draw. The console string, saved settings, and other models use their stock state.
- The CPU Studio mock checked left and right tracked draws, event-only and other-entity draws, and restoration of the engine-owned cvar and entity fields. Both Windows configurations and the Linux desktop adapter built. The installed client requires an authenticated Steam session, which is unavailable in the GPU-isolated runner, so the visual result in live gameplay remains unverified.

## Picture-in-picture scope

- Both verified 5.26 i386 clients write a floating-point FOV to offset `0x1c` after `HUD_UpdateClientData`. The adapter reads that output and uses reduced FOV relative to Sven’s default to detect zoom. With an active stereo view and tracked aim, it keeps the engine’s peripheral culling at the ordinary FOV and requests a third view. The scope uses a square projection at the zoom FOV, the dominant controller or two-handed aim, and the collision-corrected eye midpoint. It suppresses the tracked model for that pass while continuing Studio events.
- The session captures the scope separately and submits its head-relative quad after the ordinary stereo projection. The scope camera scales its projection to the quad's apparent width and draws a crosshair on the captured image. A missing scope pass or a runtime with a one-layer limit leaves the eye submission independent. Input uses the stock zoom action. The scoped path uses the ordinary capture renderer, including when the experimental native Vulkan world path is selected.
- All sixteen isolated Linux tests passed, and both Windows variants built. The software-only Monado and Lavapipe probe verified separate scope pixels, the aiming marker, and a successful projection-plus-scope frame. The probe used synthetic imagery and had no access to the host GPU. The third render pass and weapon-specific presentation still need testing in authenticated Sven gameplay.

## Repeatable VRIK networking check

- `SVENVR_AVATAR=1` opts into player-model viewing when the client enters gameplay on the configured pose server. The console toggle, map reset and reconnect handling still apply.
- The new loopback check uses actual UDP datagrams between the production pose sender and Studio observer through a small test relay. It checks the handshake, visible wrist movement in the Studio matrices, head pitch, invariant arm lengths, late-packet rejection and pose expiry. It uses a synthetic skeleton and starts no graphics runtime.
- The earlier stock LAN logs record the server accepting the sender’s pose, forwarding it to the observer, and the observer applying it to a remote player mesh. That run used synthetic motion. The current UDP test provides fresh evidence for the current client code. It uses a fixture for the Sven message transport and server protocol envelope.

## Animated Studio geometry in native Vulkan

- The native scene captures opaque Studio triangles at the client’s draw callback. It transforms positions and normals with the evaluated bones while the remote headset and arm IK are applied. It draws the same geometry into both eye depth buffers and uses neutral shading. [Valve Studio format](https://github.com/ValveSoftware/halflife/blob/master/engine/studio.h) · [Valve Studio interface](https://github.com/ValveSoftware/halflife/blob/master/common/r_studioint.h)
- The 18 isolated CPU and mock tests passed. The UDP test checked that the captured wrist mesh followed the pose and preserved the solver’s arm lengths, with stock matrices restored after the draw. Private Monado and Lavapipe submitted 5,341 triangles per eye from the installed Gordon model in its reference pose on `svencoop1`. The Linux and both Windows configurations built. Live Sven callback capture, textures, first-person weapons, and Steam Frame foveation remain to be verified or implemented.

## First-person weapons in native Vulkan

- Capture identifies the first-person weapon through the stock GetViewModel callback. The same Studio draw follows the tracked or stock pose. The native stereo pass depth-tests the weapon against the world. For left-handed aiming, capture reflects the pose about the weapon’s local XZ plane when the Studio matrices have positive handedness, following the Team Beef transform convention. Scope-only draws continue to hide the first-person model. [Team Beef Xash3D Studio renderer](https://github.com/Team-Beef-Studios/xash3d-fwgs/blob/master/ref/gl/gl_studio.c)
- All 18 isolated tests passed, including left and right grip capture, stock-pose fallback, and scope suppression. Linux and both Windows variants built. Private Monado and Lavapipe accepted 1,531 triangles per eye from the installed crowbar model in its reference pose. The software probe also submitted a stereo frame with the scope layer. Live weapon poses and on-device Steam Frame rendering remain unverified.

## Studio skins in native Vulkan

- The Studio model callback provides the engine-relative model name. The adapter reads the corresponding on-disk palette and skin-family table so it can recover texture bytes independently of the cache’s graphics texture handles. It packs decoded colors and masked texels into a bounded atlas. Model textures use original mesh UVs and the atlas uploads when a new tile is added. [Valve Studio format](https://github.com/ValveSoftware/halflife/blob/master/engine/studio.h) · [Valve Studio interface](https://github.com/ValveSoftware/halflife/blob/master/common/r_studioint.h)
- The isolated tests cover palette lookup, skin-family selection, masked texels, signed UVs, and cache reset. Monado and Lavapipe submitted Gordon and refreshed the atlas for the crowbar on the following frame using the installed models. Linux and both Windows variants built. Live model callback and skin selection, player color remapping, and Steam Frame foveation still need verification or implementation.

## Native Vulkan picture-in-picture scope

- The scope now uses a separate Vulkan color and depth target and the existing OpenXR quad. Its projection uses the same collision-corrected eye midpoint, controller aim, and zoom as the OpenGL fallback. The Vulkan scope shares the world and character meshes, suppresses the first-person weapon, and draws the crosshair in the scope image. The eye projections continue to use the foveated swapchains when available.
- The isolated tests cover scope projection, viewmodel tagging, and OpenXR composition with a scope above foveated eye swapchains. Monado and Lavapipe accepted both ordinary Vulkan eye projections and a native scope layer over the installed `svencoop1` map. The software runtime has no foveation support. Live weapon zoom and Steam Frame hardware remain to be verified.

## Gameplay HUD in native Vulkan

- The stock `HUD_Redraw` export is present in both installed Sven 5.26 clients. During native Vulkan gameplay, the adapter directs the callback into a transparent OpenGL target once per frame and submits the result as a head-relative OpenXR quad. The alpha conversion preserves bright additive sprites. Framebuffer bindings are restored after capture. The ordinary OpenGL path still draws the HUD through the game, and menus continue to use their floating panel.
- The profile gives the scope priority on runtimes limited to two layers and composes the HUD, scope, and stereo view on runtimes supporting at least three. The isolated software probe checked transparent pixels, callback count, framebuffer restoration, and submission. The 18 isolated tests passed, and Linux and both Windows variants built. The probe used synthetic HUD content. Live Sven HUD layout and its performance on Steam Frame still need verification.

## Steam Frame foveation and runtime diagnostics

- The adapter waits for its previous eye draws, updates both eye-tracked profiles, and queries gaze validity in the order recommended by the OpenXR extension. Invalid gaze uses the fixed profile for both eyes, and valid gaze restores the eye-tracked pattern. If the runtime rejects profile updates, the renderer switches to ordinary Vulkan eye targets. [Valve’s foveation guidance](https://partner.steamgames.com/doc/steamhardware/steamframe/engines/custom#foveated_rendering) · [Khronos eye-tracked foveation extension](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/extensions/meta/meta_foveation_eye_tracked.adoc)
- The Linux capability check reached simulated Monado from both 32-bit and 64-bit processes. It reports runtime and headset identity, the composition-layer limit, and advertised Frame controller and foveation capabilities without creating a graphics session. The isolated tests verified update order, gaze loss and recovery, fixed fallback, and profile cleanup. The actual Steam Frame runtime, ARM64 build, and live foveation are still unverified.

## Map skyboxes in native Vulkan

- The BSP parser retains world sky faces in the map’s visibility set. It loads the six TGA faces named by the map and adds them to the material atlas with padded edges. The shader samples them from the eye or scope position through the BSP sky surface. Map geometry still occludes the sky. [Team Beef skybox orientation](https://github.com/Team-Beef-Studios/xash3d-fwgs/blob/d9072f27e868c11fdb669722c5c027d4f9a85640/ref/gl/gl_warp.c)
- The isolated decoder tests exercised raw and RLE TGA data, image origin, atlas face order, and missing files. Installed copies of `svencoop1`, `hl_c00`, and `toonrun1` loaded 56, 167, and 317 textured sky faces. Monado and Lavapipe accepted both stereo views and the native scope from an outdoor `toonrun1` position. Linux and both Windows variants built. Live visual validation and server-driven sky changes remain pending.

## Native Vulkan liquid textures and translucent brushes

- The BSP decoder keeps liquid faces in the world visibility set and in inline brush meshes. Vulkan applies the same two-axis texture distortion in both eyes and the scope using one Sven game-time sample. Texture-mode brush entities draw after opaque geometry, back to front by brush depth, using the entity’s render amount. [Team Beef liquid rendering](https://github.com/Team-Beef-Studios/xash3d-fwgs/blob/d9072f27e868c11fdb669722c5c027d4f9a85640/ref/gl/gl_warp.c)
- All 18 isolated tests passed, including liquid UVs, brush opacity, and depth sorting. The installed `svencoop2` map decoded 434 liquid faces. Monado and Lavapipe accepted both eye views and the scope with brush 33 drawn using the map’s `func_water` render amount of 80. The brush pose was supplied by the probe. Linux and both Windows variants built. Live liquid animation, underwater fog, and vertex waves remain to be verified or implemented.

## Underwater fog in native Vulkan

- The renderer checks the collision-corrected headset midpoint against the world BSP and liquid brush hulls reported by the client. Both eyes and the zoomed scope use the same fog setting. The decoder reads the liquid texture palette from the BSP or WAD and uses defaults by liquid type when the texture has no palette. [Team Beef fog calculation](https://github.com/Team-Beef-Studios/xash3d-fwgs/blob/d9072f27e868c11fdb669722c5c027d4f9a85640/ref/gl/gl_rmain.c#L700) · [Team Beef palette decoding](https://github.com/Team-Beef-Studios/xash3d-fwgs/blob/d9072f27e868c11fdb669722c5c027d4f9a85640/engine/common/imagelib/img_wad.c#L508)
- The 18 isolated tests passed and the Linux and Windows configurations built. The software OpenXR probe submitted both eyes and the scope above and below `svencoop2` brush 33. The submerged camera picked up the authored fog color and density, and the camera above the same brush had no fog. The probe supplied the brush pose and used a simulated headset.

## Baked light styles in native Vulkan

- BSP faces can carry up to four lightmap layers in the material atlas. The fragment shader combines them with one frame snapshot of the stock renderer’s light-style intensities for both eyes and the scope.
- Static disassembly of the supported Sven 5.26 renderer builds identified the 256-entry fixed-point table on Linux and Windows. The engine converts a pattern letter with a factor of 22 and uses 256 for unset patterns. The Linux adapter checks the ELF build ID and readable segment. The Windows adapter uses its existing PE build check and checks the light-style loop’s store instructions before reading the table.
- A fresh isolated Linux build passed all 18 tests. The BSP fixture checked a second light layer, the padding between layers, and truncated light data. The simulated Monado and Lavapipe run changed a synthetic style value across two stereo-plus-scope frames on `svencoop1` while also replacing the Studio atlas. Both Windows configurations compiled. Live server-triggered changes and final lighting appearance still need verification.

## Dynamic lights in native Vulkan

- Static disassembly located the 256-entry world light array in the supported Sven 5.26 builds. Linux uses `hw.so` offsets `0x15cd500` for the array and `0x181a4f4` for the renderer clock. Windows uses `hw.dll` RVAs `0xa1e390` and `0x64ba68`. Both use 40-byte records with radius at byte 12, RGB at byte 16 and expiry at byte 20. The Windows allocator scan checks the key at byte 32 and advances by 40 bytes. The Linux equivalent also marks the light for world rendering. The adapter keeps these reads behind renderer build checks.
- The renderer takes one frame snapshot of up to 16 active lights. Both eyes and the scope share it. Brush transforms place animated brushes in the same coordinate system as static geometry and Studio models. The GPU buffer is updated after outstanding reads finish.
- The isolated tests exercised expired lights, invalid data, bounded selection and rotated brush coordinates. Lavapipe accepted stereo and scope submissions on `svencoop1` before and after a test light expired. Both Windows adapter variants compiled. Live light events, visual comparison against stock Sven and Steam Frame performance still need verification.

## Server sky changes in native Vulkan

- The supported i386 engine builds pass the client movevars pointer at `ref_params_t+0xcc`. The stock Linux sky loader uses the string at `movevars+0x44`. The Windows movevars pointer and the string passed to the stock sky loader differ by the same offset. The adapter follows this value without changing any server commands or packets.
- The native renderer keeps the BSP sky in the world atlas and binds a separate replacement only after all six installed TGA faces load and upload successfully. Missing or invalid sky names preserve the prior selection. The renderer can switch back to the BSP sky without reopening the map.
- The isolated Vulkan probe submitted stereo and scope frames across `grassy` to `neb2b` and `grassy` back to `svencoop1`’s `morning` sky. It supplied the sky names directly. A live server-triggered switch and headset inspection still need verification.

## Proximity zoom for the stock scoped weapons

- The Sven 5.26 dedicated-server fixture equipped the stock crossbow and sniper rifle on an isolated bot. Calling their built-in secondary attacks toggled FOV from 0 to 20 and back to 0. The weapon IDs were 6 and 23, and both set the secondary cooldown to 0.55 seconds.
- The client uses Lambda1VR’s 28 cm braced entry threshold, a 33 cm release threshold, and a 600 ms minimum interval before requesting automatic zoom-out. It sets the ordinary secondary-attack bit and waits for Sven’s HUD FOV to change. Manual secondary input releases the gesture’s control. Tests cover hysteresis, cooldown, missing acknowledgements, tracking loss and weapon changes. Authenticated stock-client prediction and headset input still need live verification.

## Controller weapon cycling

- The dominant stick queues Sven’s local inventory commands, with up selecting the previous weapon and down selecting the next. A neutral latch prevents repeats and requires the player to center the stick after focus or input loss. Horizontal turning and the floating menu keep their existing bindings. [Lambda1VR weapon chooser](https://github.com/Team-Beef-Studios/Lambda1VR/blob/613de3e624ac57548167a26845d7a117c11d9a38/Projects/Android/jni/src/Lambda1VR/VrInputDefault.c#L492)
- The 18 isolated tests passed, including the controller test for both directions, holding a direction, diagonal input, and focus loss. The UDP wave still reached the Studio mesh with fixed arm lengths. The Linux and both Windows builds compiled. Live inventory selection still needs verification in an authenticated Sven session.

## Backpack crowbar gesture

- The dominant controller uses Lambda1VR’s 40 cm reach zone behind the headset and gives a short pulse on entry. Grip selects Sven’s stock crowbar only when the inventory flags show that the player owns it and another weapon is active. Release restores the previous weapon after Sven confirms the crowbar switch. [Lambda1VR backpack gesture](https://github.com/Team-Beef-Studios/Lambda1VR/blob/613de3e624ac57548167a26845d7a117c11d9a38/Projects/Android/jni/src/Lambda1VR/VrInputDefault.c#L279)
- A diagnostic script in a disposable isolated copy of the stock Sven dedicated server verified that the spawned crowbar has weapon ID 1. The stock Linux and Windows clients both read the inventory flags at offset `0x18`. The isolated tests checked the stock weapon message observer, backpack zone, ownership, grip consumption, delayed selection and focus loss. All 18 tests and the separate fixed-length UDP wave check passed. Linux and both Windows configurations built. The new gesture still needs live headset verification.

## Controller Use gestures

- Clicking the dominant stick produces Sven’s standard Use input during gameplay. The two-stick menu chord suppresses that input. Optional reach gestures use Lambda1VR’s 35 cm horizontal threshold, with a separate release threshold to prevent repeated activation from tracking jitter. The gesture requires a retraction after tracking or focus loss and is suspended during two-handed aiming. Both gestures use the stock server’s normal interaction targeting. [Lambda1VR Use gesture](https://github.com/Team-Beef-Studios/Lambda1VR/blob/613de3e624ac57548167a26845d7a117c11d9a38/Projects/Android/jni/src/Lambda1VR/VrInputDefault.c#L220)
- All 18 isolated tests passed, including reach, release, hysteresis, and rearming after interruption. The UDP wave check again preserved the remote arm lengths. The Linux and both Windows builds compiled. Door and switch interaction from a live headset still needs verification.

## Local flashlight in native Vulkan

- Both stock clients read the same two-byte flashlight message. The adapter uses its on/off state and traces Sven’s collision geometry from the off-hand grip along its aim. The headset supplies the pose when hand tracking is unavailable or head mounting is selected. The lit point uses the reference distance falloff and an 80-unit radius. It lights static BSP and solid brush surfaces in both eyes and the scope. This point-light effect does not cast shadows. [Team Beef flashlight calculation](https://github.com/Team-Beef-Studios/xash3d-fwgs/blob/d9072f27e868c11fdb669722c5c027d4f9a85640/engine/client/cl_tent.c#L2640)
- All 18 isolated tests passed. The tests covered the flashlight state message, a blocked hand, a missed beam and distance falloff. Monado and Lavapipe accepted stereo and scope submissions on `svencoop2` with and without a supplied point light. Linux and both Windows builds compiled. Live aiming, visual comparison with the stock renderer and Steam Frame performance still need verification.

## Floating co-op scoreboard

- Holding the off-hand stick click opens the stock scoreboard on the headset panel. The adapter captures Sven’s complete window so the panel includes the scoreboard regardless of whether the game draws it through its HUD or VGUI. Releasing the stick returns to stereo. The menu chord takes priority, and focus or runtime loss releases the stock command. [Lambda1VR scoreboard screen mode](https://github.com/Team-Beef-Studios/Lambda1VR/blob/613de3e624ac57548167a26845d7a117c11d9a38/Projects/Android/jni/src/Lambda1VR/VrInputDefault.c#L70)
- All 18 isolated tests passed, including the hold threshold, menu chord cancellation, and focus loss. The software OpenXR probe submitted projection frames and floating panels using generated test pixels. The UDP wave check again preserved both arm lengths. Linux and both Windows builds compiled. The actual scoreboard layout and controller interaction still need verification in an authenticated co-op session.

## Controller push-to-talk

- Hold the off-hand grip and then press the second face button to run Sven’s stock voice chat command. Releasing either input stops recording. Menu, scoreboard, focus and tracking changes also release the controller command. A plain press and release continues to toggle the flashlight.
- The stock Linux and Windows binaries both contain the voice command pair. All 18 isolated tests passed, including the mocked control sequence for start and stop, grip release before button release, and tracking loss with the button still held. The fixed-length UDP VRIK check passed again. Linux and both Windows configurations built. The tests exercised controller state without opening a microphone. Live voice transmission still needs verification.

## Native Vulkan pixel staging

- Vulkan swapchains create command buffers and fences when the session starts. Native eye and scope passes draw into their swapchain images directly. The full-size OpenGL textures and mapped Vulkan transfer buffers are allocated only when those views need framebuffer capture. Floating menus and HUD capture still allocate staging on first use.
- The isolated Monado and Lavapipe probe submitted `svencoop1` to both eyes and the separate scope with no staging allocated for those views. In the same session it switched to OpenGL capture, verified both eye images’ orientation and submitted the scope. All 18 tests passed, Linux and both Windows builds compiled, and the UDP wave check preserved arm lengths. Memory use and foveated performance on physical Steam Frame remain unmeasured.

## Steam Frame launcher and i386 preflight

- The Linux launcher has a standalone preset for the native Vulkan stereo renderer and an i386 preflight for the same game copy and runtime environment. The preflight creates an OpenXR instance and queries Valve’s native controller profile, the Vulkan foveation extensions and the scope’s two-layer minimum. It also reports eye-tracked foveation when the runtime advertises it. Passing the preflight establishes runtime access and advertised capabilities. A gameplay session is still required to verify them on device. [Valve’s compatibility guidance](https://partner.steamgames.com/doc/steamhardware/steamframe/compatibility)
- In the GPU-isolated runner both the i386 and x86-64 baseline checks reached simulated Monado. The strict i386 check reported missing Frame capabilities as expected, and the strict x86-64 check rejected the architecture. A launcher fixture with the stock build hashes verified the preset, argument forwarding and environment overrides. All 18 isolated tests and the fixed-length VRIK wave passed.

## Deferred ordinary eye swapchains

- A native Vulkan session keeps the recommended eye sizes and format at startup. Foveated rendering allocates its own swapchains and shares a command slot per eye with the optional ordinary swapchains. The first native ordinary draw or OpenGL eye capture provisions the ordinary pair. A failed second allocation rolls back the first without destroying the existing command slots. Failed foveation releases the density targets before allocating the ordinary pair.
- The GPU-isolated Lavapipe probe forced a failed right-eye allocation, retried successfully, and submitted ordinary native stereo and stereo captured from OpenGL. It verified that both paths kept their existing command buffers. The Windows adapter variants compiled. Memory and fallback on the physical Steam Frame runtime remain unverified.

## Steam Frame preflight frame submission

- The i386 preflight now waits for a renderable frame, acquires both foveated eye images with their density maps, and submits the two eyes and a separate scope quad through the OpenXR compositor. It uses the same Vulkan eye render pass and foveation profile update as gameplay. The log distinguishes a valid eye-tracked frame from a fixed-foveation frame.
- The software-only Monado and Lavapipe run submitted the ordinary Vulkan equivalent from the i386 tool. The strict check correctly rejected that runtime because it does not advertise the required Steam Frame extensions. The actual density attachments and active eye tracking still need a headset run.

## VR text entry

- The off-hand grip and stick shortcut opens the controller keyboard on the existing panel. During gameplay, the command opens Sven’s chat first. In menus, users focus the stock text field with the pointer. The adapter sends SDL text and editing events to Sven and keeps keyboard trigger presses off the underlying game UI.
- Linux can request WayVR’s keyboard using the supported CLI. Builds with the OpenVR C SDK can request SteamVR’s keyboard through its overlay interface and pass completed text back to Sven. A missing provider leaves the in-game keyboard available.
- The isolated suite passed all 18 tests, including keyboard hit boxes, shift state and focus latch. The software OpenXR probe verified the keyboard pixels and panel orientation. A mock WayVR CLI recorded the show and hide requests, and a mock SteamVR interface returned the matching keyboard’s text. Linux and both Windows configurations compiled. Live provider behavior and Sven text-field entry still require an authenticated headset test.

### Remote held models

- Linux Sven 5.26 reads the current player’s weapon model index at offset `0xb4` in the Studio player state. The held-model path uses Studio table slots 5 and 4 for the indexed model lookup and header lookup. The adapter uses those callbacks to distinguish the held model from the player mesh within the same player draw.
- The stock crowbar and pistol bind their mesh vertices directly to the right-hand bone. The MP5 and crossbow use child bones. Dual Uzis have separate left and right hand geometry. The attachment pass reuses the corresponding stock-to-solved wrist motion while retaining the held model’s own offsets.
- The isolated UDP fixture checks the held-model draw and its native mesh capture, including rotation, fixed arm and attachment distances, and restoration of the stock bone matrices after rendering. Live held-model behavior remains to be verified.

## Optional headset recoil

- Reused Lambda1VR’s camera-only recoil model. The stock client still performs prediction, weapon events, and recoil decay. Both stereo render paths share the aim-angle conversion and add the same pitch, yaw, and roll when camera recoil is enabled. OpenGL headset roll now uses the same sign as the Vulkan view.
- The Sven 5.26 Linux and Windows clients copy clean view angles from the `ref_params_t` client angles at offset `0x80` and add prediction punch from `0xa0` and a separate event vector. Verified the Linux event vector at module offset `0xaa3bdc` and the Windows vector at RVA `0x645a88`. The adapters read the vector only on those builds and snapshot it before the stock callback decays it. Other builds use the prediction field alone.
- Body yaw, tracked weapon aim, scope, and network poses use the clean yaw. The setting adds recoil to the eye angles after tracking. The simulated tests cover default-off behavior, combined punch, and projection of a rolled eye. Live headset recoil still needs verification.

## Adjustable turning

- Reused Lambda1VR’s snap thresholds and quadratic smooth-turn response. `SVENVR_TURN_ANGLE` adjusts the snap angle or smooth rate and can disable stick turning. Sven keeps the previous default snap angle and maximum smooth rate. The smooth-rate calculation still limits long frame times.
- Turning follows the turn stick action even when the weapon aim pose is unavailable. Snap turning requires centering the stick again after the turn action becomes unavailable. The turn updates the room-scale pivot before sending the co-op pose and contributes to the comfort mask only when smooth turning actually occurs.

## Windows x86 Steam Frame preflight

- The OpenXR capability tool builds for Win32 and shares the same undecorated loader imports as the game adapter. The Vulkan build can check and submit the same stereo and scope frames as the Linux i386 probe from inside the Windows compatibility environment.
- Frame submission requires a composition-layer limit of at least two. Strict Steam Frame mode also requires the native controller profile and Vulkan foveation capabilities. Standalone gameplay and controller tracking still need on-device verification.

## Stereo aim dot

- Adapted Lambda1VR’s traced aim-dot behavior to Sven’s predicted firing origin and braced aim. The client projects the first hit separately for both eyes and hides the dot in any eye with an obstructed sightline. The indicator is local, off by default, and suppressed while zoomed.
- The OpenGL capture and native Vulkan paths draw the dot into existing eye images. It takes no extra compositor layer. In-game weapon alignment still needs verification.
- All 18 isolated tests and the Linux and Windows builds passed. Monado with llvmpipe submitted native stereo with a synthetic dot. The OpenGL capture test checked the dot pixels in the selected eye, the other eye, and the next frame.

## Stereo aim beam

- Adapted Lambda1VR’s traced beam with its 2,048-unit range. Sven uses the same ray as the aim dot and starts the visible beam ten units along it. The two eye views each face their own beam ribbon toward the camera and test it against scene depth.
- Added `SVENVR_AIM_SIGHT` and the `svenvr_cycle_aim_sight` console command. The earlier `SVENVR_AIM_DOT=1` setting still works when the new setting is absent. Both styles yield to the scope while zoomed. The beam uses no separate OpenXR layer.
- The Linux and Windows builds and all 18 isolated tests passed. The software OpenGL probe checked visible and occluded beam pixels, unchanged depth, and GL state restoration. Simulated Monado submitted native Vulkan stereo with a synthetic beam. Live weapon and Steam Frame tests remain open.

## Weapon aim and grip calibration

- The viewmodel, shot command, and scope consume the same stabilized pitch and yaw. Added Lambda1VR-style pitch adjustment for weapons and a separate crowbar override. The default preserves the OpenXR controller aim. Sven’s throwables skip pitch adjustment and the RPG keeps its stock guidance sight.
- A stock Sven 5.26 dedicated server spawned the relevant weapons and returned their IDs. The crowbar is 1, RPG is 8, and hand grenades, tripmines, satchels and snarks are 12–15.
- Added visual forward, side and up offsets at the grip. They follow the aligned model axes, mirror the side offset for the left hand, and leave the firing origin and network wrist pose alone. Per-model defaults still need live calibration.
- Linux and both Windows builds passed. All 18 isolated tests passed, including pitch limits, mirrored offsets and scope aim reuse. The stock-server relay test again applied a fixed-length IK wave to the observer mesh and restored stock animation on death.

## Native Vulkan comfort mask

- Native Vulkan now applies the same movement and turning mask as the OpenGL capture path. Both paths share the pixel border calculation. The Vulkan pass clears four or fewer border rectangles in each eye after the scene and aim indicator. The scope, menu and HUD keep their own clear images.
- The mask uses the existing color attachment, including in the fragment-density-map render pass. Vulkan permits a clear edge to follow density fragment boundaries. [Vulkan attachment clears](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdClearAttachments.html)
- The Linux and Windows builds and all 18 isolated tests passed. The OpenGL probe checked the border pixels. The Vulkan mocks checked the clear rectangles on foveated render-pass configurations, and Monado with llvmpipe submitted native stereo with the mask and a separate scope. Hardware foveation still needs verification.

## Live controller preflight

- Added `--check-controllers` to the cross-platform Vulkan probe and `--check-frame-controllers` to the Linux launcher. The probe enables the same controller profiles and creates the same aim and grip actions as gameplay. A successful check reports both active interaction profiles and simultaneous aim and grip tracking. The strict Steam Frame check requires Valve’s native profile in both hands.
- The headset keeps displaying the initial stereo and scope test images while the probe waits for tracking. The probe reuses released images and avoids allocating or rendering new ones during that wait. [Khronos swapchain specification](https://raw.githubusercontent.com/KhronosGroup/OpenXR-Docs/main/specification/sources/chapters/rendering.adoc)
- Linux and both Windows builds and all 18 isolated tests passed. The remote Monado fixture reported both Index hands with tracked aim and grip. A headset-only run submitted stereo and then failed the controller check as expected. The Win32 executable reached loader discovery in a private Wine prefix. Native Steam Frame controller tracking still needs physical verification.

## Room-scale walking

- Adapted Lambda1VR’s body-walk mode to Sven’s stock movement commands. A fresh headset sample shifts the horizontal tracking origin and contributes bounded forward and side velocity after turning and controller-aim conversion. Vertical motion stays with the headset and physical crouch.
- The adapter consumes each sample once. Menus, tracking gaps, clock resets and abrupt tracking jumps start a new sample without sending displaced movement. Physical walking adds neither digital directional buttons nor artificial comfort masking. The default retains leaning and peeking.
- The isolated stock Sven dedicated server accepted an 80-unit-per-second strafe generated by the room-scale conversion, with all directional buttons clear. The test bot advanced 163.97 units and stopped at the wall, matching the human-hull trace. Live headset and authenticated co-op movement still need verification. [Sven movement API](https://sven-coop.github.io/CEngineFuncs)
- Linux and Windows builds and all 18 isolated tests passed. The separate stock-server relay test still drove a fixed-length IK wave over loopback and restored stock animation on death.

## Stereo wall clearance

- Adapted Lambda1VR’s eight-direction horizontal wall margin and corner fallback to Sven’s stock collision trace. Both eye paths must reach the corrected point. Near a side wall, the headset can still move parallel to it. The eye separation stays fixed.
- The height trace runs separately, so clipping a lean against a wall retains the requested crouch. A ceiling or floor can still stop vertical motion. The correction is confined to the stereo cameras.
- Linux and Windows builds and all 18 isolated tests passed. The collision regressions cover an open area, an oblique wall, parallel motion along a wall, an inside corner, a ceiling, and an invalid tracking sample. Live headset collision behavior still needs verification.

## Native Vulkan world sprites

- The stock entity callback now supplies sprite names, render poses, frame numbers, colors, opacity, and scale to the native renderer. The local IDSP loader decodes the installed v2 sprites, including timed groups and angled frames. The asset lookup tries the lowercase filename used on disk when a map spells it with capitals.
- Reused Lambda1VR’s per-eye billboard orientation. The Vulkan pass uses a cached atlas and the existing depth-tested opaque, alpha and additive pipelines. It draws the sprites in both eyes and the scope. Temporary particles and effects emitted outside the stock entity callback remain open.
- Linux and Windows builds and all 19 isolated tests passed. A scan decoded the first frame of all 470 installed sprites with an independent cache per asset. Software Monado submitted native stereo and a scope on `svencoop1` with its installed smoke and teleporter assets. Live gameplay effects and Steam Frame performance still need verification.


## Native Vulkan map beams

- Sven 5.26’s Linux engine calls `HUD_AddEntity` before sending type `3` to its own beam list. Its beam renderer reads the source at `0xb48`, target at `0x2cc`, mode at `0x2f8`, scale at `0x2f0`, animation fields at `0x30c` and `0x310`, and noise at `0x314` of the stock client entity. The point-to-entity mode reads the end link from `0x2e8`. Entity-to-entity mode also reads the start link from `0x2dc`.
- Adapted Lambda1VR’s beam flags, sprite animation and texture scrolling to the existing Vulkan world sprite pass. The path shares the atlas and depth-tested pipelines with the sprite renderer. Both eyes and the scope see the same animated beam centerline. Sven-specific texture effects and temporary beams still need support.
- Linux and both Windows build configurations passed. All 19 isolated tests passed. Simulated Monado and Lavapipe submitted two native `svencoop1` eyes and a separate scope with a synthetic beam using the installed `laserbeam.spr` asset. In-game map beam capture and physical-headset rendering are pending.

## Physical melee input

- Adapted Lambda1VR’s per-weapon movement thresholds for crowbar and pipe wrench swings. A stock Sven 5.26 LAN fixture equipped these weapons and reported IDs 1 and 20. Knife is not a stock Sven weapon. [Sven weapon list](https://wiki.svencoop.com/Weapons)
- Head-relative hand movement keeps room-scale walking from triggering a swing. Duplicate poses, stale data, tracking jumps and weapon changes need a fresh low-speed sample before another swing. A gesture supplies the stock primary button. The stock server remains responsible for the outcome of the attack.

## Aim-following scope placement

- Verified the stock Sven 5.26 IDs through a LAN server fixture that equipped the crossbow, sniper rifle, RPG, grenades, tripmines, satchels and snarks. The IDs already used by the adapter matched.
- Adapted the aim-line placement used in the Lambda1VR PC port. Both rendering paths send the same upright OpenXR quad in tracking space. Its normal faces the eye midpoint. Scaling the quad with grip distance keeps the angular size used by the scope projection. The centered headset-relative layout remains available and serves as a fallback when tracking is unavailable.
- All 19 isolated tests and the Linux and Windows builds passed. The simulated runtime accepted the aim-following scope layer with two native Vulkan eyes using Lavapipe. Physical-headset placement and live weapon zoom still need verification.

## Circular scope lens

- Adapted Lambda1VR’s circular scope mask and rim. The capture path sets the lens interior opaque even when Sven’s original framebuffer leaves its alpha clear. The native Vulkan path draws the rim and transparent corners after the zoomed scene and reticle. Both paths submit the scope with the OpenXR source alpha flag.
- Linux and Windows builds and all 19 isolated tests passed. The OpenGL capture probe read back the interior, rim, reticle and corners. Simulated OpenXR accepted separate Vulkan scope and stereo layers on the CPU renderer. Headset compositing still needs verification.

## Networked held-model joints

- Checked the bone tables of all 101 installed stock player models. Both wrist-to-shoulder chains use the supported direct hierarchy in every model. The held-model scan found forearm geometry in `p_egon.mdl` and alternative upper-arm and forearm names in models such as the crossbow and pipe wrench.
- The held-model pass carries the solved shoulder, elbow, wrist and head rotations through matching Studio bones. Each parent’s rotation moves its child’s pivot at the held rig’s original distance. A matching forearm can carry a model even when the model has no named wrist. The renderer restores the stock matrices after drawing.
- The stock dedicated-server relay drove a fixed-length wave and held-forearm mesh motion over UDP loopback before a death reset. All 19 isolated tests passed, including a shorter attachment rig and a cyclic hierarchy that must leave the original pose intact. Linux and Windows builds passed. Live headset and full weapon-roster rendering tests remain pending.

## Networked wrist orientation

- The optional relay now negotiates wrist pitch and yaw in addition to position and roll. Current clients request the new format after the legacy formats. The relay still sends the older packet to observers that requested it. The normal game input protocol stays the same.
- The observing client reconstructs the hand basis from the OpenXR grip convention and the handed stock Bip01 bones. It interpolates the rotations along the shortest arc and rotates the wrist and descendants about the solved pivot. Tests cover near-vertical poses and yaw wrap. [OpenXR grip conventions](https://registry.khronos.org/OpenXR/specs/1.1/html/xrspec.html#semantic-path-standard-pose-identifiers)
- Linux and Windows builds and all 19 isolated tests passed. The dedicated-server fixture checks the current and legacy relay formats, replays the new packets through UDP loopback, and checks orientation, fixed segment lengths, attached geometry, and death reset. Physical controller posing and authenticated headset-to-headset sessions still need verification.

## Native Vulkan temporary sprites

- Verified that both stock Sven 5.26 engines dispatch temporary render entities as type `2` through `HUD_AddEntity`. They use the same render origin and angles at `0xb48` and `0xb54` as normal entities. The native sprite pass also accepts local sprites linked through BSP fragments as type `4`.
- Reused the sprite atlas, frame selection, per-eye billboards, and depth-tested blending already used by the world sprites. Temporary and fragmented sprites use per-frame identity because multiple effects can share the same entity index. Sven still advances and expires the effects.
- Linux and Windows builds and all 19 isolated tests passed. In software Monado, a synthetic temporary entity using the installed muzzle flash sprite submitted in the same Vulkan frame as world smoke, a map beam, both eyes, and the scope. Live event capture, temporary beams, and particle effects remain open.

## Native Vulkan temporary point beams

- Both stock Sven 5.26 renderers maintain a 128-entry active/free beam pool. Its stride is `0x7c`, with the next link at `0x00`, texture clock at `0x34`, lifetime at `0x38`, and model index at `0x6c`. Linux locates the two beam pointers at module offsets `0x79aae40` and `0x79aae44`. Windows uses `0x685ec60` and `0x685ec64` for the pool and active list. The existing build checks gate both lookups.
- Snapshots point beams after Sven's stock effect pass. The bounded walk validates alignment and stops on a repeated or out-of-pool link. The Vulkan point-beam renderer shares its sprite atlas and depth testing across both eyes and the scope. Network entity attachments use the normal resolver. Temporary links to client entities use the coordinates Sven has already evaluated.
- Linux and Windows builds and all 19 isolated tests passed. The pool test covers expiration, a circular list, bad head and next pointers, and resolved client entity links. Simulated Monado with Lavapipe submitted an installed laser sprite through the synthetic active beam pool alongside a map beam, a temporary sprite, both eyes, and the scope. Live beam collection, rings, trails, and particles still need verification or implementation.

## Native Vulkan circular beams

- Adapted the ring, torus, disk and cylinder geometry from Lambda1VR to Sven's temporary beam pool. The expanding shapes use Sven's beam clock and the vertical endpoint difference. Entity-linked rings use the two endpoints as their diameter. Billboards share a centerline between the eyes, with per-eye ribbon width. Circular noise is approximated with a repeatable waveform, and each effect uses at most 64 panels.
- The renderer reuses the point-beam texture atlas, blending and depth tests. A fourth-corner correction lets the shared quad represent tapered and triangular panels such as cylinder sides and disk slices without updating vertex buffers.
- Linux and Windows builds and all 19 isolated tests passed. The geometry test covered closed edges, taper, disk centers and radius limits. Simulated Monado with Lavapipe submitted the synthetic circular effects in both eyes and the scope. Authenticated gameplay and physical-headset verification remain pending.

## Native Vulkan beam-follow trails

- The stock Windows and Linux engines allocate beam-follow nodes from their particle pool. The particle stride is `0x38`, with position at `0x00`, the next link at `0x10`, and expiry at `0x24`. A follow beam points to its list from offset `0x78`. Its stock renderer inserts a node as the source moves and updates the trail lifetime.
- The adapter reads the pool pointer and capacity only on the supported build. It copies live points after the stock effects pass, checks linked addresses against the pool, and stops on cycles or invalid links. Per-eye ribbons share the sampled centerline and keep adjoining edges joined. The native renderer uses the beam atlas and depth tests for both eyes and the scope.
- Linux and Windows builds and all 19 isolated tests passed. The trail test covered expired and duplicate samples, join geometry, brightness, cycles, and malformed links. Simulated Monado submitted the synthetic trail with an installed laser sprite using Lavapipe. Live projectile traces and standalone particles remain to be verified or implemented.

## Native Vulkan standalone particles

- Verified the stock standalone active-list pointer at module offset `0x79aae34` on Linux and `0x685dea8` on Windows. Its entries use the same `0x38` particle pool stride as beam-follow trails. The bounded snapshot checks membership, alignment, duplicates, lifespan, and palette indices. Sven maintains simulation and lifetime.
- Adapted Lambda1VR's distance scaling and end-of-life fade. Vulkan draws up to 2,048 instances of the existing sprite quad in one depth-tested batch per eye and scope. Colors come from the installed palette. The shader approximates the particle texture with a soft circular edge.
- Linux and Windows builds and all 19 isolated tests passed. Tests covered expiration, fade, palette bounds, cycles, corrupt links, and the draw limit. Simulated Monado accepted a synthetic particle burst and beam trail on Lavapipe. Live gameplay and the separate stock tracer effects remain pending.

## Native Vulkan tracer streaks

- Confirmed the tracer head at module offset `0x79aae2c` on Linux and `0x685deb0` on Windows by locating the stock allocation routines. The tracer list shares the `0x38` particle pool. Its color index is at `0x0c`, opacity byte at `0x0e`, velocity at `0x14`, length multiplier at `0x20`, and lifetime at `0x24`.
- Adapted Lambda1VR’s length, width, color, and additive blend rules. Sven continues to advance the stock simulation. A bounded snapshot rejects expired or invalid samples and uses the existing particle draw path for one instanced additive batch per eye and scope. The shader approximates the soft texture edge analytically.
- Linux and both Windows build configurations compiled. All 19 isolated tests passed, including tracer data, short-lived streaks, stale and invalid entries, cycles, and batch capacity. A synthetic tracer batch ran through both eye projections and the aim-following scope under simulated Monado and Lavapipe. Live weapon fire and physical headsets still need verification.

## OpenXR eye resolution

- Adapted Lambda1VR-PC’s eye scale range for Sven’s OpenGL, D3D11 and Vulkan paths. Both eyes share a scale capped by the runtime’s per-view and swapchain limits. Foveated swapchains and the ordinary fallback use those same extents, and the preflight runs the same calculation.
- Linux and both Windows build configurations compiled. All 20 isolated tests passed. Simulated Monado with Lavapipe used 320×240 per eye by default and 240×180 at a 0.75 scale. The scaled preflight submitted both eyes and a scope, and the native map probe submitted both eyes and its aim-following scope. Physical Steam Frame foveation still needs testing.

## Multisampled OpenGL capture

- Fixed the OpenGL capture path for scaled targets when Sven’s source framebuffer uses MSAA. OpenGL rejects a scaled multisample resolve. The adapter resolves at the source dimensions into a reusable texture that matches the source’s color encoding, then scales into the swapchain. This covers the eye, menu and scope capture paths. The native Vulkan world renderer still uses single-sample attachments.
- The scaled Vulkan transport probe reproduced the defect with a four-sample OpenGL framebuffer. The corrected probe passed with linear and sRGB four-sample attachments, and with a single-sample source. It verified both eyes, the scope lens and reticle, menu and keyboard pixels, HUD capture, and framebuffer and scissor restoration. Linux and both Windows builds compiled, and all 20 isolated tests passed.

## Native Vulkan MSAA

- Added opt-in 2×, 4× and 8× rasterization for both eyes and the native scope. The render pass resolves transient multisampled color directly into the single-sample OpenXR image. Each view shares one multisampled color and depth pair across swapchain slots. Its submission fence protects reuse.
- Checked the physical device's sample counts and image format capabilities before allocating attachments. Both eyes try the same sample count, with lower counts tried before dropping foveation. The resolve path preserves the runtime density map and creates subsampled attachments when required. The preflight exercises the same target creation and reports the sample counts used.
- Linux and Windows builds and all 20 isolated tests passed. The framebuffer test covered four-sample depth and color, single-sample resolve, retained density maps, and cleanup after failure. Under simulated Monado and Lavapipe, the preflight submitted eyes and scope at 4×. The native map submitted stereo and the aim-following scope at 8× and at the single-sample default. Foveated MSAA on Steam Frame hardware remains unverified.

## Wrist-mounted gameplay HUD

- Adapted Lambda1VR’s grip position, aim orientation, inward angles and weapon-hand docking to Sven’s stock HUD capture. The renderer partitions the uploaded HUD into four regions and submits only the occupied pixel bounds from each region. The lower corners move to the hands, while the upper and lower-center regions keep their original head-relative placement. When the runtime has too few layers, the renderer submits the complete HUD in its original position.
- The projection test verifies left and right placement, one-hand docking, tracking loss and the compositor layer limit with simultaneous scope use. Linux and both Windows builds compiled, and all 20 isolated tests passed. Simulated Monado accepted the split HUD layers from a synthetic stock-style HUD with stereo and the scope, using only llvmpipe and Lavapipe. Live HUD layouts and physical controllers still need verification.

## Seated and standing eye height

- Adapted Lambda1VR’s camera-only height adjustment for Sven. The existing recenter command sets the play posture. The optional offset moves the stereo eye pair together, and vertical traces against Sven’s geometry limit the motion to the available space. The tracked weapon, physical crouch threshold, shot origin and networked hand poses continue to use their existing coordinates. The wrist HUD and aim-following scope adjust their placement using the actual camera displacement.
- Linux and both Windows builds compiled, and all 20 isolated tests passed. Tests verified floor and ceiling clipping, stereo separation, and the wrist layer offset. The Vulkan map probe submitted stereo and the aim-following scope at +0.20 m and −0.20 m under simulated Monado and Lavapipe. The isolated stock-client attempt stopped at Steam authentication before opening a map.

## Steam launch and SDK staging

- Added the `linux-steam` CMake install component and an entry point for Sven’s stock `GAMEEXE` hook. Steam launch options select gameplay, the Frame preflight, controller verification or ordinary Vulkan diagnostics. The probe records its exit status in the mod folder. The installed launcher resolves its adapter and optional i386 OpenXR loader by searching that folder first, including when the game path contains spaces.
- Built the i386 Vulkan adapter, probe, and OpenXR SDK 1.1.57 loader in Valve’s Sniper SDK. The adapter and probe require glibc symbols through 2.27. The SDK resolved all dependencies with the separately built i386 loader present. Valve documents the use of FEX for x86 and Proton for the Windows client.
- In the isolated test, Sven’s stock Linux launcher ran the staged probe, which submitted stereo and a scope through simulated Monado and Lavapipe. The Frame-only preflight reported missing Steam Frame capabilities in Monado. The stock game loaded the staged adapter before stopping at authentication. Physical Steam Frame startup, controller input and foveated gameplay still need verification.

## Windows and Proton OpenXR preflight

- The Windows adapter can start the installed i386 probe in the game’s current Windows environment. It passes only the selected preflight arguments and log handles to the child, checks its exit status without waiting on the game’s render thread, and keeps the game in desktop mode for the diagnostic. The installer validates the probe and stages it beside the adapter.
- Both Windows builds compiled and all 20 isolated tests passed. A Wine fixture used the installed SDL proxy to start the real probe and capture its missing-runtime diagnostic. A synthetic probe verified argument routing, environment inheritance, paths with spaces, both output streams, one invocation per session and an untouched log during ordinary startup.
- GE-Proton 11-14 reached the simulated OpenXR runtime from the Windows probe. The separate-process Monado compositor returned `VK_ERROR_INVALID_EXTERNAL_HANDLE` at eye swapchain creation. An in-process i386 Monado runtime submitted stereo and a scope using Lavapipe and reported success. The Steam Frame profile and hardware foveation remain unverified.

## Impaired replay of the stock-server wrist stream

- Extended the stock dedicated-server fixture to emit 24 poses for current and legacy viewers and then report the sender’s death. The observer test uses the existing UDP delay, jitter, loss and reordering fixture with the production server’s full-wrist messages.
- The two visible rises took 125 and 200 ms on the simulated clock with 50 ms per network leg, jitter, one dropped sample in twenty and one reordered sample. Both arms and the held model retained their joint lengths. The observer returned to stock animation after timeout and after the later death message. It ignored a delayed pre-death pose.
- All 20 isolated tests passed, and the stock dedicated-server fixture passed on `svencoop1`. This test uses simulated poses and delay. Authenticated headset-to-headset verification remains open.

## Viewer recovery after a relay reset

- An opted-in viewer checks its subscription every four seconds during gameplay on the configured endpoint. An updated server reports a missing subscription, and the client clears its old pose history and joins again with a fresh nonce. Healthy subscriptions require no reply. The old subscription commands and wire formats still work with older plugins.
- A live plugin reload can leave the relay uninitialized until the first pose or subscription command. The relay can now initialize without precaching a model outside map load. The stock fixture retains its active scheduler timer while clearing state. The first run crashed after the fixture removed that timer from a scheduler callback. The corrected fixture required the server to stay alive after notification, and the rerun passed.
- All 20 isolated tests and the Linux and Windows builds passed. The stock server fixture reported the missing subscription and passed the fixed-length wave and death checks. The client test rejected delayed poses from the old nonce and accepted a sequence restart under the new nonce. A live reload during an authenticated match still needs verification.

## Live plugin reload fixture

- The isolated Sven 5.26 dedicated server ran `as_reloadplugin SvenVR` with its original sender and viewer bots still connected. The replacement plugin started without a map precache, reported the missing viewer subscription, and sent a full-wrist pose after the viewer subscribed again.
- The client replay consumed those recorded production messages over UDP, rejected a delayed pose for the previous subscription, and applied the replacement stream’s first pose to the same player slot at sequence 1. Both arm lengths stayed fixed. All 20 isolated tests passed. This test used stock server bots and a simulated Studio observer. An authenticated headset session remains unverified.

## Lambda1VR flashlight behavior and controller diagnostics

- Reused SvenVR’s existing two-hand weapon aim for the native Vulkan flashlight while braced and added Lambda1VR’s reverse-beam setting. The beam starts at the controller or headset selected by the existing flashlight mode and uses Sven’s existing world trace. [Lambda1VR-PC flashlight implementation](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L2017)
- The OpenXR controller probe reports the runtime’s bound sources. Steam Frame preflight also checks both controllers for active trigger, squeeze, thumbstick, thumbstick click, face and bumper inputs.
- All 20 isolated tests and Linux and Windows builds passed. Monado reported tracked aim and grip and localized binding names for simulated WMR. The reused Lambda1VR Index fixture exercised raising a hand and pressing and releasing the trigger, grip and stick. A software-rendered native map probe submitted stereo and the scope with a synthetic flashlight. Live flashlight handling and physical Steam Frame input remain unverified.

## Stock player models in the networked IK fixture

- Checked the stock server’s full-wrist messages against the installed Gordon, Barney, and Gina models, using the reference pose reader shared with the software renderer probe. The observer’s Studio hook moved both wrists, raised the right wrist and skinned vertices, preserved all parent-to-child lengths and kept every bone basis rigid. The production death message restored each reference pose exactly.
- The isolated stock-server fixture and all 20 isolated CTest checks passed. The software OpenXR renderer also submitted the installed Gordon model in stereo on `svencoop1`. The fixture uses reference-model matrices and simulated controller movement. Live animation in an authenticated headset match still needs verification.

## Stock held models in the networked IK fixture

- The stock-server wave now exercises the installed Egon forearm mount, dual Uzis, and crossbow through the observer’s Studio attachment hook. The fixture starts with the stock renderer’s bone-merge behavior on the reference models, then checks that the player and held geometry move, including both hand mounts on the dual Uzis. It checks rigid transforms, fixed joint lengths, and restoration of both sets of matrices on death.

## Named VR servers

- Linux and Windows clients accept a hostname and game port in `SVENVR_POSE_SERVER`. Startup resolves the name to IPv4 addresses. Pose transmission and model viewing stay tied to the configured port and the game’s current endpoint. Moving to another address clears the previous negotiation, subscription, and queued wrist poses.
- The isolated tests checked localhost resolution, an unmatched peer, malformed endpoints, a hostname with two IPv4 addresses, and a reconnect before the next viewer poll. The stock server’s recorded pose messages traversed the UDP and Studio IK fixture using a hostname.

## Windows dedicated-server relay and automatic VR viewing

- An explicitly configured VR server now enables model viewing automatically for stereo clients. `SVENVR_AVATAR=0` starts with viewing off. A monitor-only client can still enable viewing in the console or set `SVENVR_AVATAR=1`.
- The stock dedicated-server fixture now runs the Windows server under Wine as well as the native Linux server. Both passed the current and legacy wave delivery, death reset, subscription recovery and live plugin reload. The Linux observer fixture replayed the Windows server messages and verified fixed player and held-model joint lengths.
- Both Windows build variants, the Linux build and all 20 isolated tests passed. The stock Linux client stopped at Steam initialization in the isolated runner. Live headset-to-headset verification still needs a signed-in Steam session.

## Vulkan density-map validation

- Query the device’s density-map format support and maximum fragment density texel size. Validate every runtime density image against both framebuffer dimensions before handing any of them to Vulkan. Gameplay falls back to ordinary stereo if the foveated targets are unusable. The Steam Frame preflight reports failure for that configuration. [Khronos framebuffer requirements](https://docs.vulkan.org/refpages/latest/refpages/source/VkFramebufferCreateInfo.html)
- If OpenXR reports a pending session loss during foveated eye setup, discard the in-progress swapchains and propagate the session loss. Tests cover a loss on initial swapchain creation and on the second eye’s profile update.
- Linux and both Windows builds and all 20 isolated tests passed. Software Monado and Lavapipe submitted ordinary stereo and the scope at 4× MSAA and rejected the strict Frame preflight because the runtime lacks the required extensions and profile. The native map probe also submitted both eyes and the scope at 4×. Hardware density-map rendering remains unverified.

## OpenXR swapchain wait failures

- OpenGL capture, native Vulkan rendering and the preflight now require a successful OpenXR wait before drawing to an acquired image. Gameplay requests a 250 ms wait and returns to the desktop when image acquisition, waiting or release fails. A timeout leaves the image untouched until the swapchain is torn down. [OpenXR swapchain rules](https://raw.githubusercontent.com/KhronosGroup/OpenXR-Docs/main/specification/sources/chapters/rendering.adoc)
- The mock tests cover successful acquisition and release, a positive timeout result, and pending session loss during acquire, wait and release. With simulated Monado and CPU rendering, injected timeouts caused capture, the native eye draw and the preflight to stop without drawing to or releasing the timed-out image. Ordinary stereo and scope submission still passed. Linux and both Windows configurations built, and all 21 isolated tests passed.

## Restart OpenXR inside the game

- Added the `svenvr_restart_openxr` console command for Linux and Windows. It queues a fresh OpenXR session on the render thread after a runtime loss or failed startup. The adapter releases held VR input, closes the keyboard and scoreboard, and recenters tracking. The game connection and co-op subscription stay in place. [OpenXR session lifecycle](https://raw.githubusercontent.com/KhronosGroup/OpenXR-Docs/main/specification/sources/chapters/session.adoc)
- The isolated software probe simulated loss during an open frame, recreated the session, and submitted both eyes and the scope again. This passed after regular capture and after the native map renderer allocated 4× MSAA targets. Linux, both Windows builds and all 21 isolated tests passed. The console command still needs verification in an authenticated headset session.

## Reproducible Steam Runtime payload

- Added a build command that uses a pinned Valve Sniper SDK image, compiles the Linux i386 adapter and OpenXR loader, and stages the launcher, native Vulkan preflight, and loader licenses. The build requires the Vulkan renderer and checks the staged binaries for i386 and unresolved libraries inside the SDK. The optional OpenVR SDK enables the SteamVR keyboard and includes its license. [Valve’s Steam Runtime SDK guidance](https://github.com/ValveSoftware/steam-runtime#building-in-the-runtime)
- Verified the build with OpenXR SDK 1.1.57. The adapter requires glibc 2.27, the probe 2.1, and the included loader 2.17. The staged probe submitted stereo and the scope through Sven’s stock Steam launcher in the software-only lab. A second run reported both simulated WMR controllers with aim and grip tracking and localized bindings. All 21 isolated tests passed. The payload still needs an on-device Steam Frame run.

## Animated first-person grip placement

- Added optional `SVENVR_VIEWMODEL_GRIP=1` alignment from the installed models’ animated Studio wrist. Supported names include the Bip01 hand, the revolver and rifle hand, and the Desert Eagle and Uzi wrist. It uses the same tracked mount and model offsets as the existing viewmodel path.
- The alignment translates the mesh without scaling it. Tests check both handedness modes, restoration of the render and lighting matrices, and rejection of a wrist position outside the supported range. Linux, both Windows configurations and all 21 isolated tests passed. Alignment during authenticated gameplay remains unverified.

## Gameplay haptics

- Reused the Lambda1VR PC firing pulse timings and strengths along with its directional damage response. The Sven adapter wraps the stock weapon event and damage callbacks and forwards the original arguments. Local player filtering keeps other players’ shots from vibrating the controllers.
- The Linux and Windows builds passed, including the Windows Vulkan configuration. All 21 isolated tests passed. They verify the 18-byte Sven damage message, callback forwarding, per-hand output, and the damage pulse duration cap. The stock Linux dedicated server still relayed full wrist poses over UDP to three installed player and weapon pairs with fixed joint lengths. Physical controller feedback still needs a headset test.

## Haptic interruption and remote head recovery

- Controller output tracks each hand independently. A weaker cue no longer cuts short a stronger one. The adapter stops gameplay pulses on opening a panel and stops the affected controller’s pulse when tracking drops. The runtime handles output on session focus loss. [OpenXR haptic stop rules](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrStopHapticFeedback.html)
- When a remote stream resumes during a fade, the head starts from the weight of the pose already on screen. After a full timeout, it starts at the stock animation and blends back into the tracked yaw and tilt. The joint position stays fixed.
- Linux and both Windows builds passed, as did all 21 isolated tests. Stock Linux and Windows dedicated servers relayed wrist poses with fixed joint lengths on the installed models. The isolated software OpenXR probe verified the simulated Index inputs and submitted stereo, scope and panel frames. Physical haptic output and live headset-to-headset play remain unverified.

## Native rendering for custom maps

- Native Vulkan now opens the active map through the game’s `COM_ExpandFilename` callback. This is the same callback exposed by Lambda1VR’s Xash3D engine. The Sven 5.26 Linux client calls slot 91 at `0x13ac9e` with a loose file name and output buffer. On Windows, the engine passes its client API table at `0x1dedeb88` to `Initialize` and slot 91 resolves a local file path at `0x1d199b0`.
- The native renderer uses the callback for referenced WADs, sky images, sprites, and Studio model textures. It can resolve files across the game’s different content directories. The isolated tests covered add-on and download paths, resolver precedence, traversal rejection, and a WAD in a different mount from the map.
- Linux and both Windows configurations built, and all 21 isolated tests passed. Valve’s Sniper SDK rebuilt the i386 Steam payload, and Sven’s stock launcher ran its ordinary Vulkan preflight with stereo and scope submission. The software OpenXR probe loaded a BSP placed only in the scratch downloads directory and submitted both eyes and the scope. The stock Linux dedicated server still relayed fixed-length wrist poses for three player and weapon pairs. Actual custom-server play on Steam Frame remains unverified. [Sven’s custom map layout](https://wiki.svencoop.com/Running_a_server/Installing_custom_maps) · [Valve’s custom engine guidance](https://partner.steamgames.com/doc/steamhardware/steamframe/engines/custom)

## Keep the full wrist format negotiated

- Once the server confirms the full wrist format, the sender refreshes one capability instead of probing three. The current server replies reliably to the full wrist probe and rate-limits each capability independently. A full wrist reply also refreshes support for the older formats. Discovery resumes if the current capability expires.
- Linux and both Windows configurations built, and all 21 isolated tests passed. The stock Linux and Windows servers selected the reliable reply for the full wrist probe and suppressed duplicates. Both then relayed the fixed-length wave under the UDP replay test. An authenticated match is still needed to verify the handshake under real client traffic. [Sven client command API](https://sven-coop.github.io/CClientCommand)

## Stock-server pose submission and full-range user IDs

- The observer accepts the full positive integer range of Sven’s connection user IDs. The per-field checks still bound wrist offsets, angles, sequence numbers, and subscription nonces. The client tests cover a maximum-length user ID and rejection of late packets after it disconnects. [Sven engine user IDs](https://wiki.svencoop.com/CEngineFuncs#GetPlayerUserId)
- The stock-server fixtures now pass commands tokenized by Sven through the production submission parser. They verify acceptance with a real bot connection ID, rejection of an out-of-range wrist and immediate retry, and full-wrist submission after plugin reload. Both platforms then relay the wave for UDP replay against the installed player and weapon rigs.
- Linux, both Windows configurations and all 21 isolated tests passed. The fixture exercises the parser with stock server bots. The engine’s connected-client command dispatch for the latest build still needs an authenticated session.

## Pose boundary and shipped model roster

- A hand just inside the supported pose radius can round to an integer offset beyond the server’s limit. The client now rounds toward the origin in this case so the observer keeps tracking the wrist. The server’s range checks and the observer’s fixed arm lengths still apply.
- The stock-server fixture accepts `--full-roster`. Both installed Sven 5.26 versions passed the replay with 101 player rigs and 35 arm-attached models. The fixture checks skinned vertex motion, rigid transforms, every parent-to-child length, and exact return to stock animation. It pairs each player with the crowbar and each weapon with Gordon. The two head-attached headcrab models are outside this arm test.
- Linux and both Windows configurations built. All 21 isolated tests passed. Both server rehearsals used private loopback and GPU isolation. The replay uses installed reference poses and still needs live animation and headset verification.

## WayVR keyboard visibility and fallback

- WayVR’s CLI can exit successfully without displaying the keyboard. The adapter now checks the visible overlay list for the keyboard’s exact name and opens its built-in keyboard if WayVR never shows it. A subprocess timeout also returns to the built-in keyboard. [WayVR CLI source](https://github.com/wayvr-org/wayvr/blob/5b6e49a5a285ca8c08daff37d2e3bffc42a38c0d/wayvrctl/src/helper.rs)
- Dismissing the overlay directly also clears Sven VR’s keyboard mode and leaves text entry to the game. Closing through Sven while the helper is still opening the keyboard queues a hide request after that helper exits.
- All 22 isolated tests passed, including mocked visibility, dismissal, close during startup and timeout. Linux and both Windows configurations built. The Valve Sniper payload still requires glibc 2.27 for the adapter. Live WayVR input focus and on-device text entry remain unverified.

## SteamVR keyboard completion

- The adapter gives the matching Done event a short window after Closed so a queue split across frames can finish delivering the submitted text. Close without Done cancels. An OpenVR quit event releases the keyboard provider and opens the built-in keyboard. [Valve’s keyboard events](https://github.com/ValveSoftware/openvr/releases/tag/v2.0.10)
- An isolated OpenVR library fixture covers masked input, UTF-8 text, a stale event from another keyboard, completion after a queue split, cancellation, and startup or runtime failure. All 23 isolated tests passed. Linux and both Windows configurations built. The Steam Sniper payload also built with OpenVR enabled. Live text entry through the SteamVR compositor remains unverified.

## Steam Frame keyboard and scoreboard buttons

- Exposed separate OpenXR keyboard and scoreboard actions. On Steam Frame, D-pad Up and right Y toggle the keyboard. D-pad Left and right X hold the scoreboard, including while zoomed. Either hand can use the shortcuts, and existing gestures remain available on all profiles. The Steam Frame controller preflight checks both new bindings. [Valve’s Steam Frame input paths](https://partner.steamgames.com/doc/steamhardware/steamframe/input)
- All 23 isolated tests passed. Tests cover the native paths on both hands and independent action reads. The software OpenXR probe also verified simulated Index grip, trigger, and stick behavior and submitted stereo and scope frames. Both Windows configurations and the Steam Sniper payload built. Native Steam Frame button behavior remains unverified on hardware.

## Controller tracking loss and held inputs

- Grip and aim spaces now require an active OpenXR pose action as well as valid tracking. An inactive trigger or grip now reports an unavailable input. This cancels the weapon gesture without sending a shot or reload and requires a genuine release before rearming it. Trackpad gestures use the same release rule after an inactive action. [Khronos pose actions](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrGetActionStatePose.html) · [Khronos action synchronization](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrSyncActions.html)
- All 23 isolated tests passed. The software Monado probe disabled a simulated Index controller with the trigger and grip still held, restored its tracking, and verified that both inputs stayed blocked until release. It then submitted stereo, scope, and floating panel frames through the CPU renderer. Both Windows configurations and the Steam Sniper payload built.

## Scope camera visibility and water fog

- Native Vulkan calculates a separate BSP visibility set and underwater fog for the scope’s camera. Independent visibility caches keep the stereo union and scope results available while the two cameras occupy different map leaves.
- All 23 isolated tests passed. The software OpenXR probe submitted 365 world triangles per eye and 376 in the scope on `svencoop1` with two camera positions. On `svencoop2`, the probe placed the scope camera inside a water brush and the eye cameras above it. The separate scope layer received fog while the peripheral view stayed clear. Linux, both Windows configurations, and the Steam Sniper payload built.

## Native Vulkan draw distance

- Reused Lambda1VR’s world far-clip calculation with the server’s current `zmax` from Sven’s movevars. Both eyes and the scope share that distance. If the value is absent or invalid, the projection uses the previous 8,192-unit default. [Team Beef’s renderer](https://github.com/Team-Beef-Studios/xash3d-fwgs/blob/d9072f27e868c11fdb669722c5c027d4f9a85640/ref/gl/gl_rmain.c#L334) · [Sven Co-op’s draw-distance variable](https://wiki.svencoop.com/Console/Variables)
- All 23 isolated tests passed. The camera test checks that the same distant point stays in range for both stereo and scope projection at the higher server setting. With the shipped `snd` map and its configured `sv_zmax 36000`, software Vulkan submitted both eyes and the separate scope through simulated OpenXR. Linux, both Windows configurations, and the Steam Sniper payload built.

## Networked IK after player slot reuse

- Extended the stock dedicated-server fixture to kick a sender after live plugin reload and connect a new bot in the freed slot. It captures the reliable retirement packet and the replacement’s first full-wrist pose using their actual Sven user IDs. The observer replay checks that delayed packets from the retired player have no effect before or after the slot is reused.
- The stock Linux and Windows servers passed the fixture, with Windows running under Wine. The Linux run replayed the server packets against 101 installed player rigs and 35 arm-attached models. All 23 isolated tests passed. The tests used private loopback and no host graphics devices.

## Translucent Studio entities in native Vulkan

- The Studio capture keeps non-opaque entities and applies Sven’s render amount. Native Vulkan uses the existing depth-tested alpha and additive passes in both eyes and the scope. Additive skin textures keep their blend mode and follow the entity’s render amount. A fully transparent entity emits no geometry. [Lambda1VR’s Studio blend rules](https://github.com/Team-Beef-Studios/xash3d-fwgs/blob/d9072f27e868c11fdb669722c5c027d4f9a85640/ref/gl/gl_studio.c#L2994)
- The isolated tests cover the client capture callback and Studio blend classification. A software Vulkan probe submitted Gordon’s installed Studio model with partial opacity on `svencoop1` through both render modes, including the separate scope. The Linux, Windows and Steam Sniper builds succeeded. Live entity-specific effects and cross-type transparency ordering remain unverified.

## Scope fallback preserves native stereo

- If a native Vulkan scope target fails to initialize, the adapter keeps the native eye targets and uses Sven’s zoomed OpenGL pass for the lens only. The first desktop pass still supplies the animated geometry for the Vulkan eyes. The lens is captured before HUD drawing when the stock HUD callback runs. Device loss retains the session stop path. [OpenXR projection layers](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrCompositionLayerProjection.html) · [OpenXR quad layers](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrCompositionLayerQuad.html)
- All 23 isolated tests passed. On `svencoop1`, the software OpenXR probe forced native scope target validation to fail and submitted an OpenGL-captured lens with native Vulkan eyes. It checked the lens alpha and verified the eyes allocated no OpenGL pixel staging. The same probe passed with the native scope target. Linux, both Windows configurations, and the Steam Sniper payload built. The fallback still needs a live Sven session on hardware.

## Vulkan depth memory for standalone rendering

- Each native eye and the scope now use one depth image across their swapchain framebuffers. Their submission fences serialize reuse, and each render pass clears the image. Depth images use transient usage when supported and prefer lazily allocated memory when the device exposes it. [Khronos tile-based rendering guidance](https://docs.vulkan.org/guide/latest/tile_based_rendering_best_practices.html)
- All 23 isolated tests passed, including framebuffer checks that attach the same depth view to each swapchain image for both single-sample and multisampled rendering. The software OpenXR probe drew consecutive stereo and scope frames on `svencoop1` at 1× and 4×. Linux, both Windows configurations, and the Steam Sniper payload built. The installed Linux entry script correctly reported that simulated Monado lacks the Steam Frame profile and foveation extensions, and its ordinary Vulkan mode submitted stereo and the scope. On-device memory and frame-time measurements remain open.

## Networked IK through glass

- The server’s player-model pose relay uses Sven’s glass-aware visibility trace. Stock Linux and Windows servers relayed a wrist pose through a `svencoop1` window and withheld it when the same brush was made opaque. [Sven’s trace API](https://sven-coop.github.io/CUtility)
- The observer replay used the exact packet captured through that window and verified wrist movement and fixed arm lengths. All 23 isolated tests passed. The stock-server fixtures ran on private loopback without graphics devices.

## Studio models and network poses on extended maps

- Native Vulkan captures animated Studio models across Sven’s extended map coordinates. The observer accepts legacy absolute wrist coordinates across the same range and retains its near-body check for stale poses. Player-relative packets retain their local offset limits. [Sven’s extended map limits](https://wiki.svencoop.com/Change_log/5.0#Game_engine)
- All 23 isolated tests passed. Tests move a player near the coordinate limit on two axes, apply both pose formats to the Studio mesh, check fixed arm lengths, and reject an invalid coordinate. A software Vulkan probe submitted the installed Gordon mesh at the extended coordinates to stereo and the scope using the `svencoop1` BSP as a fixture. Linux, both Windows configurations, and the Steam Sniper payload built.

## Shared transparency ordering in native Vulkan

- Translucent and additive brushes, Studio submodels, and sprites share one back-to-front sort for each eye and the scope. The sort uses view depth and breaks ties by blend mode and stable draw order. Opaque geometry still supplies the depth buffer. Particle and tracer effects keep their batched passes. [Lambda1VR translucent entity ordering](https://github.com/Team-Beef-Studios/xash3d-fwgs/blob/d9072f27e868c11fdb669722c5c027d4f9a85640/ref/gl/gl_rmain.c#L91) · [Khronos transparency ordering](https://docs.vulkan.org/samples/latest/samples/extensions/rasterization_order_attachment_access/README.html)
- All 23 isolated tests passed. A software OpenXR probe drew the stock `svencoop1` window, a translucent Gordon model and a sprite in both eyes and the scope. The draw log reversed the window and model order when their relative depth switched. Linux, both Windows configurations, and the Steam Sniper payload built.

## Controller profile handoff

- When OpenXR changes one hand’s interaction profile, its buttons, trigger and grip wait for an active release before rearming. The other hand keeps responding. If action synchronization fails, both hands report unavailable inputs and wait for release when synchronization returns. [OpenXR profile changes](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrEventDataInteractionProfileChanged.html) · [OpenXR action synchronization](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrSyncActions.html)
- All 23 isolated tests passed. The profile fixture changes one hand while both hold actions and checks that an inactive binding cannot release the latch. It also checks recovery after focus loss. The software Monado fixture verified trigger, grip and stick with simulated Index controllers, including a held-input tracking dropout and release, before submitting stereo, scope and panel frames. Linux, both Windows configurations, and the Steam Sniper payload built.

## Networked IK across map changes

- The observer tracks Sven’s reported level name alongside its connection. It clears the previous pose stream on loading or map changes, including before drawing an active old pose, and negotiates a fresh subscription when play resumes. The stock fixture changes from `svencoop1` to `svencoop2` and verifies that the relay discards its old subscriptions and restarts pose sequencing. [Sven server command API](https://wiki.svencoop.com/CEngineFuncs)
- The observer fixture keeps its UDP endpoints open as the level changes, replays a delayed old pose and the stock server’s first packet from the next map, and checks that only the new pose moves the fixed-length rig. The server recreates fake clients if the stock engine drops them during the transition. All 23 isolated tests passed. Linux, both Windows configurations, and the Steam Sniper payload built.

## Lambda1VR stick movement

- Adapted Lambda1VR-PC’s squared analog response for the two-handed layouts. Sven applies it to the existing radial stick magnitude so the player can steer at low speed and reach full speed diagonally. Stock movement buttons keep their previous activation thresholds for ladders and scripts. [Lambda1VR-PC movement input](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L1491)
- The isolated locomotion test covers the dead zone, partial diagonal input, and full deflection. All 23 isolated tests passed, and the Linux and both Windows desktop configurations built.

## Networked hand tracking recovery

- In an active pose stream, a newly tracked hand blends in from stock animation. If a packet arrives during the timeout fade, the viewer keeps the current arm pose on the arrival frame and blends back to tracking. Both hands keep their stock bone lengths. The isolated UDP replay checks both cases at the rendered Studio matrices.

## Stock relay tracking states

- After `svencoop2` loads, the stock-server fixture schedules one-hand loss, head-only tracking and recovery through the production pose command parser. The UDP replay checks the message sequence and hand masks, continuity on receipt, ongoing head tracking and fixed arm lengths in the Studio matrices. [Sven scheduler API](https://wiki.svencoop.com/Scheduler)
- A fresh stock Linux client launch inside the software-only runner exited at Steam authentication before connecting to the LAN server. The dedicated-server fixture and UDP observer run independently of Steam login.

## Vulkan loss during native and foveated rendering

- Native world draws now stop the VR session if Vulkan reports device loss while waiting on an eye or scope fence or uploading the world or Studio atlas. A loss during foveated setup aborts the current startup before ordinary Vulkan is attempted. Recoverable foveation setup failures still allow ordinary stereo. [OpenXR foveation profile result codes](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrCreateFoveationProfileFB.html)
- All 23 isolated tests passed. A Monado and Lavapipe probe submitted native stereo and scope frames on `svencoop1`. A second run injected one `VK_ERROR_DEVICE_LOST` at a render fence and confirmed that the probe stopped the native draw. Linux and both Windows builds passed. The fault injection did not access a hardware GPU.

## Geiger controller feedback

- The Sven 5.26 Linux client’s Geiger message callback at `0x0c9586` and the Windows callback at image address `0x10027010` both read one unsigned byte and multiply it by four. Sven VR wraps that message, forwards it to the stock client, and drives dominant-hand vibration from the reported distance. It uses Lambda1VR-PC’s strength bands and 50 ms pulse duration with a bounded timing interval independent of the stock audio. [Lambda1VR-PC Geiger haptics](https://github.com/ObeseCatLord/hlsdk-portable/blob/46340b7d599afab2bedd2ccfaeb7d0372e616e01/cl_dll/geiger.cpp#L172)
- The isolated checks cover message forwarding, malformed data, HUD and death resets, near and far vibration rates, and panel cancellation. All 23 tests passed. Linux and both Windows builds passed. Live radiation cues on physical controllers remain unverified.

## Scripted cameras on the floating screen

- Sven 5.26 compares the refdef view entity at offset `0xb0` against the player limit at `0xac` at Linux address `0x12ccfc` and Windows image address `0x10075180`. The adapter uses the same rule as Lambda1VR-PC to route a scripted camera to the floating screen and pause tracked gameplay input. The controller menu remains available. First-person stereo resumes when the view returns to a player slot. [Lambda1VR-PC cinema detection](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L678)
- All 23 isolated tests passed. A separate GPU-isolated refdef fixture confirmed that the adapter preserves a scripted camera’s supplied pose, requests the second stereo view after returning to a player, and keeps spectator rendering on the panel. Linux and both Windows configurations built. Authenticated map playback and Lambda1VR’s cinema fades remain open.

## Scripted camera fades

- Reused Lambda1VR-PC’s 0.2-second timing for the panel entrance, saved camera frame exit, and return to stereo. The last camera image is kept in an adapter-owned framebuffer. The fade runs in existing OpenGL capture and native Vulkan draws without requiring OpenXR color-scale support or another composition layer. A menu or loading frame clears the transition. [Lambda1VR-PC cinema sequence](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L650) · [Steam Frame OpenXR inventory](https://github.com/KhronosGroup/OpenXR-Inventory/blob/main/runtimes/valve_steamvr_frame.json)
- The private Monado and Lavapipe probe checked the saved camera pixels and fade in both captured eyes, and submitted the native Vulkan world fade on `svencoop1`. The isolated suite checks transition timing and foveated layer selection while fading. Authenticated map playback and physical Steam Frame validation remain open.

## Scoped stick movement and lens zoom

- Adapted Lambda1VR’s scoped movement-stick behavior. Each neutral-to-vertical gesture changes the inset magnification locally. Both renderers use the same adjusted projection. Movement buttons and analog movement from that stick are suspended while scoped, and centering the stick after unzooming restores walking. Sven receives its ordinary movement and firing commands, and its FOV still controls whether the scope opens. [Team Beef scope input](https://github.com/Team-Beef-Studios/Lambda1VR/blob/613de3e624ac57548167a26845d7a117c11d9a38/Projects/Android/jni/src/Lambda1VR/VrInputDefault.c#L590) · [Sven’s impulse commands](https://wiki.svencoop.com/Console/Commands/Impulse)
- A GPU-isolated command fixture confirmed that changing magnification leaves the original movement fields and impulse intact, preserves the original zoom reset, and requires neutral before stick walking resumes. Unit tests cover the lens limits, weapon changes, and controller input loss. Live scoped aiming still needs verification.

## Generic OpenXR bindings and digital fallbacks

- Added Valve’s documented Khronos Generic fallback alongside native Steam Frame and Touch bindings. Bound the physical trigger clicks on Frame, Index, Vive wands, Cosmos and PICO and grip clicks on Frame and PICO. The active analog paths keep control of the trigger and grip values. A digital click supplies the value when its analog action is unavailable. [Valve’s Steam Frame input guide](https://partner.steamgames.com/doc/steamhardware/steamframe/input) · [OpenXR registry](https://github.com/KhronosGroup/OpenXR-SDK-Source/blob/main/specification/registry/xr.xml)
- An isolated audit checked 383 distinct suggested bindings across 19 profiles against the OpenXR registry and Valve’s Frame documentation. The mock fixture checks both hands, both poses, generic face actions, and analog priority and digital recovery. Physical controllers still need validation.
- All 23 isolated tests passed. Software Monado exercised an Index trigger, grip, movement stick and controller tracking drop and recovery, then submitted stereo, scope and panel frames. Linux, both Windows configurations and the Steam Linux payload built.

## Networked IK after a teleport

- The server tracks the stock position of each sender while their last pose may still be visible. A discontinuous jump invalidates the queued sample and sends a reliable sequence reset. A movement allowance based on the time between checks keeps normal movement in the current stream. Short relocations within that allowance still use the usual bounded pose expiry. [Sven teleport behavior](https://wiki.svencoop.com/Trigger_teleport)
- The fixture verifies both a fresh command arriving after a jump and a queued pose invalidated by the relay before delivery. It checks a small move and a 512-unit stock reposition. The observer replays the reset with a delayed pre-reset pose and then applies a fresh sample through Studio with fixed arm lengths.

## Lambda1VR-PC one-controller movement and lean limit

- Reused the four-sample radial stick filter in the one-controller layout. The analog response tracks Lambda1VR-PC while staying within Sven’s movement speed at full diagonal deflection. Scope input, grip-shifted commands, and tracking loss clear the movement history. Sven’s ladder and map buttons still follow the raw stick thresholds. [Lambda1VR-PC’s stick filter](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L1501)
- Ported the optional horizontal lean limit and position-only recentering when gameplay resumes. The stereo camera and weapon use the same tracking origin. Set `SVENVR_LEAN_RADIUS=0.75` to use Lambda1VR-PC’s default radius. [Lambda1VR-PC’s lean limit](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L388)
- All 23 isolated CPU and mock tests passed, including the locomotion and avatar loopback tests. Linux, both Windows configurations, and the Steam Linux payload built. Both movement behaviors still need live headset verification.

## Networked IK when a teleport reset arrives late

- If a post-teleport pose reaches the viewer first, the reset drops pre-teleport interpolation and clears any fading wrist missing from the fresh pose. The viewer keeps the fresh head and wrist targets and their original expiry. Duplicate reset messages leave later interpolation intact.
- The UDP regression covers a reset crossing the 15-bit sequence wrap, loss of one wrist, head pose recovery, and a repeated reset. It checks both arm segments against their stock lengths. The stock-server fixture also replays the packets captured around a real server-side reposition in both orders.
- Stock Linux and Windows servers passed the fixture, with the Windows server running under Wine. The Linux replay also checked the fixed-length wave on 101 stock player rigs and 35 arm-attached models. All 23 isolated tests passed. Linux, both Windows configurations, and the Steam Linux payload built. No test accessed the host GPU.

## Headset-directed vertical swimming

- Adapted Lambda1VR-PC’s look-to-swim control. The stock Sven 5.26 Linux client’s water movement at `0x16a2d4` projects forward and side movement using the command angles before adding the vertical command at `0x16a38f`. Sven VR uses that vertical field to replace the VR stick’s contribution from the weapon angle with the headset’s pitch. The weapon aim and stock keyboard commands remain available. Jump, crouch, and explicit vertical input override looking. [Lambda1VR-PC’s water movement policy](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L1733) · [Valve’s water movement code](https://github.com/ValveSoftware/halflife/blob/master/pm_shared/pm_shared.c)
- All 23 isolated CPU and mock tests passed. The separate command fixture exercised the desktop movement callback with the headset pitched up and the gun pitched down. It verified the land and water commands, preserved the stock impulse and weapon angle, and checked the crouch override and setting. Linux, both Windows configurations, and the Steam Linux payload built. Swimming through a live map still needs verification.

## Room-anchored floating panels

- Reused Lambda1VR-PC’s level panel placement. The menu, built-in keyboard and scripted camera screen use a stable local-space anchor. It takes the recentered heading within 35 degrees of the player’s view and the current heading outside that range. The pointer intersects the same plane submitted to the compositor. Reopening the panel or recentering places it again. Tracking loss uses the head-relative panel, and the scoreboard stays head-relative for a quick glance. [Lambda1VR-PC’s panel placement](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/ref/gl/gl_openxr.c#L788) · [OpenXR quad layers](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrCompositionLayerQuad.html)
- The isolated tests check the exact compositor space and pose, placement on reopening, and controller intersection after moving. Software Monado submitted both a head-relative panel and a room-anchored keyboard panel on Lavapipe. Linux, both Windows configurations, and the Steam Linux payload built. Physical menu navigation remains unverified.

## Built-in keyboard editing controls

- Added arrow keys, Home, End, Delete, and Tab to the floating keyboard. Hold the trigger over an arrow key, Delete, or Backspace to repeat it. Leaving the key or losing tracking stops repetition and requires a fresh press. Key labels scale to fit their buttons. The editing controls emit standard SDL key events and leave the keyboard open. [SDL keyboard events](https://wiki.libsdl.org/SDL2/SDL_KeyboardEvent)
- All 23 isolated tests passed. A separate SDL fixture checked the press and release events for each new control. Software Monado submitted the anchored keyboard panel on Lavapipe and the staging pixels showed the highlighted editing key. Linux, both Windows configurations, and the Steam Linux payload built. Live Sven chat and menu editing still need headset verification.

## Networked IK when a player pauses VR input

- Opening a menu, scoreboard, or keyboard, entering a scripted camera, or losing OpenXR focus sends one stop command to the configured pose server. The plugin clears the sender’s queued pose, preserves the submission rate limit, and sends the reliable reset to model viewers. Tracking then resumes on the same stream. Old plugins and lost stop commands use the normal viewer timeout.
- Stock Linux and Windows dedicated servers accepted the stop through the command parser, rejected a malformed stop and an early resubmission, and sent one reset for duplicate stops. Both packet captures restored the stock player and held weapon poses on the UDP observer, then resumed fixed-length IK. The Linux replay checked 101 stock player rigs and 35 arm-attached models. [Sven server command API](https://sven-coop.github.io/CEngineFuncs)
- All 23 isolated tests passed. Linux, both Windows configurations, and the Steam Linux payload built. No test accessed the host GPU.

## Steam Frame foveation levels

- Native Vulkan and the Steam Frame preflight share the configured foveation level. Low, medium, and high apply to both the eye-tracked profile and its fixed fallback. Level 0 skips foveation and keeps ordinary stereo and the scope. If the runtime signals pending session loss while creating the eye-tracked profile, initialization stops and cleans up both profile handles. [Valve’s foveation extensions](https://partner.steamgames.com/doc/steamhardware/steamframe/engines/custom#foveated_rendering) · [OpenXR profile creation](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrCreateFoveationProfileFB.html)
- The mocks verify profile strength, gaze fallback, and cleanup on pending session loss. Software Monado reported the high setting, diagnosed disabled foveation in the strict Frame check, and submitted level-0 stereo and scope using Lavapipe. All 23 isolated tests passed. Linux, both Windows configurations, and the Steam Linux payload built. Frame performance in an on-device session remains unverified.

## Session loss during swapchain and world setup

- OpenXR session-loss results now stop setup at the failing call, including while counting swapchain images. A begun frame is ended without layers before the graphics and OpenXR resources are destroyed. Native Vulkan keeps the device-loss result from geometry, lighting, and sky setup so the adapter can stop before trying a fallback draw on that device. [OpenXR swapchain image enumeration](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrEnumerateSwapchainImages.html) · [Vulkan result codes](https://registry.khronos.org/vulkan/specs/latest/man/html/VkResult.html)
- Mock tests verify that pending loss rolls back the partial eye swapchain and that teardown closes a begun frame. A separate software-only fault injection stopped swapchain setup on pending session loss and stopped a native `svencoop1` frame when vertex buffer allocation reported device loss. The ordinary Monado probe still submitted stereo and the scope after a simulated restart. All 23 isolated tests passed. Linux, both Windows configurations, and the Steam Linux payload built.

## Scope fallback during controller aim loss

- The zoomed inset falls back to a centered quad using Sven’s ordinary aim when the weapon controller loses tracking. The peripheral view keeps its normal FOV, the lens keeps its magnification, and tracked aim takes over again with a fresh stabilization sample. [GoldSrc refdef fields](https://github.com/ValveSoftware/halflife/blob/master/common/ref_params.h)
- An isolated command fixture checked controller loss and recovery, stock shot angles and origin, and the peripheral FOV sent to the engine. Software Monado submitted the native scope and the OpenGL scope fallback with native stereo on `svencoop1`. All 23 isolated tests passed. Linux, both Windows configurations, and the Steam Linux payload built. Live scope handling still needs a headset session.

## One-controller flashlight and voice

- In the one-controller layout, hold grip for the usual 200 ms shift and center the thumbstick. A right flick toggles Sven’s flashlight. Holding the stick left transmits voice until you release grip, return toward center, or lose tracking or focus. The shortcuts leave vertical weapon cycling, physical bumpers, and Vive wand pad clicks available. [Valve’s controller input paths](https://partner.steamgames.com/doc/steamhardware/steamframe/input)
- The isolated controller tests cover the neutral latch, one-shot flashlight pulse, voice release, and trackpad behavior. An isolated command fixture checked the flashlight impulse and voice commands with either hand dominant. The software Monado test now waits for initial profile events before sending held inputs. It verified Index trigger, grip and stick, tracking loss and recovery, and stereo, scope and panel submission. All 23 isolated tests passed. Linux, both Windows configurations, and the Steam Linux payload built.

## Pose sharing for a listen-server host

- Set `SVENVR_POSE_SERVER=loopback` when hosting and playing in the same Sven process. The adapter accepts the engine’s in-process loopback address and uses Sven’s existing game connection for pose sending and viewing. Other players still use the hostname or IPv4 address and game port they connect to. Switching away from the selected endpoint clears the old pose capability and connection state. [GoldSrc network address types](https://raw.githubusercontent.com/ValveSoftware/halflife/master/common/netadr.h) · [Sven’s listen-server setup](https://wiki.svencoop.com/Running_a_server)
- A new isolated listen-host fixture exercises sender negotiation, packet delay and reordering, fixed-length Studio IK, and native mesh capture with a simulated loopback address. The endpoint test checks that the listen setting only uses in-process sessions and that a separate local dedicated server continues to use the IPv4 setting.
- All 24 isolated tests passed. The stock Linux and Windows dedicated-server fixtures still passed, with Linux replaying the wave on 101 installed player rigs and 35 arm-attached models. Linux, both Windows configurations, and the Steam Linux payload built. The listen-host path still needs an authenticated Sven client test.

## Lambda1VR-PC backpack weapon selection

- Adapted Lambda1VR-PC’s weapon selection and shoulder reach. The crowbar remains the default, and `SVENVR_BACKPACK_WEAPON` accepts Sven’s pipe wrench or disables the gesture. The draw and return reuse the existing inventory ownership check, selection acknowledgement and stock commands. The dominant-hand zone uses Lambda1VR-PC’s wider threshold except in Alt2, where the dominant hand controls the flashlight. [Lambda1VR-PC backpack logic](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L305)
- All 24 isolated tests passed. Controller coverage includes the wider shoulder boundary, ownership, grip release and returning to the previous weapon. Linux, both Windows configurations, and the Steam Linux payload built.

## Pose sharing through Sven’s Steam relay

- Friends joining a listen server through Steam can set `SVENVR_POSE_SERVER` to the host’s `STEAM_1:X:Y` address. Both stock 5.26 engines use address type 7 and store the Steam ID words at offsets 24 and 28. The adapter compares the complete account ID before sending probes or poses. The host continues to use `loopback`. [Sven’s Steam relay syntax](https://wiki.svencoop.com/Change_log/5.19)
- A GPU-isolated probe invoked the stock Linux parser and checked both public-universe prefixes against the adapter. The endpoint test also covers neighboring accounts, different universes, malformed addresses, and capability reset on reconnect. The simulated Steam-peer wave reached fixed-length Studio IK over the fixture’s UDP bridge. Live authenticated Steam relay play remains unverified.

## Controller aim sight selection

- Adapted Lambda1VR-PC’s off-hand stick double-click to cycle the beam, dot and off modes from the headset. Two short presses within 350 ms complete the cycle on the second release. The existing scoreboard hold and scoped stabilization click use the same button in their respective contexts. Opening a panel or losing tracking cancels a pending pair. [Lambda1VR-PC click handling](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L1006)
- The GPU-isolated tests cover quick taps, scoreboard-length holds, interrupted input and timer wraparound. All 25 tests passed. The software Monado smoke test verified simulated Index input and stereo, scope, and panel submission. Both Windows variants, the Linux adapter, and the Steam Linux payload built. The stock client exited during initialization because Steam authentication was unavailable inside the isolated runner.

## Match the player speed limit in VR movement commands

- Ported Lambda1VR-PC’s proportional speed limiting after combining VR movement with stock input. Sven 5.26 exposes `GetClientMaxspeed` at engine table slot 46 on Linux (`hw.so` address `0x12ca30`) and Windows (`hw.dll` image address `0x1d1af00`). When a stick, room-scale step or VR swim input contributes to the command, the adapter uses the reported limit and scales all three axes together. The movement buttons still reflect the player’s input. [Lambda1VR-PC’s command limit](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L1627)
- All 25 GPU-isolated tests passed. An isolated probe called the stock Linux callback and exercised the adapter’s command hook with combined keyboard, stick and room-scale input. It verified the speed and direction after a limit change and checked that keyboard-only commands retain their values. Linux, both Windows configurations and the Steam Linux payload built. Live map behavior under a changing player speed limit still needs verification.

## Smooth elbow transitions during pose tracking changes

- The stock and tracked elbow directions can oppose each other during tracking loss or recovery. The viewer now rotates between those directions around the shoulder-to-wrist line. When the directions oppose each other exactly, it takes the arc that lowers the elbow when possible. The wrist still follows the existing blended target, and every arm segment keeps its original length.
- A regression fixture checks intermediate elbow positions, exact wrist placement, and fixed arm and wrist-child lengths. The previous solver failed this fixture at the midpoint.
- All 25 GPU-isolated tests passed, including the regression under address and undefined-behavior sanitizers. The stock Linux and Windows dedicated servers relayed simulated waves. The Linux replay preserved joint lengths on 101 player rigs and 35 arm-attached models. Linux, both Windows variants and the Steam Linux payload built.

## Smooth poses on busy co-op relays

- The observer bases pose interpolation on two consecutive slow arrival gaps, with a 200 ms cap. Wrist position and rotation and head yaw and tilt use that interval. Ordinary or isolated late arrivals use the default 85 ms. Gaps that already trigger tracking fade and changes of player generation or coordinate space reset the cadence estimate.
- The observer regression delivers a wave at 160 ms intervals. It checks that the first slow gap remains responsive, the wrist and head keep moving after the ordinary 85 ms window on the next slow gap, and an out-of-order sample leaves the transition intact. Arm lengths stay fixed.
- The previous viewer failed the slow-cadence regression. All 25 GPU-isolated tests now pass. Both stock dedicated-server relay fixtures passed, including their existing impaired-network latency checks. The Linux replay preserved joint lengths on 101 player rigs and 35 held models. Linux, both Windows configurations and the Steam Linux payload built.

## Require neutral movement after controller reconnect

- Wait for a real neutral thumbstick sample or a lifted trackpad thumb after a profile change, focus loss, or inactive movement axis. A held axis cannot trigger turning or walking on reconnect. The gate is per hand. Trackpad clicks, grip and aim tracking, and separate actions keep their own state. [Khronos OpenXR action state](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrActionStateVector2f.html)
- The isolated controller tests cover a one-hand profile swap and an inactive axis returning deflected, while the other hand continues reporting its inputs. The software Monado Index test also verified reconnection with a tilted stick, followed by centering and successful reuse.
- All 25 GPU-isolated tests passed. Linux, both Windows configurations and the Steam Linux payload built.

## Verify co-op pose activity from the game console

- `svenvr_pose_status` reports whether the endpoint matched, the most recent relay capability, recent sender activity, and the viewer’s received and wrist-applied sample counts. Wrist counts advance once per sample even when both eyes draw the same model. The output omits server addresses, Steam account IDs, and subscription nonces.
- A GPU-isolated command fixture verified registration and printing through Sven’s console callback. The UDP wave test verified separate counts for received and applied poses, repeat draws, and pose expiry.
- All 25 GPU-isolated tests passed. Both stock dedicated-server relay fixtures passed. Linux, both Windows configurations and the Steam Linux payload built.

## Stop graphics startup when OpenXR reports a lost runtime

- Graphics procedure lookup now preserves `XR_ERROR_INSTANCE_LOST` and other runtime results. Session startup stops on runtime loss, including during optional eye-tracked foveation setup. The Vulkan device path skips queue setup after loss and cleans up any handles already returned. The Steam Frame preflight also stops when allocation returns a loss status. [Khronos OpenXR procedure lookup](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrGetInstanceProcAddr.html)
- Mock tests cover instance loss during required and optional foveation lookup, instance loss during Vulkan lookup, and a pending-loss result after Vulkan returns a device handle.
- An isolated Monado and Lavapipe run submitted ordinary stereo and scope frames. Injecting instance loss at Vulkan procedure lookup made the preflight exit with the original status before a Vulkan device or any swapchain was created. All 25 isolated tests passed. Linux, both Windows configurations and the Steam Linux payload built. Physical Steam Frame foveation remains unverified.

## Roll back a failed Windows adapter install

- The installer saves the current adapter, OpenXR loader, and probe before replacing any of them. If a replacement fails, it restores the files already changed and removes files added by the failed installation. If a file lock also prevents rollback, the error gives the directory containing the previous files.
- All 26 isolated tests passed. The installer tests simulate a locked adapter during a first install and during an upgrade, and verify recovery files survive a failed rollback. A separate isolated run installed the current Windows build using verified Sven 5.26 depot files, upgraded to the Vulkan build, and restored the stock SDL library.

## Limit reliable pose resets to the viewers that received poses

- The server distinguishes a sample it considered from a pose it actually sent. A reliable reset goes to a viewer only if the relay sent a pose since the previous reset. Retirement still reaches every viewer that received a pose on that subscription. A mode change with the same subscription preserves that history, and a new subscription or player clears it.
- The stock relay fixture now subscribes an out-of-range viewer through a teleport, pause, and disconnect. It checks that the out-of-range viewer entered the relay scan and received no reset or retirement. The visible viewer must still receive both.
- Both stock dedicated-server fixtures and all 26 GPU-isolated tests passed. The Linux replay preserved joint lengths on 101 player rigs and 35 held models.

## Bring over Lambda1VR-PC’s deliberate weapon-selection hold

- The default and Alt2 layouts now require a nearly vertical stick hold of 150 ms to start cycling weapons. The next steps are immediate after the stick centers, until four seconds pass without a step. The existing Sven inventory commands still determine the selected weapon. Setting the hold to zero restores immediate selection. The test covers a diagonal pass, the hold boundary, consecutive steps, idle timeout, and controller tracking loss. [Lambda1VR-PC weapon selection](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L1252-L1295)

## Opt into VRIK on a running game connection

- `svenvr_pose_share` enables sending and viewing on the current connection. The client matches the exact network endpoint, clears the selection on disconnect, and continues to start with pose traffic off unless an endpoint is configured. The console fixture checked command registration, toggling, and disconnect on the same endpoint. The manual-peer UDP wave fixture exercised the sender and Studio observer after selecting a peer without startup configuration.
- All 27 GPU-isolated tests passed. The Linux and Windows builds, the Windows Vulkan build, and the Steam Linux payload built. Both stock dedicated-server fixtures relayed a simulated wave. The Linux replay preserved bone lengths on 101 player rigs and 35 held models. Physical controllers, authenticated two-headset play and standalone Steam Frame operation remain to be verified.

## Keep stock text handling on other servers

- The pose viewer now checks the connected endpoint before consuming a relay message. The previous build swallowed a matching control marker from another server. The regression checks that Sven receives those messages on an unmatched peer, that ordinary messages reach Sven on the selected peer, and that the selected peer can still confirm the relay.
- The new console test exercises the built Linux adapter with a simulated engine table. It checks command registration, verifies that enabling pose sharing emits packets, and confirms that disabling it or disconnecting stops them. The stock Linux client launch in the private Xvfb session stopped before connection because Steam authentication was unavailable.
- All 28 GPU-isolated tests passed. Both stock dedicated-server fixtures relayed the fixed-length wave, and the Linux replay passed on 101 player rigs and 35 held models. Both Windows adapter configurations and the Steam Linux payload built.

## Verify floating menu submission in the Steam Frame preflight

- After submitting stereo and the scope, the Vulkan probe uploads a menu test image through the gameplay transfer code and submits it as a separate floating OpenXR quad. A failed menu transfer or composition now fails the preflight even when stereo succeeds. [Valve’s Steam Frame custom engine guidance](https://partner.steamgames.com/doc/steamhardware/steamframe/engines/custom)
- The stock Linux launcher ran the preflight through the packaged 32-bit probe inside the isolated runner. Monado and Lavapipe accepted the stereo, scope and menu frames. The generic controller check reported tracked aim and grip for both simulated Index controllers. Injecting a menu-layer rejection returned failure after successful stereo and scope submission. All 28 isolated tests passed, the Windows Vulkan probe built, and the Steam Linux payload built. Physical Steam Frame foveation and controller testing remain open.

## Fit more full-wrist poses into a co-op relay tick

- A viewer can now opt into a 53-byte full-wrist message. The server caches the part common to every viewer. The client uses the existing coordinate, rotation, sequence, and identity checks after decoding. The subscription still offers the earlier formats, and older clients and plugins stay interoperable.
- The stock server budget fixture compared both formats with 31 synthetic senders. Each compact tick fits 16 poses instead of eight maximum-length decimal poses. The longest gap fell from 200 ms to 100 ms within the existing 896-byte limit.
- Linux and Windows stock-server tests exercised compact subscriptions through the command tokenizer, then relayed a compact wave alongside the legacy stream. The replays held joint lengths through loss, reordering, and death. The Linux replay covered 101 player rigs and 35 held models. All 28 isolated tests passed. The Linux builds and both Windows adapter configurations built. Authenticated two-headset and standalone Steam Frame testing remain open.

## Exercise the full co-op pose roster on the stock server

- The new isolated crowd fixture fills all 32 slots with stock Sven bots. Every bot uses the production command parser to send 20 full-wrist poses and watches all 31 peers. The fixture captures the relay at Sven’s send API and checks every sender-viewer pair, each viewer’s tick budget, and the gap between relayed updates.
- Both stock server builds delivered both wave heights to all 992 pairs. Linux delivered at least 19 poses per pair with a maximum 170 ms gap. Windows under Wine delivered at least 18 with a maximum 193 ms gap. Both peaked at 848 bytes per viewer tick.
- The replay used real UDP loopback and the client’s Studio hook. It raised alternating teammates’ wrists separately, verified both wrist and head rotation, preserved the upper-arm and forearm lengths, and checked that all 31 rigs returned to stock animation after expiry. All 28 isolated tests passed. Authenticated two-headset gameplay and on-device Steam Frame verification remain open.

## Confirm a weapon choice with the VR trigger

- With fast switch disabled, cycling weapons in the default, Alt2, and one-controller layouts now arms the stock HUD confirmation. The adapter uses the local attack pulse already used by the Alt layout and strips it from the server-bound command. A trigger held while cycling or confirming cannot fire until it is released. Fast switch still sends the ordinary gameplay trigger. [Lambda1VR-PC confirmation logic](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L1296-L1309)
- The command fixture reproduced a shot with the old adapter when cycling and pulling the trigger together. The three updated layouts passed local confirmation, suppression of the stock HUD pulse, release-to-fire, and fast-switch checks. All 28 isolated tests passed and both Windows variants built. The stock HUD still needs to be checked in a live authenticated client.

## Require a genuine release after an OpenXR action drops out

- Boolean and analog actions now wait for neutral after they become inactive, including when the interaction profile stays the same. Release-triggered flashlight, weapon chooser, aim-sight, and wand shortcuts use the runtime’s input availability so losing an action cannot invoke them. Losing the push-to-talk button stops transmission. The pose reader also discards a sample returned with pending session loss. [Khronos action state](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrActionStateBoolean.html) · [Khronos space location](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrLocateSpace.html)
- The regression drops individual actions on one hand, leaves the other hand active, and verifies a held input stays blocked after recovery until a real release. An adapter fixture reproduced the old unintended flashlight toggle and verified cancellation and voice stop with the update. The software Monado Index test passed with live simulated controller input. All 28 isolated tests passed, both Windows variants built, and the Steam Linux payload built.

## Preserve gesture zoom when grip tracking drops out

- The crossbow and sniper scope retain their zoom when the headset or either grip stops reporting the distance used by the gesture. A tracked move past the release distance or a confirmed support-grip release still requests Sven’s ordinary unzoom. Manual secondary fire retains priority.
- The adapter fixture reproduced an unintended unzoom after a long grip outage on the previous build. With the fix, the zoom survived on stock aim, tracked aim returned when the controller recovered, and releasing the support grip closed the scope.
- All 28 isolated tests passed. Monado and Lavapipe submitted the native aim-following scope and the OpenGL scope fallback on the installed `svencoop1` map. Both Windows variants and the Steam Linux payload built. Live weapon gameplay and physical headset testing remain open.

## Clear a floating-menu drag after an interrupted release

- The adapter records a VR mouse-down only when SDL queues it. Releases use the last drag coordinates and retry if SDL declines the event, including during desktop frames after OpenXR stops providing frames. A filtered mouse-down does not leave an outstanding drag. [SDL event queue](https://wiki.libsdl.org/SDL2/SDL_PushEvent)
- The private X11 fixture filtered a mouse-up after pointer tracking loss. The old adapter left the drag outstanding. The updated adapter delivered the release on the next desktop swap, emitted no duplicate mouse-up, and ignored a filtered mouse-down. All 28 isolated tests passed, and both Windows variants built.

## Wait for the eye and scope draws before changing the native sky

- The native renderer waits for its eye and scope draws and the previous sky upload before replacing the sky. A timeout defers the change and preserves the current image for the next frame.
- On the installed `svencoop1` map, isolated Monado and Lavapipe submitted both eyes and the scope after changing `2desert` to `alien1` and after restoring the map's baked `morning` sky. The probe verified that an unsignaled scope fence defers the change. The old build failed that check. All 28 isolated tests passed, both Windows configurations built, and the Steam Linux payload built.

## Reuse Lambda1VR-PC's weapon-stick direction option

- Default and Alt2 users can set `SVENVR_WEAPON_STICK_UP_NEXT=1` to reverse the inventory cycle. The adapter uses Lambda1VR-PC's direction rule with Sven's stock inventory commands and the existing hold and confirmation logic. [Lambda1VR-PC input policy](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L1280-L1285)
- The controller fixture passed both directions through the hold, subsequent step, and idle reset. All 28 isolated tests passed. The Windows OpenGL and Vulkan builds and the Steam Linux payload built.

## Deliver a fresh pose when a viewer enters relay range

- The relay keeps a fresh pose eligible when a viewer is outside its 768-unit range. It can deliver that same sample once the players are close enough and the visibility trace passes. Out-of-range checks compare squared distances.
- The old relay dropped the sample in the stock-server regression. The updated Linux and Windows servers delivered it once after the viewer entered range through a stock glass window. The opaque window test still suppressed delivery.
- Isolated UDP replays preserved joint lengths across 101 player rigs and 35 held models. The 32-bot Linux server relayed at least 20 poses for all 992 sender-viewer pairs, with a 167 ms maximum gap. All 28 isolated CTests passed. Authenticated two-headset gameplay and physical Steam Frame testing remain open.

## Keep VR available when the Steam Frame Vulkan session is rejected

- The Steam Frame launcher prefers Vulkan and tries other OpenXR graphics bindings if the runtime rejects setup. On Windows those bindings are WGL and D3D11. Explicit Vulkan mode and the Frame preflight still require Vulkan. Session or device loss stops the setup attempt.
- Isolated 32-bit Monado with Lavapipe and llvmpipe rejected Vulkan session creation at the probe boundary, then submitted OpenGL stereo, scope, and menu frames. The probe verified that strict Vulkan and session loss stopped without another graphics binding. Ordinary Vulkan stereo, scope, menu, and session restart also passed.
- All 28 isolated CTests passed. Both Windows adapters and the Steam Linux payload built. The packaged launcher fixture verified the Vulkan preference and the explicit override. Physical Steam Frame and authenticated two-headset tests remain open.

## Keep native stereo when the scope cannot start drawing

- Native rendering prepares the Vulkan command buffer before acquiring the OpenXR image. If recoverable scope command setup fails, both eyes still submit and Sven captures the lens through OpenGL on the next frame. Native lens rendering can be attempted again when the scene changes. Device loss and swapchain ownership failures still stop the session.
- On the installed `svencoop1` map, the isolated probe injected a scope-only command setup failure. The previous build stopped stereo. The updated build submitted both native eyes through the failure and restored the lens on the next frame without using pixel readback for the eyes. The ordinary native scope run also passed.
- All 28 isolated CTests passed. The Windows Vulkan adapter and Steam Linux payload built. Physical Steam Frame and authenticated two-headset tests remain open.

## Resume native Vulkan after a failed BSP file changes

- A failed BSP read keeps Sven’s stock OpenGL eye capture available. The native renderer checks the failed file at most once per second and tries again after its file metadata changes. Successful maps stay cached without filesystem polling.
- The isolated probe submitted both OpenGL eyes with an incomplete BSP, then replaced that file at the same path. The new renderer resumed native Vulkan with the installed map’s textures, lightmaps, and sky. The old renderer kept rejecting the path. The probe also checked the retry interval across clock wraparound.
- All 28 isolated CTests passed. Both Windows adapters and the Steam Linux payload built. Physical Steam Frame and authenticated two-headset co-op remain open.

## Clear old avatar poses before the first draw after reconnecting

- The Studio hook validates the active pose connection before applying a cached wrist or head pose. A connection change clears the subscription and restores stock animation on that draw, even when reconnecting to the same address.
- The regression reproduced a stale raised wrist in the previous build when Studio drew between an observed disconnect and the next viewer poll or pose message. It now checks stock animation on that draw, rejection of the delayed old sample, and recovery on a fresh subscription.
- All 28 isolated tests passed. The Linux and Windows stock servers passed the relay and UDP replay. The Linux replay preserved joint lengths on 101 player rigs and 35 held models. Both Windows adapters and the Steam Linux payload built. Authenticated two-headset co-op and standalone Steam Frame gameplay remain open.

## Keep synthetic keyboard events valid and release their keys

- The adapter retries a rejected SDL key-up on later swaps, even after the OpenXR panel closes. A rejected key-down creates no release, and a destroyed window clears the pending release.
- The isolated SteamVR mock exposed unterminated text chunks with Sven’s bundled SDL2 and a CPU crash when the host’s sdl2-compat library received a synthetic `SDL_TEXTINPUT` event. Each chunk now ends with a null byte and keeps UTF-8 characters intact. The adapter declines synthetic text on sdl2-compat. [SDL2 compatibility event conversion](https://github.com/libsdl-org/sdl2-compat/blob/release-2.32.72/src/sdl2_compat.c)
- The isolated fixture received the exact SteamVR mock text and Enter release with bundled SDL2. The host compatibility layer canceled cleanly without a crash. All 28 CTests passed, both Windows adapters built, and the Steam Linux payload built. Physical SteamVR and WayVR keyboard testing remains open.

## Keep eye-tracked foveation available after startup

- Both Vulkan eye swapchains start with the fixed profile. The adapter keeps the eye-tracked profile and requests it when rendering a frame. If the runtime rejects either eye’s update or gaze is unavailable, the adapter restores fixed foveation on both eyes. [Khronos eye-tracked foveation specification](https://raw.githubusercontent.com/KhronosGroup/OpenXR-Docs/main/specification/sources/chapters/extensions/meta/meta_foveation_eye_tracked.adoc)
- The mocked runtime rejects gaze-based updates before gaze is ready. The prior build failed to create the eye pair in that test. The current build creates both eyes, restores both fixed profiles after an interrupted right-eye update, and switches both eyes to tracked mode once updates succeed.
- All 28 isolated CTests passed. The software preflight submitted ordinary Vulkan stereo, scope, and menu frames. Both Windows adapters and the Steam Linux payload built. Physical Steam Frame foveation and authenticated two-headset co-op remain open.

## Keep a missing trackpad position out of controller shortcuts

- Windows Mixed Reality’s separate trackpad no longer borrows the thumbstick position when OpenXR loses the trackpad axis. The thumbstick continues to work. A pressed pad with no valid position clears its current action and waits for a physical release before accepting another click.
- Vive wand clicks still use the shared trackpad axis. Losing that input during a grip-and-pad click cancels the pending menu or keyboard shortcut.
- The previous build failed the WMR dropout regression. The updated fixture passed unavailable-position clicks, held recovery, and Vive gesture cancellation. All 28 isolated CTests passed. The software Monado Index smoke test, both Windows builds, and the Steam Linux payload also passed. Physical controller and authenticated co-op tests remain open.

## Match Lambda1VR-PC’s two-handed aim range

- Two-handed aim requires valid aim and grip poses from both controllers and 15–50 cm of separation. Outside that range, the weapon returns to the dominant hand’s aim. Tracking recovery requires a fresh support-hand squeeze. [Lambda1VR-PC weapon pose](https://github.com/ObeseCatLord/SevenKewp/blob/2bd506a9ead4a969d3cac34cd7bae07eab39500b/cl_dll/vr_client.cpp#L286-L305)
- Crossbow and sniper proximity zoom now pauses automatic toggles during either hand’s aim or grip outage. The previous adapter unzoomed during the aim-only dropout fixture. The updated adapter kept the zoom, restored tracking, and accepted the normal release gesture.
- All 28 isolated tests passed. The simulated Monado Index smoke test passed, and both Windows variants and the Steam Linux payload built. Physical weapon behavior, standalone Steam Frame, and authenticated two-headset co-op remain open.

## Retry a dropped pose stop once while the sender stays paused

- The client retries an unreliable pose stop after 125 ms while the same connection remains paused. Resuming gameplay cancels the pending retry, even while the next pose is rate limited. Expired poses and older relays retain their ordinary timeout behavior.
- The UDP fixture dropped the first stop and applied the retry's reset before the pose timed out. The stock Linux and Windows dedicated servers handled a delayed duplicate without a second reset, then accepted the next pose on the same connection.
- All 28 isolated tests passed. The Linux replay preserved joint lengths on 101 player rigs and 35 held models. Both Windows builds and the Steam Linux payload built. Physical Steam Frame and authenticated two-headset co-op remain open.

## Match Lambda1VR-PC’s swimming direction

- Applied Lambda1VR-PC’s head-pitch swimming to the complete movement direction. Sven’s water movement projects the ordinary command axes through the weapon angles. The adapter compensates for that projection while keeping the weapon aim and stock movement command format. The correction is bounded near vertical weapon angles, which can reduce horizontal swim speed. [Lambda1VR-PC’s head pitch](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L1733)
- The isolated locomotion test covers forward, reverse, strafe, mismatched weapon and headset angles, straight-up swimming, and manual depth. The desktop command fixture verified upward steering with the headset pitched 60° up and the weapon aimed 30° down, preserved the stock impulse and land movement, and exercised the crouch override and setting. Live underwater play remains unverified.

## Smooth the elbow when a tracked wrist crosses its outward direction

- The outward elbow direction used by the observer loses its projection and reverses as the wrist crosses that direction. The solver now blends toward Sven’s animated elbow near the crossing. The wrist reaches the same target, and the original lengths govern both arm segments and the wrist’s child bones.
- The previous solver snapped during a 241-sample wrist sweep. The corrected solver passed the sweep under address and undefined-behavior sanitizers. All 28 GPU-isolated tests passed, and the Steam Linux payload and both Windows configurations built.
- Stock Linux and Windows Sven 5.26 servers relayed simulated waves. The impaired UDP replay reached the Studio draw in 125 ms on both runs, with one dropped and one reordered pose. The full Linux replay preserved every joint length on 101 player rigs and 35 held models. An authenticated two-headset session and physical Steam Frame testing remain open.

## Try the alternative Vulkan foveation layout

- Gameplay and preflight retry both foveated eyes with subsampled images if OpenXR rejects the non-subsampled layout or its format. The retry requires the META swapchain extension and enabled fragment density maps. If only the second eye fails, the first is destroyed before the pair is recreated. Both paths report the selected layout. [Valve’s foveation guidance](https://partner.steamgames.com/doc/steamhardware/steamframe/engines/custom#foveated_rendering) · [Khronos Vulkan swapchain creation](https://raw.githubusercontent.com/KhronosGroup/OpenXR-Docs/main/specification/sources/chapters/extensions/meta/meta_vulkan_swapchain_create_info.adoc)
- The mock rejected only the right eye and verified rollback and a matched subsampled pair. It also checked that session loss stops the attempt and that a runtime without the META extension gets no subsampled request. All 28 isolated tests passed. The 32-bit Monado and Lavapipe preflight submitted ordinary stereo, scope, and menu frames. Both Windows configurations and the Steam Linux payload built. Foveated submission on physical Steam Frame remains open.

## Gauss charge and firing haptics

- Verified the stock Sven 5.26 event registrations and the fire and spin argument fields on both platforms. Linux binds `gauss.sc` at `0xc60e4` and `gaussspin.sc` at `0xbb372`. Windows binds them at image addresses `0x1001c7a0` and `0x1001d6f0`. The callbacks retain the stock handlers and read the damage and pitch fields at `0x30` and `0x38`.
- Local spin events renew a short dominant-hand vibration. A zero-damage event ends the charge without a shot pulse, while a shot uses Lambda1VR’s 120 ms pulse at 0.5 strength. A weapon change, death, or a 750 ms gap in spin events clears the charge. [Lambda1VR-PC firing haptics](https://github.com/ObeseCatLord/SevenKewp/blob/2bd506a9ead4a969d3cac34cd7bae07eab39500b/cl_dll/weapons/ev_hldm.cpp#L907-L915)
- The callback and OpenXR mocks checked remote event rejection, local start and stop, the missing-event timeout, death, charge renewal, and gameplay suspension. All 28 isolated tests passed. Both Windows builds and the Steam Linux payload built. Physical Gauss haptics remain unverified.

## Retry visibility for a fresh co-op pose

- The pose relay now retries an obstructed sender-viewer pair after 75 ms while the same sample is within its 300 ms delivery window. Once sent, the sample is marked delivered. Solid cover still blocks poses, and each relay tick keeps its existing byte limit.
- The previous relay failed the stock-window regression when the window became transparent and the sender had published no newer sample. Both Linux and Windows stock servers now delivered the newly visible sample once and kept an expired sample hidden. The UDP replay raised and lowered the wrist with fixed joint lengths across 101 player rigs and 35 held models on Linux.
- The 32-bot Linux run delivered at least 20 poses for each of 992 directed pairs, with a 164 ms maximum gap and 848 bytes per viewer per tick at peak. All 28 isolated tests passed.

## Windows installer archive and preview packages

- Added a CMake install component and ZIP builder for an i686 MinGW build. The archive stages the adapter, x86 probe, matching OpenXR loader and upstream notices, installer, and README. The installer can find the binaries beside its script. It still accepts explicit build paths.
- Built a fresh Vulkan-enabled Windows package, installed it twice into a scratch copy of the verified Sven 5.26 binaries, and checked that the original game binaries and saved SDL DLL kept their contents. The packager rejected the stock SDL DLL when passed as the OpenXR loader. All 28 isolated tests passed.
- Packaged the Steam Linux i386 payload and AngelScript server files alongside the Windows build. All three archives passed the package lint against the corresponding installed game files. The extracted Steam Linux package submitted ordinary Vulkan stereo with its scope and floating menu through the packaged preflight under isolated Monado and Lavapipe. Physical Steam Frame and native Windows headset behavior remain unverified.

## Measure both wrists in the co-op observer

- `svenvr_pose_status` now counts each tracked wrist that reached the player model. Repeated draws of the same pose across both eyes count once per hand. Fading a lost wrist continues to animate its arm without counting it as a tracked sample. The command reports the peak absolute arm segment length change against the stock animation across rendered poses.
- The UDP and Studio fixture verified that the left count advances during right-hand tracking loss, that redrawing a sample leaves the counters unchanged, and that the reported peak stayed under 0.001 game units. The stock Linux server replay preserved all joint lengths on 101 player rigs and 35 held models. All 28 isolated tests passed. Both Windows builds and the Steam Linux payload built, and the preview archives were refreshed.
- The current packaged Linux client stopped before joining the isolated LAN server because Steam authentication was unavailable to the test environment. The authenticated two-headset test remains open.

## Hold the stock flashlight in VR

- The native Vulkan renderer loads Sven’s installed `models/w_flashlight.mdl` and anchors its handle to the off-hand grip. Its beam follows the aiming pose and starts at the lens, including with reverse flashlight enabled. As in Lambda1VR, bracing or using the head-mounted light suppresses the held model. The first-person model stays outside the scope image. [Lambda1VR-PC held torch](https://github.com/ObeseCatLord/SevenKewp/blob/2bd506a9ead4a969d3cac34cd7bae07eab39500b/cl_dll/vr_client.cpp#L355-L401)
- The isolated Monado and Lavapipe probe loaded the installed textured model, checked that the beam origin aligned with the front of the mesh in both directions, and submitted stereo and a separate scope frame. All 28 isolated tests passed. Both Windows configurations and Steam Linux built, and both client previews were refreshed. Live flashlight use still needs verification.

## Render free hands from the installed Gordon model

- Native Vulkan now extracts only triangles attached to the wrist and finger bones of Sven’s installed Gordon player model. Each hand follows its own grip through a rigid transform. The dominant hand is shown while unarmed, and the off hand clears when it braces the weapon or holds the flashlight. Both hands are confined to the stereo gameplay view. [Lambda1VR-PC’s free-hand presentation](https://github.com/ObeseCatLord/SevenKewp/blob/2bd506a9ead4a969d3cac34cd7bae07eab39500b/cl_dll/vr_client.cpp#L395-L401)
- The isolated Monado and Lavapipe probe submitted all 326 textured hand triangles in stereo and checked edge lengths after rotation and translation. The adapter fixture checked rigid placement with a slightly non-unit grip quaternion, weapon and flashlight occupancy, bracing, and tracking loss. All 28 isolated tests passed.
- The stock Linux UDP replay still preserved joint lengths across 101 player rigs and 35 held models. The Windows and Steam Linux previews were rebuilt. Live headset use remains unverified.

## Swing a melee weapon drawn from the backpack

- A held backpack grip previously suppressed physical swings after Sven confirmed the weapon change. The draw can now feed a swing into Sven’s ordinary primary attack once the selected crowbar or pipe wrench is in front of the player. The reach behind the shoulder and the release that restores the previous weapon still suppress swings.
- The desktop command fixture reproduced the missing crowbar swing on the prior adapter. Both weapons passed after the fix, including one attack per swing, no attack behind the shoulder or on release, and restoration of the previous weapon. All 28 isolated tests passed. Both Windows configurations and Steam Linux built, and the client previews were refreshed. The full headset gesture still needs a live match.

## Aim a grenade with a hand swing

- Ported the release gesture from Lambda1VR-PC’s SevenKewp grenade. The adapter measures the dominant grip’s motion relative to the headset and changes the aim on the release command after a qualifying swing. SevenKewp’s server can also apply the hand’s position and speed. Sven’s stock weapon supplies its own launch position, speed, and fuse. [Lambda1VR-PC hand grenade](https://github.com/ObeseCatLord/SevenKewp/blob/2bd506a9ead4a969d3cac34cd7bae07eab39500b/dlls/weapon/CHandGrenade.cpp#L155-L198)
- An isolated stock Linux Sven 5.26 dedicated server launched one grenade per primed release. Changing the simulated player’s aim only on release produced the expected 30° upward and 20° downward trajectories at 700 units per second. The adapter fixture separately checked the compensated release angles, unchanged world-relative movement, and ordinary aim on the following command and after switching weapons. The control test covers a quick release, room-scale translation, and a tracking interruption.
- All 28 isolated tests passed. Both Windows configurations and Steam Linux built, and the client previews were refreshed. The complete grenade gesture still needs a live headset match.

## Read controller velocity from OpenXR

- Grip locations now request OpenXR linear velocity at the same predicted time as the grip pose, following Lambda1VR-PC. A valid runtime sample supplies the release direction when it agrees with recent head-relative hand movement. The adapter estimates velocity from tracked positions when the runtime omits velocity or reports a contradictory sample. The gesture still requires tracked hand movement relative to the head and rejects large jumps between samples. [Lambda1VR-PC OpenXR grip sampling](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/ref/gl/gl_openxr.c#L872-L919) · [OpenXR velocity rules](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrSpaceVelocity.html)
- The isolated Monado Index fixture delivered the expected three-axis grip velocity and cleared it on tracking loss. The adapter command fixture verified the runtime and position-derived release angles. All 28 isolated tests passed, and the refreshed Windows and Steam Linux archives passed integrity checks.
- The stock Linux dedicated server exposed the release edge in AngelScript. The AngelScript post-think callback still saw the old ammo count, and the grenade appeared after that hook. The AngelScript entity-created hook did not report the stock grenade. These hooks do not provide the launch point needed for changing the original projectile safely. [Sven AngelScript hook signatures](https://sven-coop.github.io/FuncDefs)
- A native lab plugin built against Sven Metamod at `352d522` compared the releasing player's grenades before `PlayerPreThink` and after the game returned from `PlayerPostThink`. It found the new stock grenade and distinguished it from a prior grenade owned by the same player. The native hook applied a test hand origin and velocity after checking line of sight and preserved the fuse, damage, owner and previous grenade. The stock weapon consumed one grenade. Pairing a remote velocity sample with its releasing game command still needs verification. [Sven Metamod](https://github.com/metamod-svencoop/metamod/tree/352d52236b6546b77ae192f924626e3555b29efe)

## Pair the physical grenade sample with release

- Added a separate Metamod module and client opt-in. The client packs the bounded hand offset and velocity into the stock Sven 5.26 impact fields on the release command after the selected server confirms support. The server consumes that sample only on the same player's stock primary-release edge and applies it to the one newly spawned grenade. The current pose relay remains sufficient for arm IK. [GoldSrc movement command fields](https://github.com/ValveSoftware/halflife/blob/master/common/usercmd.h)
- The isolated stock Linux server fixture injected a command at the native callback. The tagged release moved the original grenade to the expected hand position and applied the requested velocity. Invalid encoding, a tag on the previous held command, an expired grant, and a solid obstacle in the hand path all preserved the stock trajectory and ammo use. A separate adapter fixture verified that it only tags a confirmed release.
- All 28 isolated tests passed. Windows and Steam Linux client archives and both i386 server modules built. The stock server fixture exercises the movement command from Metamod onward. The installed client’s authenticated packet transport and Windows in-game module launch remain unverified.

## Verify the physical grenade module on Windows

- The stock Windows Sven 5.26 dedicated server ran under Wine in the private X11 runner with its original SDL library and Sven Metamod from release `v20261206b`. Metamod listed the packaged `svenvr_throw.dll` as running. The throw fixture passed all five cases on Windows and Linux. It injects the movement sample at the native callback, so an authenticated client still needs to verify its transport. [Windows Metamod release](https://github.com/hzqst/metamod-fallguys/releases/tag/v20261206b)
- With the packaged throw module and the pose relay loaded together on the Windows server, the loopback replay drove a fixed-length wave across 101 player rigs and 35 arm-attached models. The relay passed its burst budget, visibility, reconnect, plugin reload, and map-transition checks.
- `svenvr_pose_status` now reports whether the selected server confirmed physical grenade support. The console test checks disabled, awaiting confirmation, confirmed, and disconnected states. All 28 isolated tests passed, and the Windows, Steam Linux, and server preview archives were refreshed.

## Run Steam Frame preflight in native ARM64

- Added a Linux ARM64 probe package alongside the i386 and Windows probes. It uses the same controller, Vulkan, foveation, scope and menu checks. The strict Steam Frame check accepts the native ARM64 build and reports the process architecture separately from the runtime and headset. These reports can be paired with the i386 check inside the game’s Steam compatibility environment. [Valve’s Steam Frame deployment guide](https://partner.steamgames.com/doc/steamhardware/steamframe/loadgames)
- Cross-built the ARM64 probe in the Sniper SDK. Its executable and bundled OpenXR loader require glibc symbols through 2.17. The isolated QEMU run loaded an ARM64 test runtime, reported its headset and layer limit, and rejected the mock’s missing Frame capabilities. Five ARM64 controller and Vulkan mock tests and all 28 regular isolated tests passed. This covers the probe and state handling. Steam Frame hardware and its compositor still need a live run.
- A fresh stock Linux dedicated-server test reproduced the networked wave with delay, packet loss, and reordering. The observer applied it to 101 player rigs and 35 held models with fixed arm lengths, then recovered the stock animation when the pose stopped.

## Share remote avatar poses across stereo passes

- Both eyes and the picture-in-picture scope now evaluate a remote player’s IK from the same pose data and timestamp. The next frame picks up newer packets and normal pose expiry. Disconnection and map resets still clear pose data.
- A simulated slow frame reproduced the previous mismatch when pose expiry fell between eye passes. The regression now checks identical bone matrices across expiry and a newer packet during that frame, unchanged arm lengths, and application of the new packet on the following frame.
- All 28 isolated tests passed. A fresh stock Linux dedicated-server replay carried the wave under delay, loss, and reordering and preserved lengths on 101 player rigs and 35 arm-attached models. Both Windows configurations and the Steam Linux build passed, and the client previews were refreshed.

## Reuse Lambda1VR-PC’s flashlight and grip timing controls

- The optional flashlight gesture uses Lambda1VR-PC’s 25 cm limit and head-relative side check with OpenXR coordinates. The existing Sven button and one-controller layouts share the check and the stock flashlight impulse. The push-to-talk path remains independent. Controller tests cover both ears, head rotation, missing samples, and the distance cutoff. [Lambda1VR-PC head gesture](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L323-L351)
- The grip release timeout is configurable, like Lambda1VR-PC’s. Sven uses the same threshold for reload and shifting the trigger to secondary fire. The default remains 200 ms. The tests exercise a longer timeout and a hold that crosses the tick counter’s wrap. [Lambda1VR-PC grip release](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L1104-L1116)

## Check co-op IK per player

- `svenvr_pose_status` now reports each sender's server user ID, received samples, left and right wrist applications, and largest arm-length change. A recycled slot starts with fresh counters. The UDP regression distinguishes a rendered player from a second player whose poses arrive but whose model never draws.
- All 28 isolated tests passed. The stock dedicated-server replay reached the Studio mesh in 125 ms under simulated loss and reordering. It kept the arm lengths fixed on 101 player rigs and 35 arm-attached models. The rebuilt Linux preview submitted stereo, scope and menu frames through Monado and Lavapipe. The rebuilt Windows installer preserved the original SDL DLL through two installations.

## Confirm viewer subscriptions before the first pose

- The relay acknowledges the viewer’s subscription after it opts in to the new mode. `svenvr_pose_status` shows that confirmation even when nobody is sending poses. Confirmed viewers check every second, so they can resubscribe sooner after a plugin reload. Older clients retain the existing formats and older relays keep the four-second check.
- The UDP fixture rejected a confirmation for the wrong nonce and verified the new check interval. Both stock dedicated servers confirmed modern viewers, kept legacy viewers working, and relayed a wave through packet loss and reordering with fixed arm lengths on 101 player rigs and 35 arm-attached models. All 28 isolated tests passed. The Linux preview submitted software stereo, scope and menu frames, and the Windows installer passed two consecutive installations.

## Point at menus and the keyboard with either hand

- The floating menu and built-in keyboard accept either tracked controller. The weapon hand has priority when both rays hit the panel. A held trigger keeps its pointer until release or tracking loss. On handoff, Sven VR releases any queued mouse drag at the last position and clears the keyboard repeat latch, so an already-held trigger cannot click.
- All 28 isolated tests passed, including handoff, drag ownership, and trigger rearming. Simulated Monado Index input passed tracking loss and recovery and submitted stereo, scope and menu frames through Lavapipe. The stock server UDP replay preserved lengths across 101 player rigs and 35 arm-attached models. Both Windows adapter variants built, and the new previews passed Linux software submission and repeated Windows installation.

## Keep tracked heading stable near vertical

- The pose sender, recentering, movement heading and floating panel now share a heading calculation that uses the headset’s right axis within about six degrees of vertical. This avoids reversing the remote player’s heading when the forward axis crosses overhead. Weapon and eye rendering still use the actual aim angles. The regression covers looking through both vertical directions at a nonzero yaw.
- All 28 isolated tests passed, and the stock Linux relay preserved arm lengths across 101 player rigs and 35 arm-attached models under delay, loss and reordering. Both Windows configurations and Steam Linux built. The packaged Linux probe submitted stereo, scope and menu frames with software Vulkan, and the Windows installer preserved the stock SDL library through repeated installation.
- A fresh private X11 launch reproduced the same Steam initialization failure in the unmodified and modded Linux clients before they could join a LAN server. The current build still needs an authenticated headset-to-headset session.

## Keep remote elbows aligned with the torso

- The observer takes the elbow’s outward direction from the stock animated shoulders. A model with only one shoulder or overlapping shoulders uses the stock body yaw. The received headset yaw turns the head independently. A regression reproduced elbow movement on a 60-degree head turn with a stationary wrist before the fix. The updated solver leaves the arm matrices identical during that turn.
- All 28 isolated tests passed. Stock Linux and Windows dedicated-server replays preserved lengths on 101 player rigs and 35 arm-attached models. The 32-bot Linux test delivered poses to all 992 directed player pairs and replayed fixed-length waves from all 31 teammates on an observer. Both Windows builds and Steam Linux passed. Temporary staging and test files were removed.

## Bundle the SteamVR keyboard loader on both desktop platforms

- The Steam Linux and Windows previews now include Valve’s OpenVR 2.15.6 i386 loader and license. The Windows installer stages it under a SvenVR-specific filename, and the adapter tries it when SteamVR keyboard support is selected. The existing explicit library override and built-in keyboard fallback remain available. [Valve OpenVR SDK 2.15.6](https://github.com/ValveSoftware/openvr/releases/tag/v2.15.6)
- The Win32 keyboard mock ran under Wine with Sven’s original SDL2 DLL. It verified the packaged lookup, explicit overrides, UTF-8 text, cancellation and provider shutdown. The Windows installer copied the verified Valve loader and retained the stock SDL library through two installs. The packaged Linux renderer submitted its software stereo, scope and menu frames. All 28 isolated tests passed, and the dedicated-server VRIK replay preserved lengths across 101 player rigs and 35 arm-attached models. Live SteamVR keyboard and headset gameplay still need verification.

## Keep stereo running when a scope upload is busy

- The scope checks its previous Vulkan submission before taking another image. If the previous work is still pending, the lens skips one frame and the stereo session keeps rendering. The capture path leaves the previous staging buffer untouched and retries on the next frame. Device loss still ends the session.
- The isolated Monado and Lavapipe test forced a busy scope fence before swapchain acquisition. Both eyes submitted, the probe acquired no scope image during the busy frame, and the next frame included the lens. The test passed with ordinary capture and four-sample sRGB capture. The native Vulkan renderer also submitted the installed `svencoop1` map with both eyes and its separate scope. All 28 isolated tests passed, and the stock-server VRIK replay preserved lengths across 101 player rigs and 35 arm-attached models.

## Require a submitted eye-tracked frame in Steam Frame preflight

- The new `eye-tracking` launch mode and `--require-frame --check-eye-tracking` probe wait for an eye-tracked stereo submission. The probe can display fixed foveation while the headset wakes and gaze becomes valid. Both gaze centers must be within the runtime’s normalized coordinate range. A non-finite or out-of-range center returns both eyes to the fixed profile. [Valve Steam Frame extensions](https://partner.steamgames.com/doc/steamhardware/steamframe/engines/custom#foveated_rendering) · [Khronos eye-tracked foveation](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/extensions/meta/meta_foveation_eye_tracked.adoc)
- The i386 software probe and the ARM64 probe under QEMU rejected runtimes without eye-tracked foveation. The i386 probe still submitted ordinary software stereo, scope and menu frames. The Steam launcher fixture forwarded the new mode, and the regression recovered valid gaze after an invalid sample in either eye. Both Windows configurations and all 28 isolated tests passed. The stock dedicated-server VRIK replay preserved lengths across 101 player rigs and 35 held models. The positive check still needs a physical Steam Frame.

## Apply the Steam Frame gameplay preset on Win32

- The SDL proxy applies the same gameplay defaults as the Linux launcher when `SVENVR_FRAME_MODE=play` is set. It enables OpenXR, stereo and the native Vulkan world renderer, with Vulkan preferred. Explicit environment settings take precedence. Three isolated Wine runs tested the defaults, explicit overrides and ordinary startup.
- The isolated stock relay test uses files from the read-only Steam installation. For Windows it can add the Windows depot through symlinks and create a Wine prefix that the runner removes on exit.

## Replay stock relay packets with the Win32 observer

- The same UDP fixture now builds against Winsock and the Win32 Studio IK code. Under Wine it passed the direct UDP, simulated listen host, simulated Steam peer and manual opt-in cases, including delay, packet loss, reordering and lost stop command recovery.
- The stock Windows server’s captured packets replayed through that observer with fixed arm lengths on 101 player rigs and 35 arm-attached models. The Linux and Windows 32-bot tests each covered 992 directed player pairs, with at least 20 poses per pair. For each server the Win32 observer rendered all 31 teammates independently and restored stock animation when each stream expired. The fixture captures the server’s send API and replays the messages over private UDP. A live Steam session still needs verification.

## Subscribe to teammate poses while spectating

- The adapter checks the connected map and the stock view callback to decide when it can subscribe to teammate poses. Spectator and scripted views can request IK even when directional gameplay input is disabled. Sending the local player's pose still uses the gameplay and focus checks.
- The adapter regression reproduced the missing spectator subscription. It now verifies the first spectator subscription, a map unload with no pose requests, and subscription to the next loaded map. All 28 isolated tests passed and both Windows configurations built.

## Clear the outgoing pose when Sven stops active movement

- An inactive `CL_CreateMove` now stops the current pose stream. A spectator or other noninteractive stock view also stops the stream before the window swap, including frames with no movement callback. Receiving poses uses the existing viewer subscription.
- The adapter regression verifies the immediate stop, one retry after 125 ms, no additional retries, and resumption by the next tracked sample. It also verifies the spectator transition without an input callback and confirms that the stock movement callback still runs.

## Keep the stop retry pending until a fresh pose is submitted

- A transient return to active movement could cancel the pending stop retry while the pose send interval still blocked the next sample. The sender now keeps the retry pending until it submits a fresh pose to Sven's command callback.
- The Linux and Windows Sven 5.26 engine tables both route slot 97 through the stock `cmd` command dispatcher. The callback does not confirm remote delivery. The UDP fixture drops the first stop, resumes briefly before a fresh sample can be submitted, and verifies that the retry restores stock animation without stretching. The Win32 fixture passed for the direct, simulated listen-host, simulated Steam-peer and manual opt-in cases.

## Defer both Vulkan eyes when the previous frame is still busy

- Native Vulkan checks both eye fences before acquiring either swapchain image or updating the foveation profile. An unfinished eye defers the pair and leaves the session able to submit the panel. Both eye renders resume when their previous work is complete. The checks also guard the density maps before the runtime updates them. [Steam Frame foveation guidance](https://partner.steamgames.com/doc/steamhardware/steamframe/engines/custom#foveated_rendering) · [OpenXR eye-tracked foveation](https://raw.githubusercontent.com/KhronosGroup/OpenXR-Docs/main/specification/sources/chapters/extensions/meta/meta_foveation_eye_tracked.adoc)
- The isolated Monado and Lavapipe probe made the right eye's previous fence appear busy while drawing `svencoop1`. It reproduced partial acquisition and session failure on the prior build. The updated build acquired neither eye, submitted the panel, and restored both eyes and the scope in the next frame at single-sample and 4× MSAA. All 28 isolated tests and both Windows builds passed. The software driver did not validate hardware density map rendering.

## Prepare both native Vulkan eye command buffers before acquisition

- The native renderer prepares both eye command buffers before acquiring an image or updating the foveation profile. A recoverable setup failure shows the panel and allows the next native frame to retry. Device loss still ends the session. Unsubmitted recordings can be reset safely on the next attempt. [Vulkan command buffer reset](https://docs.vulkan.org/refpages/latest/refpages/source/vkResetCommandBuffer.html)
- The Monado and Lavapipe fixture reproduced the session failure by injecting a right-eye setup error on `svencoop1`. The updated renderer acquired neither eye, submitted the panel and restored stereo and the scope at single-sample and 4× MSAA. The separate scope setup fallback and the busy-fence regression also passed. All 28 isolated tests and both Windows builds passed.

## Validate headset-relative controller pointers like gameplay aim

- Headset-relative panels use the same pose checks as room-anchored panels and gameplay aim. The pointer requires tracked orientation, a finite position and a usable quaternion. An inferred position remains usable while orientation remains tracked. A session-loss result excludes that hand from pointer selection. [OpenXR space location flags](https://raw.githubusercontent.com/KhronosGroup/OpenXR-Docs/main/specification/sources/chapters/spaces.adoc#spaces)
- The controller test covers an inferred position, loss of orientation in one hand, pending session loss, and recovery. The simulated Index runtime located both pointers in headset-relative space and passed the existing input loss and recovery check. All 28 isolated tests and both Windows builds passed.

## Keep a scope approach pending while another input takes priority

- A crossbow or sniper approach during a conflicting input no longer consumes the gesture. If the player stays braced inside the release distance, the adapter requests one stock zoom command when input allows it. Moving away, releasing the brace, losing tracking, leaving gameplay or using manual zoom cancels the pending request.
- The scope regression reproduced the missed approach and verifies that a brief gate preserves a single request within the 28–33 cm hysteresis band. It also checks cancellation after manual input, grip release and tracking loss.
- The full scope regression passed on Linux and on Win32 under Wine after replacing exact magnification comparisons with a tolerance for i386 floating-point rounding. The installed `svencoop1` map submitted the aim-following scope and both eyes at 4× MSAA under software Vulkan.

## Verify fixed-length head attachments and clean up build storage

- The stock Linux and Windows relay fixtures passed against 101 player rigs, 35 arm-attached models and both head-attached headcrab models. The head-only sample moves the attached mesh and preserves both stock arm poses. The replay checks rigid transforms and joint lengths, then verifies stock animation returns on death.
- The Steam Linux build removes intermediates and any SDK image it downloaded for that run. A preinstalled image is reused, and `SVENVR_KEEP_STEAM_SDK=1` explicitly retains a fresh download for repeat builds.

## Reset controller input on interrupted OpenXR frames

- An unsuccessful frame wait or begin discards the previous controller poses and rearms held input. A focus loss rearms input even if focus returns in the same batch of OpenXR events. A held trigger must be released before it can fire or click again.
- The mocked OpenXR test checks both interruptions and the next genuine press. The isolated Monado fixture also passed with simulated Index hands and software Vulkan, including headset-relative pointers and input recovery after tracking loss.

## Keep head pose recovery on its original deadline

- At the relay’s 75 ms cadence, a second sample during the observer’s 85 ms head recovery restarted the blend and left the restored tilt and yaw short of their targets at the original deadline. The receiver now retains the recovery start across fresh samples and still picks up from the current visible weight after a new interruption.
- The changed Studio regression failed on the previous receiver. It checks the instant a new packet arrives and verifies the original deadline when the remote player’s pose expires and returns.

## Reset a viewer’s avatar when cover or distance interrupts pose delivery

- When a new pose is blocked by opaque cover or outside the relay radius, a viewer who previously received that player’s IK gets one reliable reset. The blocked update is discarded for that viewer. A newer visible pose restores IK. A reset can also clear a previously applied pose with the same sequence if the viewer recently resubscribed.
- The stock `svencoop1` window reproduced the missing reset. The fixture now switches the window between opaque and transparent, moves the viewer out of range and back, and replays the captured traffic to verify that outdated poses cannot animate the avatar and that the next visible update preserves both arm lengths.

## Measure rendered wrist motion in the multiplayer check

- The observer’s `svenvr_pose_status` reports the vertical range of each tracked wrist relative to its own shoulder. This measures the rendered arm independently of the number of packets received or player translation. The existing maximum arm-length change still reports whether the solver stretched a limb.
- The UDP loopback test sends a six-unit right-hand wave beside a stationary left hand and checks both ranges. The test also checks that the replacement player in a reused slot starts with fresh ranges.

## Submit an alpha HUD in the Steam Frame preflight

- The Vulkan probe uploads and submits an alpha-blended HUD alongside stereo and the scope. When the runtime supports two layers, it checks the HUD and scope on separate stereo frames. Foveated stereo and the separate floating menu remain part of the strict check.
- Isolated Monado and Lavapipe runs exercise both layer limits. The probe treats an injected HUD layer rejection as a failure. The Windows probe and the Sniper ARM64 probe built. The ARM64 executable and loader require glibc symbols through 2.17, and the executable loaded a mock OpenXR runtime under isolated QEMU. Physical Steam Frame density-map rendering remains open.

## Report foveated gameplay after OpenXR accepts the frame

- Gameplay records whether the native renderer used fixed or eye-tracked foveation for the frame. It reports the mode, density-image layout, HUD, and scope only after OpenXR accepts a stereo submission. A rejected projection, a menu frame, or an ordinary Vulkan frame adds no foveated submission report.
- The mocked compositor regression checks rejection, fixed and eye-tracked acceptance, and distinct overlay combinations. A software-only native scene on `svencoop1` exercised ordinary stereo and the scope separately from the foveated test.

## Recover ordinary eye targets on the current map

- A failed ordinary framebuffer allocation during a switch from foveated mode left the decoded map cached with no usable eye targets. Native rendering now retries the missing pair on the same map at one-second intervals. Rebuilding waits for both eye fences and does not record draws against incomplete targets.
- The isolated `svencoop1` probe deferred the rebuild with a forced busy right-eye fence, injected framebuffer allocation failures, and submitted the panel without acquiring either eye. It then rebuilt the eyes and restored native stereo and the scope on the same decoded map with 4× MSAA.

## Recover after an out-of-memory result during native view submission

- The native renderer distinguishes an out-of-memory result from device loss. It releases the OpenXR image it already waited on. A failed eye defers the stereo pair and lets the panel submit. A failed scope skips the lens for that frame while stereo continues. [Vulkan queue submission](https://docs.vulkan.org/refpages/latest/refpages/source/vkQueueSubmit.html)
- The isolated `svencoop1` fixture injected queue failures after right-eye acquisition and after scope acquisition. It verified image release and recovery on the following frame at 1× and 4× MSAA. All 28 isolated tests passed.

## Drive stock server avatar IK from simulated Monado tracking

- The Linux and Windows client now share the live grip-to-relay conversion and pose command formatter with the Monado fixture. The fixture raises and lowers the virtual right hand while the left hand stays in place.
- Stock Sven 5.26 parsed the captured commands for a test bot and forwarded all three poses through the production AngelScript relay. The recorded compact messages drove the observer over UDP loopback. The Gordon wrist rose and returned with the Egon attached, the other hand held still, and every joint retained its original length.
- The fixture ran in the private software-rendered environment. Live transmission between two Steam-authenticated Sven clients remains unverified on the current preview.

## Recover native eyes and the zoomed scope after initial allocation pressure

- Out-of-memory results while allocating the initial stereo targets keep the decoded scene. The current map retries the targets at most once per second and uses the capture renderer in the meantime.
- Scope allocation has a separate retry interval. It preserves native stereo and the captured lens while it waits. Device loss stops the session and permanently unsupported scope targets use capture.
- With simulated Monado and Lavapipe, the installed `svencoop1` map submitted a panel after the injected startup failure, recovered the eye targets, submitted the captured lens after the scope failure, and recovered the native scope at 1× and 4× MSAA. The existing in-flight eye and submit-failure regressions also passed, as did all 28 isolated tests. The Windows adapter compiled.
- Sven's stock Linux launcher ran the packaged Vulkan preflight and submitted stereo, the scope, the alpha HUD, and the floating menu. Its gameplay launch reached a Steam initialization failure in the isolated environment. Steam Frame's FEX runtime and physical foveation remain unverified. [Valve's Steam Frame compatibility guide](https://partner.steamgames.com/doc/steamhardware/steamframe/compatibility)

## Match Lambda1VR's configurable jump and crouch controls

- Default, Alt, and Alt2 can exchange their jump and duck inputs in either handedness. The same swapped jump input drives quick crouch-jump and swim ascent. Physical crouch now accepts a configurable headset drop with a 9 cm release margin. [Lambda1VR-PC input settings](https://github.com/ObeseCatLord/xash3d-fwgs/blob/5ffb9ccd9228d5f10c44dae0f808c3793abc67f5/engine/client/vr/vr_client.c#L24-L42)
- Simulated Monado exercised the lower crouch threshold, partial rise, full release, and remapped Index A button before sending the same tracked wave through the stock relay. The Linux observer's Gordon and Egon models retained their joint lengths. All 28 isolated tests passed and the Windows adapter compiled.

## Keep a recovering networked wrist from flipping at 180°

- The observer keeps the interpolated legacy roll angle continuous while a hand blends back in after tracking loss. Full wrist rotations supply their own roll, so they apply it only once.
- A replay crossed from +175° to −175° while the arm was recovering. The legacy wrist jumped between frames 4 ms apart before the fix. The same regression now passes for both legacy twists and full wrist orientations. It checks both arm segment lengths as well as wrist rotation.

## Reset a visible co-op pose when the sender stops updating

- The relay periodically rechecks already-delivered poses that may still be on screen. Walking out of range or closing an opaque obstacle now clears the affected viewer's IK even when the sender sends no new sample. A visibility recheck never refreshes an old pose.
- The stock-server fixture closes a real map window between samples, then walks the viewer out of range after the send queue has expired. It checks for one reset on each transition and rejects replay of the discarded pose. The crowd fixture checks that repeated visibility checks never duplicate a pose for any sender-viewer pair.
- The stock Linux and Windows servers passed the visibility regression. UDP replay rejected the discarded pose and restored fixed-length IK after a newer update. In the 32-player Linux test, all 992 pairs received 20 ordered poses, with a peak of 848 bytes per viewer per tick and a longest gap of 175 ms.

## Stop rendering when OpenXR controller polling reports session loss

- Preserve the OpenXR result from action sync, button and axis state queries, and pose location. A lost session or instance invalidates the whole input sample and stops the frame before acquiring any swapchain images. An ordinary missing action or temporarily untracked controller still affects only the corresponding input. Binding suggestions and profile-change queries stop when the runtime reports loss. [OpenXR action synchronization](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrSyncActions.html) · [OpenXR pose location](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrLocateSpace.html)
- The software Monado probe injected a sync loss and verified an empty frame, zero image acquisitions, and no next VR frame. In a separate run the simulated Index controllers still recovered from an ordinary tracking dropout, and the stereo, scope and panel rendered with llvmpipe. The mock tests cover loss after the first pose has been read and the session, instance and pending-loss results.

## Keep stereo running after a scope capture upload fails

- When Vulkan runs out of host or device memory while uploading the captured lens, release the swapchain image, skip the lens for that frame, and retry on the next frame. The injected upload failure and busy-fence checks both preserved stereo and recovered the lens.
- In the installed `svencoop1` map, the native lens rendered the test target 87 and 174 pixels wide at 1× MSAA, and 86 and 173 pixels wide at 4× MSAA. The left and right eye widths stayed at 2 and 3 pixels, respectively. The test sampled the transparent corner and opaque black ring with 32-bit Lavapipe and simulated Monado in the isolated runner.

## Keep remote arms stable when the headset loses position

- When OpenXR still reports a renderable orientation but no longer tracks the headset's position, send head rotation without hand offsets. The viewer blends the arms and held weapon back to stock animation. Once positional tracking returns, the hands use the original calibrated reference again.
- Simulated Monado captured a low–high–low controller wave with 20° of head pitch at the high point. The fixture inserted a head-only sample between the high and final low points. The stock Linux Sven server forwarded it, and UDP playback verified head pitch, stock arm and held-weapon transforms during the dropout, and fixed joint lengths through the wave and recovery. All 28 isolated CTests passed.

## End the Steam Frame preflight cleanly on OpenXR session loss

- The preflight ends an empty frame if the runtime reports pending loss from `xrBeginFrame` or loses the session during `xrLocateViews`. It reports the failing call and exits before drawing. [OpenXR frame submission](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrBeginFrame.html)
- With simulated Monado and Lavapipe, the previous Linux package left the begun frame open or began another frame after loss. The updated probe ended exactly one empty frame in both injected cases and acquired no swapchain images. The normal preflight still submitted stereo, scope, alpha HUD, and the floating menu. All 28 isolated tests passed.

## Return external keyboard text to its original Sven window

- Like Lambda1VR, the adapter checks the input context before passing provider text to the game. SteamVR can take OpenXR focus while its keyboard is open. The result stays queued until focus returns, and a window replacement or client disconnect closes the provider without injecting its text.
- The previous Linux build failed the focus regression. The updated Linux adapter fixture verifies one text event after focus returns, and no text after a window change or disconnect. The SteamVR and WayVR provider mocks and all 29 isolated tests passed. Simulated Monado verified Index input and the floating built-in keyboard with CPU-only rendering.

## Rearm each grip and trigger when OpenXR switches input sources

- Steam Frame exposes both analog values and digital clicks for both grips and triggers. If OpenXR switches between them, the new source must report a release before it can fire, reload, or engage a two-handed grip. The other hand keeps its current input. [Steam Frame OpenXR binding paths](https://partner.steamgames.com/doc/steamhardware/steamframe/input)
- The previous implementation turned a held click into a press when the analog source dropped out. The regression covers analog-to-click and click-to-analog, an unaffected second hand, and recovery after release. All 29 isolated tests passed.

## Keep an anchored menu stable through tracking and focus changes

- The room anchor survives temporary headset position loss. A menu opened before positional tracking is available starts head-relative and anchors when tracking returns. Explicit recentering and a runtime reference-space change clear the old placement and end a drag at its last coordinates.
- Match Lambda1VR’s input handling when focus is lost and regained in one OpenXR event batch. Discard that frame’s controller input so a neutral trigger or shifted pointer cannot finish the previous drag at a different location. [Lambda1VR OpenXR frame handling](https://github.com/ObeseCatLord/xash3d-fwgs/blob/5ffb9ccd9228d5f10c44dae0f808c3793abc67f5/ref/gl/gl_openxr.c#L1628-L1632)
- All 29 isolated tests passed. The projection regression reproduced a controller sync after a focus interruption on the previous build and verified that the updated build skips it while continuing to render. The anchor test covers first opening without tracked position, preserving the anchor through position loss, and reopening at a new location.

## Reliably notify viewers when a relay subscription is lost

- When a viewer checks a subscription the server no longer has, Sven’s reliable channel carries the reset reply. The relay sends at most one reset per player every 750 ms. An active subscription keeps its normal confirmation behavior. The client already rejects delayed replies and poses for the previous subscription.
- The previous server failed the duplicate-check regression. Stock Linux and Windows Sven 5.26 servers sent one reliable reset for two immediate checks, then resumed the observer on a fresh subscription after a plugin reload. The fixtures also covered player-slot reuse and map transition. Under UDP loss and reordering, the Linux and Windows observers applied the wave within 125 ms and preserved joint lengths. The Linux full roster covered 101 player rigs and 37 attached models. All 29 isolated tests passed.

## Clear networked IK on a same-map sign-on

- The client clears the previous avatar subscription and sender state when it receives the stock zero-length `InitHUD` message. It then forwards the original message to Sven. This catches a new sign-on even if the game still reports the same map and server address. [GoldSrc sign-on HUD message](https://github.com/ValveSoftware/halflife/blob/master/dlls/player.cpp)
- The stock Linux server restarted `svencoop1`. The UDP observer simulated the new `InitHUD` on the same connection and map, rejected the previous pose, and resumed fixed-length IK on a fresh subscription. The full roster preserved joint lengths across 101 player rigs and 37 attached models. The separate Windows map-transition replay and all 29 isolated tests passed.

## End physical crouch compensation under a low ceiling

- Keep the camera compensation through Sven’s stock unduck transition, up to 250 ms, following Lambda1VR-PC. If the player stays ducked past that window, the camera follows the stock crouched height. The lift also clears when positional tracking or gameplay input is lost. [Lambda1VR-PC crouch view](https://github.com/ObeseCatLord/xash3d-fwgs/blob/5ffb9ccd9228d5f10c44dae0f808c3793abc67f5/engine/client/vr/vr_client.c#L1971-L1999)
- The isolated movement test verifies a normal unduck, early standing, a held ducked view through the deadline, tracking loss, and the tick counter wrapping during the transition. All 29 tests passed.

## Preserve keyboard depth while swimming with tracked weapon aim

- Re-express stock underwater movement in the weapon’s command axes before adding the VR stick. GoldSrc projects forward and strafe through the full command angle and adds upmove in world space. The compensation preserves the stock world direction and manual depth, while the gun can still aim independently. [Valve’s water movement code](https://github.com/ValveSoftware/halflife/blob/master/pm_shared/pm_shared.c#L1247-L1268)
- The isolated desktop movement callback passed land and water checks with aim separate from body angles. In a pool on the stock `svencoop2` dedicated server, the original and compensated 50 ms commands both moved a fully submerged bot by (2.200745, 0.847168, −2.117645) game units. The previous VR command moved it down 4.658829 units. All 29 isolated tests passed. Simulated Monado and stock relay replay also preserved the observer’s arm and attachment lengths.

## Verify stock ladder steering

- On the stock Linux `svencoop2` server, a 50 ms forward-button command moved an attached bot down 7.5 units. Turning the command 180° moved it up 7.5 units. Adding 45° of pitch to the original command moved it down 10.61 units. Analog forward and vertical movement with the direction buttons released left it stationary. The isolated dedicated-server fixture checks these cases.
- Stock Sven shares the command’s orientation between the weapon and the ladder. Lambda1VR-PC can carry separate climbing angles to compatible movement code. Independent ladder steering in Sven would need matching client prediction and server support. [Valve’s ladder movement](https://github.com/ValveSoftware/halflife/blob/master/pm_shared/pm_shared.c#L1939-L2089) · [Lambda1VR-PC ladder command](https://github.com/ObeseCatLord/xash3d-fwgs/blob/5ffb9ccd9228d5f10c44dae0f808c3793abc67f5/engine/client/vr/vr_client.c#L1765-L1810)

## Isolate climbing angles from weapon angles inside stock movement

- The stock Linux 5.26 server's Metamod `PM_Move` callback uses the 1,024-entity movement layout. The movement entity count is at `0x38250`, the command at `0x73a58`, and the model-trace callback at `0x84c3c`. The shipped Linux and Windows client binaries use the same movement fields and consult the ladder angles after returning from the ladder model trace.
- In the dedicated-server fixture, the stock forward command with yaw 0° descended 7.5 units in 50 ms. Changing the movement angle to 180° only after the native ladder brush trace made the bot ascend 7.5 units. The incoming command stayed at yaw 0° and the post-movement hook restored the original angle. The other inputs exercised untouched stock movement on the ladder.
- Reproduce the Linux server check with the existing 32-bit Metamod library and matching SDK checkout. This fixture exercises the movement hook locally. The production client and server still need to agree on a per-command ladder angle and apply it through prediction and authority.

```sh
./scripts/run-isolated-test.sh -- bash "$PWD/tests/run-stock-throw.sh" --ladder \
  "/path/to/Sven Co-op" "/path/to/metamod.so" "/path/to/Sven-Metamod" "/path/to/32-bit-libraries"
```

## Add opt-in head and off-hand ladder steering

- The Linux client and dedicated-server engines copy the full 52-byte command into movement. Sven's stock delta description transmits the impact index in six bits and the three coordinates in eighth units. The experimental ladder command uses marker 60 with quantized pitch and yaw. It waits for both the selected pose relay and the updated native module to confirm support. Grenade-release samples take priority if both features need the impact fields.
- The client and server run the same movement hook. It applies the extra angles only when Sven traces an actual ladder brush in its movement-entity array. It restores the original angles and trace callback after movement. Keyboard direction, jumping off the ladder, and ordinary servers retain their stock inputs.
- The stock Linux and Windows dedicated-server fixtures confirm the module, inject the encoded movement command, and verify that the forward command climbs 7.5 units with weapon yaw still at 0°. The network unit test checks angle validation, opt-in, acknowledgement, expiry, and reconnect. The simulated OpenXR client still needs an end-to-end ladder run against Sven's authenticated game connection.

## Close the picture-in-picture scope on weapon changes

- The zoom inset belongs to the weapon active when Sven reports a fresh narrowed FOV. A weapon change can reach the client before the old zoom has reset. Repeated reports of the old FOV leave the inset closed and keep stereo culling wide until the reset. Aim stabilization and lens magnification start fresh on the next zoom.
- The isolated Linux adapter fixture covers the 40° FOV arriving after a weapon switch, reopening at the same 40° after a return to default FOV, and centered fallback using Sven's usual aim during controller tracking loss. The simulated Monado scope submission checks stereo, inset capture and HUD composition separately.

## Keep the Vive wand stationary when touch input disappears

- The previous reader could treat the retained Vive pad position as a thumbstick if only the touch action became inactive. The active Vive interaction profile now identifies the pad during that interruption. Movement, turning and pending pad clicks pause for that hand, then resume after a real lift or centered sample. WMR's separate thumbstick remains available during its trackpad dropout.
- The binding fixture reproduced the stale-axis behavior and verified that the other hand stayed active. The suggested bindings were checked against the OpenXR registry and the Steam Frame paths published by Valve. The audit covered 383 unique bindings across 19 profiles. [OpenXR registry](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/registry/xr.xml) · [Steam Frame input](https://partner.steamgames.com/doc/steamhardware/steamframe/input)

## Keep the elbow steady when a wrist recovers across the shoulder

- When the stock and tracked wrists point in nearly opposite directions from the shoulder, recovery now curves around the shoulder. Carrying the animated bend along that arc avoids the elbow reversal that can occur when projecting the original animation onto the moving arm. The wrist still reaches the same clamped target and the joint lengths stay fixed.
- The regression sweeps 100 blend steps for directly opposite tracking and two nearby targets. It bounds each elbow step, verifies the final wrist position and checks the upper arm, forearm and held attachment lengths.

## Reject undersized density maps during foveated swapchain setup

- The game and Steam Frame probe now check every runtime-provided density image against the corresponding eye's framebuffer extent as soon as OpenXR enumerates it. The check includes partial texels at the right and bottom edges and runs before applying a profile to the incompatible eye or allocating its depth and MSAA targets. [Vulkan density map framebuffer requirements](https://docs.vulkan.org/spec/latest/chapters/renderpass.html#VUID-VkFramebufferCreateInfo-pAttachments-02555) · [Valve's foveation extensions](https://partner.steamgames.com/doc/steamhardware/steamframe/engines/custom#foveated_rendering)
- The mocked OpenXR regression leaves the final right-eye framebuffer row uncovered in one swapchain image. It verifies that both eyes roll back, a compatible subsampled pair succeeds when supported, and a second incompatible pair leaves no foveated eyes. The regular Vulkan path is exercised separately on simulated Monado and Lavapipe.

## Poll external keyboards while their overlays have focus

- Sven VR continues receiving SteamVR keyboard events and checking WayVR overlay visibility while OpenXR focus is away. A WayVR dismissal clears the keyboard immediately. A SteamVR submission or cancel waits for Sven's focus before it can send text or an editing key. Closing the keyboard, replacing the window or disconnecting clears the queued reply.
- The isolated desktop fixture queues a SteamVR reply while unfocused, verifies exactly one delivery on focus return, then repeats with a changed window and after a disconnect. It also verifies WayVR dismissal while unfocused and reopening afterward. The WayVR and SteamVR provider tests use mocks.

## Match Lambda1VR's one-controller crouch release

- In one-controller mode, the first face button now toggles crouch on release, matching Lambda1VR-PC. Beginning a jump macro, switching the grip modifier, opening a menu or losing button or aim tracking cancels a pending toggle. [Lambda1VR-PC one-controller input](https://github.com/ObeseCatLord/xash3d-fwgs/blob/5ffb9ccd9228d5f10c44dae0f808c3793abc67f5/engine/client/vr/vr_client.c#L569-L644)
- The previous input code failed the release regression. The test covers a second tap, changing the modifier before release, dropped button and aim tracking, and a simultaneous jump click. The simulated Monado probe drives an Index face-button press and release through the real OpenXR actions.

## Recover the first wrist after an expired head-only stream

- A player can send head tracking before either wrist becomes available. If that stream expires, the first arriving wrist now blends in from stock animation over 85 ms when it belongs to the same player generation and coordinate space. A new player or a switch between world-space and relative packets takes its usual path.
- The UDP test receives a head-only pose, waits past the 350 ms timeout, then receives a right wrist. The observer starts at stock, reaches an intermediate pose after 42 ms, and reaches the target after 85 ms. The right arm keeps its joint lengths and the untracked left arm stays in stock animation.

## Recover from an OpenXR swapchain wait timeout

- Gameplay gives each acquired swapchain image a 2 ms wait budget. A timeout skips the unfinished draw and preserves the acquired image index on that swapchain. The next draw waits on the same image. It releases the image only after OpenXR grants access and the existing graphics submission path has queued its work. Foveated stereo keeps its configured density pattern while either eye has an outstanding wait. [OpenXR swapchain image wait](https://registry.khronos.org/OpenXR/specs/1.0/man/html/xrWaitSwapchainImage.html)
- The unit test injects two timeouts and checks one acquire, no early release and the original index on recovery. The isolated Monado probe injects a late right eye with `SVENVR_PROBE_EYE_WAIT_RECOVERY=1` for OpenGL capture and `SVENVR_PROBE_NATIVE_EYE_WAIT_RECOVERY=1` for native Vulkan rendering of the installed `svencoop1.bsp`. Both submitted stereo again on the next frame. The native test used `SVENVR_PROBE_CAMERA="-2504 776 -247 180"`. Tests ran with software graphics, and Monado did not advertise the foveation extensions.

## Keep gameplay active while an eye image is late

- A gameplay frame skipped during an eye image wait now ends without a projection or a menu panel. The adapter keeps the held weapon trigger and controller gestures active. Real menus, cutscenes and non-stereo views still use the floating panel.
- The desktop regression holds the trigger while injecting a right-eye timeout. The next movement command still contains attack, stereo recovers on the following frame, and a subsequent real menu receives a panel. The isolated Monado probes verify that both render paths report the eye timeout and clear it when the skipped frame ends.

## Freeze the displayed wrist orientation during tracking loss

- When the viewer receives its first full wrist orientation and a hand-loss sample in the same tick, it now freezes the orientation weight at zero. The arm fades from the last displayed pose. Previously the unpublished wrist orientation could continue blending in while the arm faded out.
- The regression sends both packets in one tick and compares the mid-fade wrist matrix against a legacy pose that lost the same hand. It reproduces the unwanted rotation before the fix, then checks both arm segment lengths and the return to stock animation.

## Restore the optional off-hand shortcuts in one-controller mode

- A second tracked controller can cycle the aim sight with its stick click or toggle the flashlight with its second face button. The shortcuts follow Lambda1VR-PC and require a fresh press after entering gameplay or regaining tracking. The flashlight uses Sven's existing impulse and honors the optional head gesture. [Lambda1VR-PC one-controller input](https://github.com/ObeseCatLord/xash3d-fwgs/blob/5ffb9ccd9228d5f10c44dae0f808c3793abc67f5/engine/client/vr/vr_client.c#L569-L644)
- The input regression verifies one event per press, independent handling when one action drops out, and held-button suppression after tracking loss or a menu. The desktop fixture sends the off-hand press through the adapter and confirms exactly one stock flashlight impulse while the button is held.

## Refresh the gameplay center after an OpenXR origin change

- A change to the runtime's local tracking space now refreshes Sven's gameplay center on the first frame at or beyond the event's effective display time. The adapter retains the player's artificial turn, resets the panel anchor and held gestures, and pauses the outgoing pose stream at the transition. This follows Lambda1VR's gameplay recenter on a reference-space change. [OpenXR reference-space change timing](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrEventDataReferenceSpaceChangePending.html)
- The OpenXR fixture checks that a stage event is irrelevant, a scheduled local event leaves earlier frames alone, and the transition clears stale controller input. The desktop fixture shifts the reported headset origin, verifies that the eye returns to the gameplay center, and checks that a held trigger does not issue an attack during the transition.

## Verify both hands through the stock Sven relay

- The Monado wave fixture now accepts `SVENVR_TEST_WAVE_HAND=left` or `right`. Put the setting inside the isolated command so it reaches both the capture process and the stock-server observer. In the README's capture-and-replay command, use `--x11 -- env SVENVR_TEST_WAVE_HAND=left bash -ceu` and repeat with `right`. The simulated Index device moves the selected grip while the other device keeps its position.
- Stock Linux and Windows Sven 5.26 dedicated servers relayed both low–high–low waves. The Windows server and observer ran in the isolated Wine environment. In both cases the selected Gordon wrist rose and returned, the other hand stayed still, and the Studio snapshots preserved the joint lengths on Gordon and the held Egon. The Egon's right-hand attachment stayed fixed through the left-hand wave. Simulated position loss restored both stock arms and the weapon. All 30 isolated tests passed.

## Verify a single controller dropping out through Monado

- The wave fixture now captures a five-sample sequence. Monado disconnects the virtual right controller during the raised pose while leaving the left controller tracked. The original sender turns that into a left-only pose, the stock Sven relay forwards it, and the observer checks the right wrist midway through its fade and after it returns to stock. The left wrist keeps its transmitted pose, the held Egon returns with the right arm, and both rigs retain their joint lengths.
- Both wave directions passed on the stock Linux dedicated server. The left-hand wave and dropout also passed through the stock Windows server and Windows observer under Wine. The fixture still checks the separate head-only sample for simulated headset position loss. All 30 isolated tests passed.

## Verify a returning controller against the stock relay

- The simulated Monado trace now includes the first real sample after reconnecting the right controller, before the separate head-only sample. The observer checks that the returning wrist starts at stock, reaches an intermediate pose at 42 ms, and returns to the tracked pose and held Egon attachment. The left wrist keeps its tracked pose throughout, and both arms keep their joint lengths.
- Both wave directions passed with the stock Linux server. The left-hand wave with right-controller recovery also passed with the stock Windows server and observer under Wine. All 30 isolated tests passed.

## Keep the scope stabilization setting through off-hand tracking loss

- Losing the off-hand stick action now disarms the stabilization shortcut. If the click returns held, it takes a real release and fresh press to toggle the setting. The scope keeps filtering the dominant hand while its aim remains tracked, including in one-controller mode.
- The scope unit test checks continuous aim filtering through off-hand loss, suppression of the returning held click, and a fresh press after release. The isolated Monado render on stock `svencoop1` doubled a scope marker from 87 to 174 pixels while the eye views stayed at 2 and 3 pixels. The separate software OpenGL capture probe also submitted the scope inset. All 30 tests passed.

## Accept a scope grip release during position tracking loss

- An unavailable controller pose no longer prevents an active proximity scope from responding to a real off-hand grip release. Scope exit still observes the stock weapon cooldown and waits for Sven's FOV to acknowledge it. Missing tracking and missing grip input alone leave the scope open. When the headset and dominant grip remain tracked, lowering the dominant hand can still exit the scope even if the support pose disappears.
- The scope state regression checks that missing input leaves an active scope alone, an actual release can exit without a pose, and a new approach must cross the normal entry threshold. The desktop adapter fixture drives a stock sniper zoom command, injects the pose loss and release, checks for exactly one zoom-out command, and verifies that stereo continues after the inset closes. All 31 isolated tests passed. Simulated Monado also submitted the separate scope in native Vulkan and OpenGL capture.

## Wait for delayed Steam Frame controller actions during preflight

- The strict controller probe keeps waiting within its existing frame budget when both native controller poses are tracked but a required action is inactive. It passes only when both hands have the required poses and actions in the same frame. If the wait expires, it reports the missing actions from the most recent frame with both native controller poses. Session loss still closes the current frame empty and stops immediately. [Steam Frame input](https://partner.steamgames.com/doc/steamhardware/steamframe/input) · [OpenXR active action state](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrActionStateBoolean.html)
- The mock alternates a missing right-hand face button and an unavailable left-hand movement axis, then reports both hands ready. A separate injected session loss stops the remaining action queries. All 31 isolated tests passed. The real simulated Monado probe submitted stereo, scope and menu layers, and reported tracked aim and grip for both simulated Index controllers.

## Retry transient controller profile queries

- A failed interaction-profile query now schedules a retry for that hand after the next action sync. Sven holds that hand's button and axis input while the mapping is unknown, but continues reading its tracked pose for rendering and co-op. The other hand keeps its input active. After a profile resolves, a held button or off-center axis still needs a neutral sample before it can act. [OpenXR interaction profile queries](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrGetCurrentInteractionProfile.html)
- The controller regression replaces a Vive profile with a thumbstick profile, injects a transient query failure for only the changing hand, and verifies recovery without another profile-change event. The simulated Monado fixture injects one failure into the first usable runtime profile query and confirms that both profiles return. All 31 isolated tests passed.

## Stop stale haptics when a controller profile changes

- Sven now stops and clears the active vibration for the affected hand when its OpenXR profile changes or a profile query fails. This also prevents an old high-amplitude pulse from suppressing new feedback on the replacement controller. While the mapping is unresolved, Sven skips new pulses for that hand and leaves the other controller's feedback active. [OpenXR haptic stop](https://registry.khronos.org/OpenXR/specs/1.1/man/html/xrStopHapticFeedback.html)
- The regression starts a two-hand weapon pulse, replaces one profile, verifies that only the affected hand receives a stop, then checks that a shorter pulse can start immediately. It also covers a failed profile query, no new pulses while that hand is unresolved, and a new pulse after recovery.

## Resume an external keyboard reply after SDL queue pressure

- The desktop adapter records how much of an accepted external keyboard reply SDL has queued. If the event queue temporarily refuses text, the adapter resumes from the first unsent UTF-8 character on a later focused frame. A chat submission retries Enter separately. Changing the game window or disconnecting discards any pending reply. [SDL event queue](https://wiki.libsdl.org/SDL2/SDL_PushEvent)
- The adapter fixture rejects the second text event at the SDL queue boundary, then checks that the accepted UTF-8 reply arrives exactly once. It also checks that a replacement window discards the remainder and that a failed chat Return can be retried without resending the text. All 32 isolated tests passed.

## Preserve tracking-stop retries when the engine rejects a pose

- The client records a live pose only after Sven's unreliable command callback accepts it. Rejected pose attempts remain rate-limited and use a separate timestamp from the tracking-stop retry. The console status now reports when the client last queued a pose.
- The regression drops the first stop packet and rejects a new pose when tracking briefly returns. The observer receives the stop retry over UDP and restores the stock arm animation. This passed on Linux and with the Windows observer in isolated Wine. All 32 isolated tests passed.

## Keep stereo running when the Vulkan HUD upload is busy

- The Vulkan capture path now checks whether the HUD's previous upload is finished without waiting. A busy HUD skips its layer without acquiring another image. The buffer stays pending for the next frame. A lost device still ends the session. [Vulkan fence waits](https://docs.vulkan.org/refpages/latest/refpages/source/vkWaitForFences.html)
- The simulated Monado regression reproduced the previous 250 ms wait budget by inspecting the fence call. It then confirmed a zero-timeout check, no HUD image acquisition on the delayed frame, stereo and scope submission throughout, and HUD recovery on the next frame. The native Vulkan smoke test on Sven's installed `svencoop1` also retained the 2× scope inset. All 32 isolated tests passed and both Windows variants built.

## Resume avatar subscription after a refused command

- The observer remembers which subscription modes Sven accepted. A rejected command is retried on the next in-world poll with the same nonce. Previously queued modes keep their existing order for compatibility. A connection or sign-on reset discards the partial negotiation. A rejected subscription health check also retries on the next poll. [Valve client engine API](https://github.com/ValveSoftware/halflife/blob/master/engine/APIProxy.h)
- The new regression injects failures partway through negotiation, on the health check, and on the final mode before a fresh sign-on. It passes on Linux and in isolated Wine. All 33 isolated tests passed.

## Apply every announced tracking-origin change

- The OpenXR session now keeps pending changes to the local tracking origin in display-time order. It clears the old input and panel anchor when the first frame reaches each change. Notices for the same instant share one reset, and notices for other reference spaces leave the local origin alone. [OpenXR reference-space changes](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrEventDataReferenceSpaceChangePending.html)
- The regression queues two distinct changes and a duplicate before rendering either changed frame. Both distinct changes interrupt held input at the announced time. The frames between them can accept neutral input again. All 33 isolated tests passed, both Windows variants built, and simulated Monado submitted stereo, the scope, the HUD, and floating menus with software rendering.

## Preserve the controller's final menu drag position

- A panel drag keeps its controller pointer through release. If the pointer crosses the panel edge on the release frame, Sven gets the final clamped coordinates before the other hand can take over. The haptic click now goes to the controller that clicked.
- The adapter regression observes the SDL press and release coordinates and the OpenXR haptic hand. It also verifies that losing a tracked pointer releases at the previous coordinates without triggering a held substitute controller. All 34 isolated tests passed, both Windows variants built, and software-rendered Monado submitted the floating menu.

## Register the PICO SDK's 4 Ultra controller profile

- When the runtime advertises `XR_BD_controller_interaction`, Sven VR now suggests bindings for PICO's vendor-specific 4 Ultra profile. It uses the same aim, grip, analog and click controls, thumbsticks, face buttons, and haptics as the standardized profile. Menu is suggested for the left hand. [PICO Unity OpenXR SDK](https://github.com/Pico-Developer/PICO-Unity-SDK/blob/main/XR/Runtime/Scripts/OpenXRFeatures/Interactions/PICO4UltraControllerProfile.cs) · [Khronos Ultra profile](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XR_BD_ultra_controller_interaction.html)
- The OpenXR mock checks the vendor-specific profile on an OpenXR 1.0 runtime with only the original PICO extension enabled. It also checks both Ultra profiles on the newer extension set and checks that their right-hand bindings exclude Menu. All 34 isolated tests passed, and both Windows configurations built.

## Keep native Vulkan gameplay active while an eye fence is busy

- A nonblocking check of a busy eye fence now defers both eyes without switching gameplay to the floating panel. The adapter keeps gameplay input active through the same path used for a late OpenXR image. An actual command-buffer setup failure can still show the panel. [Vulkan fence waits](https://docs.vulkan.org/refpages/latest/refpages/source/vkWaitForFences.html)
- On the installed `svencoop1` map, software-rendered Monado injected a busy right-eye fence. Neither eye took a new image on the deferred frame. The compositor received an empty frame, and both eyes and the native scope recovered on the next frame. Separate checks confirmed panel fallback for setup failure and recovery from a late image without a second acquire. All 34 isolated tests passed, and both Windows configurations built.

## Trace the simulated wave through the production sender and stop

- The isolated Monado probe now feeds tracked poses into the production pose sender and captures the commands from its engine callback. It verifies that the sender is silent before opt-in, emits the capability probe, and switches to full wrist samples after the simulated reply. The last captured command is the production stop.
- The stock dedicated-server fixture parses the commands with Sven's tokenizer under a bot's identity, records the real relay messages, and requires a reliable reset after the stop. The observer replays the messages over UDP on Gordon and the held Egon. It checks both wave directions, controller dropout and recovery, and fixed limb lengths. After the stop it checks immediate stock animation and rejection of a late copy of the last pose.
- The expanded test passed for both wave directions on the stock Linux server and for both on the stock Windows server and Windows observer under Wine. All 34 isolated tests passed. This uses simulated Monado, supplied client engine callbacks, and replay between the running components. Steam-authenticated client transport remains a separate check.

## Use Lambda1VR's head-relative fallback for hand-directed walking

- The hand-relative movement setting now uses the headset's heading while the movement hand has an active stick and a tracked grip but no aim pose. A tracked aim alone can also support movement. When both poses are unavailable, that hand stops contributing movement. Sven's original user command still carries the movement and the weapon's aim independently.
- The desktop adapter tests drive the Default and Alt2 layouts through Sven's refdef and movement callbacks. They verify the 90° heading fallback, loss of both poses, resumption of hand-relative movement, and suppression of an Alt2 trigger held across weapon aim loss and recovery. All 36 isolated tests passed. Both Windows configurations built, and software-rendered Monado detected simulated Index input and tracking recovery.

## Mount the picture-in-picture scope on the tracked viewmodel

- The optional `SVENVR_SCOPE_MOUNT` setting places the lens at an adjustable forward, right, and up offset from the tracked weapon. The fourth value is the lens diameter in GoldSrc units. The adapter mirrors the lateral offset for left-handed models and converts the mounted point relative to the rendered eyes into OpenXR tracking space. Lens size and distance determine its projection while the scope camera retains Sven's shot origin and aim.
- The scope unit test checks a rotated tracking origin, handedness, and lens projection. The desktop regression uses the regular viewmodel and zoom callbacks and verifies that lost tracking falls back to the centered scope. Simulated Monado accepted a model-mounted quad alongside native Vulkan stereo on `svencoop1`. This used a synthetic weapon pose and adjustable mount rather than a calibration for a specific weapon model. All 37 isolated tests passed and both Windows variants built.

## Use the stock crossbow and M40A1 eyepieces

- The shipped Studio v10 viewmodels have no attachment table entries for the lens. The crossbow's `lensCHROME.bmp` vertices use the `crossbow parent` bone. The standard and Opposing Force M40A1's rear scope ring uses the `Stock` bone and the same bone-local geometry. Sven VR checks the model header name, size, and bone layout before applying those measurements. [Valve Studio model layout](https://github.com/ValveSoftware/halflife/blob/master/engine/studio.h)
- With `SVENVR_SCOPE_MOUNT=stock`, the adapter samples the animated bone during the tracked weapon's Studio draw. It places the lens and updates the projection before the scope pass. The point follows the same left-hand reflection as the model. Unrecognized viewmodels use the usual placement.
- Read-only fixtures loaded the installed viewmodels and passed the sampled Studio matrices through the actual scope capture hook. Linux checked the stock and Opposing Force rifle, and the Windows fixture under Wine checked the stock crossbow and rifle. The desktop adapter test verified application to the OpenXR placement and fallback on tracking loss. Simulated Monado submitted the mounted scope on `svencoop1` using a synthetic weapon pose. All 38 isolated tests passed.

## Replay simulated headset and controller poses across the model roster

- The stock-server test can replay a simulated Monado wave against all installed base-game player and held models. It checks rigid transforms, parent-to-child lengths, tracking loss, recovery, and the reliable reset. Head-mounted models follow the tracked head during the tilt and return to their neutral tracked pose after the wave. The fixture previously required a tilt even at the neutral samples.
- Both wave directions passed on the stock Linux server with the Linux observer and on the stock Windows server with the Win32 observer under Wine. All four runs preserved lengths across 101 player rigs, 35 arm-attached models, and two head-attached models. The separate stock-server impairment and lifecycle replay and all 39 CTests passed.
- Steamworks in the stock client fails before LAN sign-on. A syscall trace showed that providing the desktop Steam PID file still leaves the process invisible in the private PID namespace. The game runner continues to isolate graphics devices, the display and the process namespace. [Steamworks initialization](https://partner.steamgames.com/doc/api/steam_api)

## Draw owned stock and custom weapons from the backpack

- Sven 5.26’s `invnext` reads the occupied slots from the client’s table at Linux ELF RVA `0x6552c0` and Windows PE RVA `0x1f8328`. Both builds use ten rows with a stride of 26 pointers and scan positions zero through 24. A slot points to a `0x35c`-byte weapon record whose classname begins at offset zero and ID is at `0x9c`. The selector sends the classname through the engine’s stock server command and writes the ID to the weapon selection byte for prediction. The adapter checks the build before reading the table and verifies record boundaries, ID and classname. [Lambda1VR-PC’s configurable backpack](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c)
- The adapter regression supplies a custom weapon with ID 42 and checks the ordinary selection command, movement command byte, grip-release return, and behavior when the weapon is absent or dropped. Full authenticated gameplay with a custom Sven weapon still needs validation.

## Select weapons from the off-hand grid

- The wrist-mounted grid lists the weapons Sven reports as owned, in stock inventory order. The weapon controller’s aim highlights a tile. Releasing the off-hand button selects the displayed tile when the grip is still held and the weapon is still owned. Losing tracking, releasing the grip first, or pointing off the panel cancels the selection. Alt uses its second face button so the flashlight and voice chord remains available. [Lambda1VR-PC weapon panel](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/ref/gl/gl_openxr.c)
- All 44 isolated tests passed, including selection in both handedness modes and Alt, page changes, cancellations and trigger suppression. Simulated Monado with CPU rendering accepted the OpenXR quad beside native Vulkan eyes, depth and scope on `svencoop1`. A separate test verified published hover pixels, reuse while the wrist moved, recovery after a swapchain wait timeout and scope priority on a two-layer runtime. Both Windows variants compiled. Native headset behavior and authenticated co-op remain unverified.

## Validate regular Linux with simulated Monado

- Added a Linux-only validation command using the existing GPU-isolated runner. It checks Linux CTests, software OpenGL and Vulkan, controller tracking, both simulated waves through the stock relay, the crowded relay, ladder movement, and a comparison of real stock and modded LAN sign-on. The LAN test uses the regular Linux launcher. The dedicated-server fixture accepts the same colon-separated library path as the simulator, which allows the observer to load i386 PulseAudio dependencies outside the system library directories.
- All 43 Linux CTests passed. Simulated Monado submitted the floating panels and weapon grid, recovered after injected Vulkan and OpenXR failures, and rendered the installed `svencoop1` map with depth and the scope inset. The marker measured 87 and 174 pixels in the lens at 1× MSAA and 86 and 173 pixels at 4×. It stayed at 3 pixels per eye. Sven’s launcher also ran the packaged Linux preflight and submitted stereo, scope, HUD and menu layers. The additional native server fixtures passed all five grenade cases and separated ladder steering from weapon yaw.
- Both simulated Index waves reached the Studio observer through the stock Linux relay and UDP replay. The tests preserved joint lengths on 101 player rigs and 37 attached models, including during tracking loss and recovery. A 32-player relay run delivered at least 19 poses to every sender–viewer pair. The impaired replay reached Studio in 125 ms with a dropped packet and a reordered packet. The same-map restart rejected the stale stream and resumed fixed-length tracking.
- The unmodified LAN server started, and both the stock and VR clients stopped at Steam initialization. The suite ended with status 77. Every isolated run removed its scratch directory, and the tests used no hardware graphics devices.

## Restore stock hand overlays after a relay reload

- The stock viewer’s first `.svenvrwatch 1` command used to return before the plugin initialized its viewer state. During map startup the plugin now keeps the beam sprite handle in a hidden, non-solid stock entity. A live reload can recover that map's handle and enroll the stock viewer immediately. A plugin installed after map startup tells the viewer to change maps if the sprite is unavailable. The isolated server confirmed that a direct lookup of an unprecached sprite terminates the server, so the reload path reads the existing entity's model index. [Sven model lookup](https://wiki.svencoop.com/CEngineFuncs#ModelIndex)
- The new regression reproduced the dropped stock subscription on Sven 5.26. With the fix, the dedicated server delivered the first post-reload wave as a stock beam overlay and as full-wrist player-model poses. The stock viewer could stop watching. The simulated Monado wave and the same-map restart replays both kept joint lengths fixed across 101 player rigs and 37 attached models. They ran with private networking and software graphics.

## Stop a shared pose when the sender opts out

- The console opt-out previously relied on the unreliable stop and then cleared the selected peer, which prevented the next frame from retrying. It now sends the stop through Sven's reliable server command queue before clearing the peer. A refusal gets one unreliable attempt. Temporary tracking pauses keep their existing retry behavior. [GoldSrc client commands](https://github.com/ValveSoftware/halflife/blob/master/engine/APIProxy.h)
- The console regression reproduced the old behavior and now covers accepted and refused reliable commands, expired poses, and silence after opt-out. All 43 Linux CTests passed. Simulated Monado captured the left-hand wave with the new opt-out and the right-hand wave with a temporary pause. The stock Linux server relayed both waves and returned a reliable reset. The UDP observers preserved lengths on 101 player rigs and 37 attached models and rejected a stale sample after the reset.
- A fresh i386 Steam Linux build passed its dependency check and launched the software OpenXR preflight through Sven's normal Linux script. It submitted stereo, scope, HUD and menu frames. The build and test scratch directories were removed. Live Steam-authenticated co-op on the current package remains unverified.

## Verify the stock engine’s VRIK message fields

- The Linux Monado wave fixture can now load a temporary Metamod module that observes the stock dedicated server’s `TextMsg` writes. It verifies the capability reply, subscription acknowledgement, six unreliable poses and one reliable reset. It checks each message’s recipient, delivery type, leading byte and NUL terminator against the expected wave.
- For both simulated Index hands, the observer confirmed its subscription using the captured acknowledgement, then replayed the pose bytes over UDP through the client message handler and Studio renderer. All 101 player rigs and 37 attached models kept their original joint lengths and returned to stock animation after the reset. All 43 Linux CTests passed. The engine capture uses stock server bots and the observer is a fixture, so authenticated client transport remains open.

## Enable stereo on ordinary Linux launch

- The documented regular launch command now enables OpenXR and stereo by default. `SVENVR_STEREO=0` still selects the floating gameplay panel, and `SVENVR_OPENXR=0` still selects monitor play. The normal graphics preference is OpenGL first and the existing Steam entry point still prefers Vulkan.
- An isolated launcher regression loads the real i386 adapter with the original Sven 5.26 fingerprints and a small executable in place of the game. It confirms that the source launcher and an installed layout both forward game arguments, enable stereo, and honor the panel, monitor and explicit Vulkan settings. The real-client LAN comparison now uses the regular launcher defaults.
- All 43 Linux CTests, the simulated Monado rendering checks and both full-roster waves passed. The crowded relay delivered 20 updates to every one of the 992 sender–viewer pairs, and the impaired UDP replay reached the Studio draw in 125 ms. The ordinary LAN comparison again stopped at Steam initialization in both clients. The validation command returned 77 and removed every isolated run directory.

## Discard a queued pose that arrives just after a stop

- The stock Linux parser reproduced a case where a reliable stop arrived before the sender’s first queued pose. The relay accepted that pose even though sharing had stopped. The relay now applies its existing 75 ms sender limit on a stop when the first sample has yet to arrive or the previous sample has expired. An expired sample does not generate another viewer reset, and a duplicate stop after clearing an active pose still lets the next valid stream resume.
- The dedicated-server fixture passed both ordering cases and its existing duplicate-stop and resume checks. Simulated Monado also passed the full-roster wave and opt-out replay using captured engine messages. All 43 Linux CTests passed.

## Recover a confirmed viewer after the relay goes silent

- A viewer that had received an acknowledgement kept checking the old subscription indefinitely if a replacement relay never answered its health checks. It now starts a fresh subscription after four seconds without a matching acknowledgement or accepted pose. Valid poses keep the subscription alive, and older relays that never acknowledged stay on their existing check interval.
- The regression reproduces silent failure, then verifies that fresh poses avoid unnecessary resubscription and that queued packets under the old nonce are rejected. The stock Linux relay test replays the real reload traffic a second time with its reset reply withheld. The observer negotiates again and applies the next wave at fixed joint lengths. The full roster, engine-captured simulated Monado wave and all 43 Linux CTests passed inside the GPU-isolated runner.

## Preserve the desktop view during scope rendering

- The OpenGL scope pass now saves the wide desktop view and restores it after the scope lens is captured. The same fix applies when the Vulkan renderer uses OpenGL to capture the lens. The copy runs only when the game draws a separate OpenGL scope pass.
- Simulated Monado verified the desktop and lens pixels separately, including a 4× MSAA scope source. A separate llvmpipe test restored the pixels of a 4× MSAA desktop back buffer. On the installed `svencoop1` map, the native Vulkan lens enlarged the marker from 87 to 174 pixels while it stayed at 3 pixels per eye in the wide view. All 43 Linux CTests passed.
- The simulated right-hand wave passed through the stock Linux relay and UDP replay. The Studio observer preserved joint lengths on 101 player rigs and 37 attached models. Tests ran with software graphics in the existing isolated runner.

## Qualify Linux pose traffic across a map transition

- The regular Linux suite now tests both a same-map restart and a change from `svencoop1` to `svencoop2`. The stock dedicated server relay and UDP observer rejected old poses and resumed fixed-length animation across the full roster of 101 player rigs and 37 attached models.
- In the 32-player relay fixture, alternating players raise different hands. All 992 sender–viewer pairs received their updates. The Studio replay checked the assigned hand for all 31 visible teammates, verified that their other hand stayed in place, and checked that both arms kept their lengths and returned to stock animation after expiry.
- With the optional i386 Metamod build, the suite checks Sven's outgoing capability, subscription, pose and reliable reset message bytes for both simulated Index hands. The same arguments add stock Linux physical grenade and independent ladder-steering checks.

## Show tracked gloves in OpenGL stereo

- The default Linux path now draws Gordon's glove meshes at the tracked grip poses. Both eyes share the same rigid mesh placement, and each eye samples chrome from its own viewpoint. The dominant glove clears while carrying a weapon, and the off-hand glove clears while bracing. Menus and the separate scope pass keep their existing content.
- The adapter regression verified drawing once per eye, hiding an occupied or untracked hand, and resuming after tracking recovers. The same regression passed in a build configured without Vulkan. With simulated Monado and software graphics, the OpenGL test submitted both eyes, verified glove pixels and depth occlusion, and recovered the original texture and render state. The native Vulkan glove test on `svencoop1` and all 44 Linux CTests passed.

## Mount the gameplay HUD on OpenGL wrists

- The existing `SVENVR_HUD=wrist` option works in OpenGL stereo, including builds without Vulkan. It uses the same health, suit and ammo regions as the native Vulkan renderer. OpenGL submits the cropped rectangles using the binding’s bottom-left image origin. [OpenXR OpenGL swapchain coordinates](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/extensions/khr/khr_opengl_enable.adoc#swapchain-images)
- Simulated Monado verified that the uploaded HUD kept transparent pixels outside the stock sprites. It accepted both wrist panels, skipped a busy HUD image without delaying stereo, and used a single head-relative HUD when only one extra layer was available. The scope kept that layer when zoomed. The adapter regression also checked that stock menus received their normal redraw. All 45 Linux CTests passed.

## Track Sven's stock flashlight in Linux OpenGL

- Sven 5.26's Linux entity-light routine at `hw.so+0xffe70` uses the local player index for the wall light and that index plus 64 for the nearby entity light. It caches those records at `0x1bda63c` and `0x1bda640`, with stock radii of 80 and 128 units. The adapter checks the renderer build ID, the two pool bounds, the local flashlight effect, the keys, and the expiry before moving the lights.
- The existing tracked grip, two-handed aim, head and reverse options now drive those lights in OpenGL. The stock model sits at the grip, and the world trace starts at its lens. The adapter restores the temporary changes after stereo and scope capture and preserves any record the engine updated in the meantime. [Lambda1VR-PC tracked flashlight](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L2017)
- The isolated ABI probe moved and restored light records allocated by Sven's real Linux renderer. The adapter regressions verified tracked, head-mounted and reversed aim, checked that only the local light records changed, and exercised a slot reused by the engine. Simulated Monado submitted the textured flashlight prop in OpenGL stereo and verified depth occlusion. OpenGL-only builds also expose the existing wrist HUD hook through the Linux loader.

## Keep one tracked flashlight across the stereo render paths

- When native Vulkan draws the tracked flashlight, its dynamic light list skips the validated stock wall-light record for that player. Other world lights retain their normal priority. When the native scope falls back to an OpenGL render, Sven's stock light records use the tracked beam for that pass.
- HUD resets and disconnects restore the temporary light changes immediately and discard pending glove or flashlight geometry. The regression checks a zoomed frame and an interruption after the light was moved. The dynamic-light regression checks that an unrelated light fills the freed slot at capacity.
- All 48 isolated Linux CTests passed. Simulated Monado accepted the OpenGL flashlight prop and the Vulkan scene with a forced scope fallback on `svencoop1`.

## Keep the welcome dialog's trigger press out of gameplay

- Sven can show the VGUI cursor before it has ever enabled relative mouse mode. The adapter now recognizes the visible stock cursor on the first view and checks it again before building a gameplay command. A trigger held in the menu stays consumed through dismissal until a neutral sample arrives. Outstanding synthetic mouse presses also suppress stock primary attack until the adapter releases the click.
- The previous build scheduled stereo behind the initial modal in the fixture. The regression now verifies panel presentation, release of the synthetic mouse click, a second modal opening after the view callback, recovery from a failed panel capture, and firing after a fresh trigger press. All 49 Linux CTests passed. Simulated Monado passed the separate OpenGL menu and scope submission check with software rendering.

## Verify the stock Linux LAN endpoint before client sign-on

- The ordinary-server check and the simulated-wave relay now verify a stock LAN ping and a `getchallenge steam` reply from the running Sven 5.26 dedicated server over private loopback UDP. Failure to reach the server is a test failure, distinct from the clients stopping during Steam initialization.
- The ordinary server and the VRIK relay both answered. The simulated left-hand wave reached the production pose handler through the recorded engine messages and UDP observer. It kept the joint lengths of all 101 installed player rigs and 37 attached models. Both real clients stopped during Steam initialization, so the ordinary-server test returned 77 after the UDP check.

## Prevent a wrist flip while upgrading the pose format

- The viewer preserves the unwrapped legacy roll while blending it with a full wrist orientation. While that blend is partial, subtracting a whole turn from the source angle can rotate the displayed wrist as soon as another sample arrives.
- The new regression crosses the roll boundary while upgrading from SVIK4 to SVIK5, interrupts the transition with a fresh sample, and checks that the wrist matrix and both arm lengths are continuous on the arrival frame. It reproduced the flip on the previous code. All 49 isolated Linux CTests passed with the fix.

## Check controller reach before encoding network poses

- The sender checks the measured hand position against the relay's 85-unit radius before rounding. A measurement just outside the sphere can round to a valid packet position, which previously kept that hand active on the observer. A measurement inside the sphere can still round toward the origin when needed to stay within the wire limit.
- The simulated Monado wave checks that an out-of-range right hand drops from the pose while the left hand stays tracked. It then replays recovery through the stock server's pose messages and the UDP observer, checking that the right arm and attachment blend back at their original lengths.

## Verify OpenXR through the installed Linux Steam entry point

- The isolated Linux suite now launches the i386 probe through the installed Steam entry. The probe uses simulated Monado and software Vulkan to submit stereo views, the scope, and a floating menu.
- A failed log write previously returned a launcher error even though the preflight is designed to give Sven a successful launcher return. The console now retains the probe's own status when saving the log fails. The regression forces a log write failure and checks the OpenXR error, reported status, and launcher return.

## Reject unsupported Linux client callbacks

- The preload adapter checks the loaded client's ELF build ID before wrapping callbacks that use Sven 5.26 structures. A matching path and export name previously sufficed when the adapter was preloaded directly. The launcher still checks both library hashes before starting the game and identifies which library failed verification.
- The isolated fixture uses harmless 32-bit libraries with and without the installed client's build ID to exercise callback selection. It also checks each launcher hash rejection and verifies that a game path containing a backslash works with both launchers.

## Retry a refused VRIK viewer unsubscribe

- Turning model viewing off clears the local pose immediately. A refused reliable unsubscribe now retries every 250 ms on the connection where viewing was enabled. A reconnect or a new viewing request cancels the retry.
- The regression refuses the command twice, checks that the next accepted attempt ends the retry, and covers re-enrollment and reconnecting to the same endpoint before a stop can be sent.

## Finish combined pose opt-out after queue refusal

- `svenvr_pose_share` clears the selected endpoint immediately. It retains only the pending stop and unsubscribe for the original connection if Sven's queues refuse them. Pose-stop retries end at the pose's normal expiry. Peer changes, disconnect, sign-on, and a new sharing selection clear the pending commands.
- The console regression rejects both stops and checks that a later frame queues them while pose sharing stays disabled. The simulated Monado opt-out fixture also rejects both queues before retrying the reliable pose stop and passing it through the stock relay.

## Clear the old scope when switching weapons or connections

- A weapon change can arrive between the reduced FOV and the end of the reset. The Linux adapter keeps both eyes wide while the departing weapon's FOV widens, then accepts a new zoom for the new weapon. Disconnect clears the previous scope and tracking state.
- The desktop fixture checks that two successive residual FOV samples leave stereo active without a lens, then reconnects with the same reported FOV and verifies that a fresh scope renders.

## Package the Linux client and optional pose server

- The Valve Sniper build stages the Linux i386 client, the bundled OpenXR loader, and the optional OpenVR keyboard loader. It also stages the AngelScript relay in a separate server archive with the plugin entry and setup instructions. Both archives include install notes and are listed in `SHA256SUMS`.
- Both extracted archives passed a check against the stock game installation with no warnings. The installed Steam entry loaded the packaged adapter in the launcher fixture, then its packaged OpenXR probe submitted stereo, the scope, and a floating menu through simulated Monado and software Vulkan.

## Exercise the packaged relay on the stock Linux server

- The untouched AngelScript file from the archive loaded alongside Sven's stock PlayerManagement plugin on `svencoop1`. The archived-relay fixture retains the stock entries and uses the archived script as the base for its instrumentation and reloads.
- Simulated Monado supplied the right-hand wave. The instrumented Sven server sent six pose messages and a reliable reset. Replaying them over UDP restored stock animation after the stop and verified fixed joint lengths across 101 player rigs and 37 attached models.

## Use the OpenGL-first default for ordinary Linux Steam launches

- The installed Steam entry uses the same renderer order as the direct Linux launcher. The explicit `SVENVR_FRAME_MODE=play` preset prefers native Vulkan for Steam Frame and continues to honor renderer overrides.
- The launcher tests check both modes. Simulated Monado opened OpenGL first with the ordinary defaults and submitted OpenGL stereo, scope, and menu after an injected Vulkan setup failure. The rebuilt archive also passed the installed-entry check and ordinary Vulkan preflight.

## Reject incomplete OpenGL captures

- The capture path now checks for a complete framebuffer and a readable color attachment before blitting. Unreadable sources return a failed capture and release the acquired OpenXR image without carrying stale pixels forward as a successful capture.
- The isolated OpenGL fixture exercises an incomplete framebuffer, a draw-only framebuffer, and an unattached read buffer. It then submits both eyes and the scope from a valid source. The four-sample sRGB transport and wide monitor mirror checks also passed.

## Rebase room-scale motion when tracking returns

- The Linux adapter discards its previous room-scale sample when an OpenXR frame skips rendering, loses focus, or lacks position tracking. It does this at frame time, so it also works when Sven builds no movement command during the gap.
- The adapter regression reproduced a 200-unit-per-second side command after a 5 cm tracking discontinuity. The corrected first sample sends zero movement and recenters the tracked position. A subsequent step moves normally. The check also covers consecutive Sven commands sharing one OpenXR sample and resuming after a menu pause.

## Run Linux qualification with the installable archives

- The Linux suite can verify the distribution checksums and stage the packaged client for the Steam entry and ordinary-server checks. It can use the packaged AngelScript relay for both simulated Monado waves, same-map restart, map transition, and the 32-player test.
- The client rebuilt with the room-scale fix passed the movement and pose-sharing regressions when those tests loaded the extracted adapter library. Package checks found no copied game files. Corrupting a copy of the relay archive caused validation to stop at its checksum before any test launched.
- All 50 Linux CTests and the software OpenXR fixtures passed. Both captured hand waves preserved lengths across 101 player rigs and 37 attachments. The archived relay passed packet loss, restart, map transition, and crowd tests. The unmodified dedicated server answered the LAN ping and sign-on challenge. The stock and packaged clients both stopped at Steam initialization, leaving the live Steam join unverified.

## Replay server messages through the packaged client adapter

- The Linux UDP observer can link the game adapter and verifies the resolved library when it stages a client archive. It sends the captured engine messages through the shipped packet decoder and Studio IK. The standalone observer remains available for builds without the native renderer and for Wine tests.
- The archived adapter applied both simulated Monado waves and the reliable reset from the stock Sven dedicated server. All 101 player rigs and 37 attached models kept their joint lengths. A loopback test using the linked adapter passed with dropped and reordered messages, and the archived adapter replayed all 31 teammates in the crowd test at fixed arm lengths.

## Require neutral input after a controller loses both poses

- A runtime can report active buttons and axes while a controller has lost its aim and grip poses. The adapter now suspends that hand's input and waits for release or stick center as applicable. A remaining pose keeps input available, and the other hand retains its own input state.
- The regression removes only one hand's poses while keeping its actions active. It checks that held inputs stay blocked when tracking returns, that the other hand keeps working, and that the affected hand responds after returning to neutral.

## Retry canceling chat from a VR keyboard

- If the SDL event queue refuses Escape while dismissing a VR chat keyboard, the adapter retries for the original window once focus returns. A window change or disconnect discards the queued cancel. Controller gameplay and keyboard shortcuts stay paused while the cancel is pending.
- The Linux regression covers a refused Escape after SteamVR cancellation, focus loss, retry, and discarding the cancel on disconnect or a window switch. It also checks that the retry sends neither chat text nor an Enter event.

## Verify look-directed swimming on the stock Linux server

- The Linux adapter generates movement commands from mocked headset and controller poses. The stock dedicated server applies those commands to a bot in the `svencoop2` water. A 30° upward look produces the same 30° travel slope with the weapon aimed up or down. Looking down reverses the slope, and controller crouch descends while looking up.
- Sven's combined movement cap changes the resulting speed for some weapon angles. The check measures the direction of travel and confirms that the bot stays submerged. All 51 Linux CTests and the existing stock ladder test also passed inside the isolated runner.

## Reject delayed avatar poses after repeated sign-ons

- The Linux observer could reuse a subscription ID from two sign-ons ago if the performance counter repeated its low digits. A queued pose carrying that ID could animate a player after a same-map restart. The observer now seeds its ID once and advances it at every subscription.
- The regression delivers a pose from the oldest of three subscriptions, then delivers the current pose. The previous client archive reproduced the failure, and the rebuilt archive rejected the old pose and applied the new one. All 51 Linux CTests passed. The stock dedicated-server fixture also verified same-map restart, plugin reload and fixed-length waves under queued, dropped and reordered UDP delivery.

## Verify both directions of the crowded Linux relay

- The stock 32-player server checked all 992 sender-viewer pairs, with at least 17 samples per pair, a peak of 848 bytes per viewer tick, and a longest gap of 174 ms in the instrumented run.
- Two independent observers loaded the packaged Linux adapter. Each saw the other viewer and 30 more teammates wave, kept both arm segments fixed, and restored stock animation after expiry. Each also rejected the other viewer’s packets, including packets from teammates common to both viewers. The Metamod fixture verified Sven’s outgoing message bytes and recipients for both recordings.

## Suspend avatar sharing when headset orientation loses tracking

- OpenXR can supply a usable view during a tracking loss. The Linux adapter continues rendering that view and requests a network pose reset as soon as it detects that headset orientation is no longer tracked, even when Sven issues no movement command. A frame skipped by the runtime leaves the existing timeout in effect.
- The adapter regression checks the stop command, head-only recovery, and return of both wrists. It also passed with the extracted Linux archive. All 52 Linux CTests passed inside the isolated runner.

## Recover stereo when the compositor rejects the scope overlay

- When the runtime rejects a scoped frame with additional overlays, the next scoped frame reserves the overlay slot for the scope. An invalid layer error with projection depth first uses the existing color-only retry. If the standalone scope still fails, stereo continues with the inset disabled for the session and the desktop retains its stock weapon FOV.
- The isolated Monado software probe injected a layer-limit rejection and then submitted both eyes with the scope. It also verified scope priority at a two-layer limit. All 52 Linux CTests passed, and the rebuilt Linux archive passed the adapter's scope placement and fallback checks.

## Clear cached avatar poses when the stock player teleports

- Sven can move the rendered player before the reliable relay reset reaches the observer. The client now checks abrupt position changes between recent draws, within the relay's time-based allowance for normal movement. A large jump clears the current pose in both the stereo snapshot and live stream so a new pose can start from stock animation.
- The previous Linux archive reproduced the stale pose after the model jumped. The rebuilt archive passed the same test, including a pose arriving between eye passes and fixed-length arms when tracking resumed. All 52 Linux CTests passed inside the isolated runner.

## Animate arms with intermediate Studio bones

- The client accepts helper bones between recognized shoulder, elbow, and wrist joints. Each section moves rigidly, preserving the original offsets, and a wrist under an unrelated branch remains in stock animation.
- The unit test covers an arm with off-axis helpers in both sections, a target beyond its reach, and partial blends. The Studio regression moves a synthetic custom rig with decoded network poses. The previous Linux archive left that arm in stock animation, and the rebuilt archive moved it while preserving every link length. All 53 Linux CTests passed.

## Keep supported OpenXR bindings when a runtime rejects individual paths

- When a runtime rejects the complete suggestion as an unsupported path, the adapter rebuilds the binding list from paths the runtime accepts. It stops retrying an unsupported profile when no aim or grip binding is accepted.
- The mocked Reverb G2 profile retained all 18 supported suggestions after rejecting two paths. The isolated Monado run injected rejection of one Index trigger-click path, accepted the other 19 paths, and recovered both controllers after tracking loss. All 53 Linux CTests and the rebuilt client archive's installed launcher check passed.

## Keep digital movement available when one controller pose is lost

- Jump, crouch, and off-hand Use in the two-controller layouts accept either a tracked grip or aim pose. The quick crouch-jump sequence clears when its action is unavailable, including on frames when Sven builds no movement command.
- The previous Linux archive dropped all three inputs for the tested grip-only and aim-only controllers. The rebuilt archive kept them and passed the jump rearming regression. The stock Sven server also applied a swimmer's crouch and descended with the off hand's aim pose alone. All 54 Linux CTests passed.

## Qualify the packaged Linux client and relay

- On game client commit `43da845`, the full isolated Linux suite passed all 54 CTests, the installed launcher, the software OpenGL and Vulkan matrix, and the stock-server swimming, ladder and physical grenade checks. The stock server emitted both simulated hand waves, and the packaged observer preserved joint lengths across 101 player rigs and 37 attachments. Same-map restart, map transition, impaired UDP delivery and the 32-player relay also passed.
- The stock server answered a LAN ping and Steam sign-on challenge. Both current clients stopped at Steam initialization before joining, so the suite returned 77. Earlier LAN runs reached the game and displayed networked poses. Those runs used LAN identities and predated this isolated qualification.
- The CTest step now verifies that the desktop, pose console and avatar adapter test executables resolve the library from the archive when a package is supplied. Both archive and local-build CTest paths passed all 54 tests.

## Add a one-controller layout for PICO G3

- In one-controller mode, PICO G3 uses a short Menu tap for the game menu and a neutral hold for the keyboard. Holding Menu also enables weapon cycling, flashlight, reload, Use, and secondary fire. A trigger held across a modifier change must return to neutral before it can attack.
- The input tests cover Menu timing, canceled shortcuts after tracking loss, and gameplay inputs with aim tracking alone. All 55 Linux CTests passed with the rebuilt client archive. Simulated Monado drove both hands through the stock relay, and the archived observer preserved joint lengths across 101 player rigs and 37 attached models.

## Restore the shared tracking center after loading screens

- A swap without a game view callback now pauses gameplay input and sends the avatar stop even when Sven also skips building movement commands. The next tracked gameplay view restores the horizontal lean center while preserving height and heading. `SVENVR_LEAN_RESUME_CENTER=0` keeps the ordinary lean limit on return. [Lambda1VR-PC’s resume centering](https://github.com/ObeseCatLord/xash3d-fwgs/blob/5ffb9ccd9228d5f10c44dae0f808c3793abc67f5/engine/client/vr/vr_client.c#L843-L860)
- The previous archive reproduced both the leftover camera offset and the missing pose stop. The rebuilt Linux adapter passed the regressions for losing and restoring tracking, retaining the lean center on request, and resuming the pose stream.

## Drop stale ladder steering on headset tracking loss

- When the runtime loses headset orientation, headset-directed ladder steering leaves the command on Sven’s ordinary path. The previous Linux archive reproduced the stale climb command with the marker still set after tracking loss.
- The Linux suite now creates head- and off-hand-directed commands through the packaged client adapter and verifies that prediction restores the weapon angle. The stock `svencoop2` fixture replays the client’s impact fields at Sven’s server movement callback. The replay climbed 7.5 units and preserved the original weapon yaw. All 59 Linux CTests passed.

## Protect new avatar poses from stale stereo passes

- An old eye or scope snapshot now yields to a relay reset, retirement, or replacement generation. The remaining draws use stock animation until the next frame takes a fresh snapshot. Ordinary pose packets still stay queued for the next frame so both eyes use the same sample.
- The previous archive reproduced a lost post-teleport wrist pose when the reset and replacement sample arrived between eye passes. The regression also retires the old slot, switches to a shorter custom rig at the same position, and checks that the new pose preserves its 9- and 8-unit arm segments.

## Stop remote poses when OpenXR skips a frame

- The Linux sender now suspends the current pose if OpenXR returns no frame or marks the frame as non-renderable. A pending stop can retry after rendering resumes, even if Sven has not queued a replacement movement command. A fresh queued pose cancels the retry.
- The previous client archive reproduced a live pose after an OpenXR frame failure. The new regression checks missing and non-renderable frames and recovery without a movement callback. The UDP loopback test drops the first stop and rejects a replacement pose, then verifies that the retry restores stock animation in the observer.

## Retry controller Menu taps when SDL rejects the event

- A controller Menu press now retries Escape after a temporary SDL queue error. The pending shortcut stays with its original window and clears on focus loss, disconnect, or an OpenXR interruption. Trigger clicks stay blocked during the menu handoff.
- The previous Linux archive lost a short PICO G3 tap when SDL rejected the first event. The regression checks that the retry queues one Escape, holds back gameplay fire, and discards a pending shortcut on window replacement.

## Keep a held scope shortcut from opening the scoreboard

- The shared off-hand stick click remains assigned to the scope during a loss of weapon aim. After unzooming, the scoreboard waits for a release and a fresh hold. The off-hand poses and stick action must be available when rearming the shortcut.
- The previous Linux archive opened the scoreboard over the centered fallback scope when the weapon controller lost its aim. The regression covers that transition, restoration of the tracked lens, and the scoreboard hold after the stick is released.

## Cancel grip-tap actions when OpenXR switches input sources

- A trigger or grip switching between its analog value and click binding now reports one unavailable sample. A neutral value from the replacement binding no longer completes a grip tap that started on the previous binding.
- The controller test verifies both switch directions, continued input on the other hand, and normal firing and grip-tap reload after rearming. The Linux desktop test now links to the adapter so archive qualification checks the shipped controller code. The standalone Linux build still runs the same test.

## Calibrate physical crouch from a tracked gameplay pose

- The first tracked gameplay position now establishes the shared position origin for leaning, room-scale movement, physical crouch, and networked wrist offsets. The initial headset heading is preserved. Brief position loss keeps the calibrated origin.
- The previous Linux archive falsely crouched when the first tracked position differed from the inferred startup pose. The regression verifies that the tracked view starts centered, a real head drop crouches, and the held crouch returns after position tracking recovers.

## Add Lambda1VR’s percentage crouch mode

- Set `SVENVR_CROUCH_HEIGHT_RATIO` with physical crouch enabled to use Lambda1VR-PC's 1.7 m reference and two-percentage-point release margin. The ratio applies to the recentered posture, including seated play. The existing metre threshold remains the default. [Lambda1VR-PC physical crouch](https://github.com/ObeseCatLord/xash3d-fwgs/blob/5ffb9ccd9228d5f10c44dae0f808c3793abc67f5/engine/client/vr/vr_client.c#L359-L383)
- The Linux command regression checks entry, a partial rise, release, a second crouch, and tracking loss and recovery. The separate threshold tests cover both sides of the trigger and release points and invalid ratio or pose inputs.

## Rearm reach-to-use after missed movement commands

- Update the brace state and invalidate interrupted reach gestures when the adapter reads an OpenXR frame. Sven can skip movement commands during a brief tracking loss or brace, so waiting for its next command could preserve a stale Use input or a held brace.
- The previous Linux archive reissued Use when the off hand returned while still extended. The regression covers independent hand tracking, a brace that begins and ends between movement commands, and a fresh squeeze after brace tracking returns.

## Discard weapon motion across tracking gaps

- Clear melee motion and grenade swing history when OpenXR loses the weapon pose or headset position, including frames where Sven builds no movement command. Losing the trigger input also clears the grenade gesture. Ordinary weapon input stays on Sven's existing command path.
- The previous Linux archive fired a melee attack from a controller reacquisition and aimed a grenade using the earlier swing. The new regressions verify both interruptions, ordinary grenade release after the gap, and fresh tracked actions.

## Stop and rearm controller push-to-talk on input changes

- Read the mapped voice button each OpenXR frame so release and action loss stop recording even when Sven skips movement commands. One-controller mode checks the weapon hand and recognizes a centered shifted stick as the released state for its push-to-talk shortcut.
- The previous Linux archive missed an off-hand stop and failed to start the single-controller stick shortcut. The regressions exercise both fixes, fresh presses after tracking loss, and stopping on grip release without a movement command. They capture Sven's voice commands in memory without transmitting audio. The package checks also exercise the PICO G3 reload chord, which uses the same stick position.

## Add PICO G3 push-to-talk and scoreboard holds

- Hold Menu and center the stick, then hold the upper-left diagonal for voice or the upper-right diagonal for the scoreboard. A selected diagonal stays assigned to that shortcut until the stick centers. Returning through left or right does not trigger reload, weapon cycling, or the flashlight.
- The desktop regression checks both holds, stick and Menu release without a movement command, and rearming after stick input drops out. The previous Linux archive failed at the first voice hold. The packaged adapter passed all 71 Linux tests, including the existing PICO G3 weapon and keyboard shortcuts.

## Reject hardware Vulkan manifests in the isolated runner

- Read the Vulkan ICD manifest before launch and require its declared library to be Lavapipe. The runner still starts tests without GPU device nodes, with a private display and with Mesa software rendering.
- The installed NVIDIA manifest was rejected before the command started. The default run kept Vulkan disabled. With the Lavapipe manifest, simulated Monado rendered the two eyes and doubled the scope target's pixel width without changing its width in either eye.

## Add standalone installers and run the Steam Frame diagnostic

- Preview 2 provides Windows x64, Linux x86-64 and Linux ARM64 installers. They find Sven Co-op through Steam, verify the stock binaries, and record which mod files they own. Updates and uninstall preserve unmanaged files. Windows uninstall restores the original SDL2 library.
- The x86-64 Linux installer passed dry run, install, update and uninstall against a staged copy of the stock binaries. The Windows executable ran under isolated Wine and rejected a directory without Sven. The ARM64 executable installed the Linux client and native diagnostic on the physical Steam Frame.
- SteamVR/OpenXR 2.19.4 submitted ordinary Vulkan stereo at 1728 × 1728 per eye, a scope inset, HUD and a floating menu. The headset exposed the foveation extensions and Turnip exposed Vulkan density maps, but its supported attachment formats differed from the probe’s R8G8_UNORM. The controller test received profiles without tracked aim and grip. The FEX launcher reported that FEX-Emu was absent, so the i386 game could not start.

## Repeat the last picture when an eye image is late

- A late eye image used to end the frame with no layers, which shows black in the headset. The session now submits the last accepted stereo pair again with the poses it was drawn for, so the runtime can reproject it. If one eye finished and the other is late, each eye keeps the pose of its newest image. The scope, HUD and weapon grid stay on screen during the repeat. A tracking-origin change, a menu or a rejected frame clears the saved pair.
- A late scope or HUD image keeps its previous picture instead of blinking off. A late menu image keeps the panel and its pointer, so a click is no longer dropped.
- `XR_FRAME_DISCARDED` from `xrBeginFrame` refers to the previous frame. The adapter now draws the new frame instead of leaving it empty.

## Show the default HUD to both eyes

- Without `SVENVR_HUD=wrist`, OpenGL, D3D11 and captured Vulkan stereo drew the stock HUD only into the right eye. These modes now use one head-relative panel for both eyes, as native Vulkan does. The OpenGL path prepares transparency on the GPU without reading pixels back.

## Fit large maps in the world atlas

- Seven of the 112 installed maps lost textures and ten lost lightmaps because the atlas was limited to 4096 rows. The atlas now grows up to 16384 rows or the device limit. Textures pack tallest first and lightmaps share rows by height. 111 maps now fit completely. `snd` needs 14925 rows, and its skybox loads separately. The adapter logs any tile that does not fit, and retries with a 4096-row atlas if the device cannot allocate the larger one.

## Avoid slow reads from mapped GPU memory

- Pixel uploads and animated model vertices prefer cached memory, and light data is compared against a CPU copy. Reading write-combined memory is slow on discrete GPUs. Static map vertices use mapped device memory when its heap has room.

## Recover damaged installs

- The installer accepts missing files during repair and uninstall, recovers when the `svenvr` folder was deleted, keeps the embedded client if a download fails, and finishes its file swap before responding to an interrupt. The Linux launcher restores a missing executable bit on `svencoop_linux`. CMake builds default to Release.
- All 74 Linux tests passed, also with the undefined-behavior sanitizer. The simulated Monado checks covered the late-eye, scope, HUD and panel paths in OpenGL and Vulkan. The Windows D3D11 adapter builds without warnings. None of these changes has been tested on a headset.

## Cover Sven's co-op commands in VR

- An audit of the stock 5.26 client and server found keyboard-only features with no VR input: tertiary fire, medic and grenade calls, NPC orders, dropping weapons and ammo, votes, the inventory, unstuck, sprays, the briefing and numbered server menus. The weapon grid now has two command pages, and an open `ShowMenu` menu becomes its first page. It opens while the player is dead, and one-controller mode can open it in front of the player.
- Orders that need a target wait for the next trigger pull and use the weapon hand's aim. Grip and the second face button press `+alt1`, and a gripped forward swing throws the crowbar.
- Spectators keep their own heading. Roaming flight follows the headset instead of the weapon hand. The adapter reads the observer mode from `HUD_TxferPredictionData`.

## Keep stick turns in the engine's view angles

- Stick turns were added on top of Sven's yaw, so a teleporter or spawn point left the player facing the wrong way by the amount they had turned. Turns now change the engine's own yaw. When the server sets a new direction, the view recenters so the headset faces it.

## Share one GPU wait between captured images

- D3D11 and captured Vulkan read each eye, the HUD and the scope back separately and waited for the GPU each time. Each image now copies into a pixel buffer, and the frame waits once at the end. Drivers without pixel buffers keep the direct read.

## Make room for more character models

- Character skins share one texture atlas. Once it was full, new models had no texture for the rest of the map. The atlas now doubles to 4096 rows when needed. When that is full too, it drops skins that have been out of view for 120 frames and repacks the rest between frames.
- All 76 Linux tests passed, also with the undefined-behavior sanitizer, along with the 23 simulated Monado render checks. None of these changes has been tested on a headset or a physical Windows PC.

## Finish the command grid and open it on PICO G3

- A comparison with Sven's own `kb_act.lst` and `commandmenu.txt` found commands the first audit missed. The grid now has votes for classic and survival mode, suicide, third and first person, the media player and eight team messages. Suicide waits for a trigger pull.
- The PICO G3 has no grip or face buttons. Holding Menu and pushing the stick diagonally down opens the grid, and it works with rotation-only tracking.
- A new regression throws the crowbar along a gripped forward swing. It checks the throw direction, that the follow-through, backswing and a sideways swing do not throw, and that `SVENVR_CROWBAR_THROW=0` turns the gesture off.

## Shrink character textures when every model is in view

- Dropping unseen skins did not help when more models were in view than the atlas could hold, so the extra ones stayed untextured. After 120 frames without room, the adapter now halves the largest character textures and repacks, so every model keeps a skin. It repeats this down to 64 pixels if needed. Masks and player color ranges are preserved, and reflective textures keep their size. A map change restores full size.

## Run the Windows installer in a test

- `tests/one-click-installer-windows.sh` runs the release executable under Wine against the stock Windows files. It covers a double click, repair after a Steam verification or a deleted folder, another mod's `SDL2.dll`, and uninstall.
- That test found that deleting the `svenvr` folder left the installer refusing its own `SDL2.dll`. It now recognizes the adapter when the verified stock backup is still there, and repairs the install.
- All 79 Linux tests passed, also with the undefined-behavior sanitizer, along with the 23 simulated Monado render checks, the stock server relay tests and the installers for Windows (Wine), Linux x86-64 and Linux ARM64 (QEMU). None of these changes has been tested on a headset or a physical Windows PC.
