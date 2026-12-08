# Sven Co-op OpenXR

**First milestone** — Put on a headset, open Sven’s floating server browser, join an ordinary 5.26 server, dismiss the welcome dialog with a controller, walk around in stereo and change maps alongside a desktop player. Then join a VR-enabled server and watch a friend wave with either hand.

Build the mod around the **Steam Sven Co-op client**. Keep its engine, game code, Steam connection, prediction and network protocol in charge. A native client adapter supplies OpenXR rendering, controls and avatar animation. An optional server plugin relays poses to participating clients. A desktop player can install just the avatar viewer to see waves.

This is an implementation plan based on read-only inspection. Running the adapter, joining servers and testing headsets are the next engineering steps.

## What the installed game establishes

| Evidence | Finding | Design consequence |
| --- | --- | --- |
| Verified locally and by the Sven team | Steam App 225840, game build 16648734, Sven 5.26, code build 7913. The team licenses and customizes Valve’s GoldSrc engine, commonly called SvEngine. | Target this exact client first. Xash3D lists Sven 5.0+ as unsupported. [Sven engine history](https://wiki.svencoop.com/Change_log/5.0) · [Build table](https://wiki.svencoop.com/Change_logs) · [Xash3D compatibility list](https://github.com/FWGS/xash3d-fwgs/blob/master/Documentation/not-supported-mod-list-and-reasons-why.md) |
| Verified locally | The Linux launcher, hardware renderer, game UI, client and server are i386 ELF binaries. The installation includes AngelScript examples and compiled native modules. I found no matching public engine and client source tree. | Start on Linux x86 with the stock binaries. The public SDK headers provide leads for validating the actual interfaces. [Sven scripting API](https://wiki.svencoop.com/Angelscript) |
| Verified in the existing port | The Lambda1VR-PC package stages Sven 3 maps and assets over SevenKewp on Xash3D. Its validation records simulated Linux controller, menu and mixed-client tests on that stack. | Reuse the behavior, tests and OpenXR design. Modern Sven needs its own client adapter and server tests. [SevenKewp project](https://github.com/wootguy/SevenKewp) · [Team Beef reference](https://github.com/Team-Beef-Studios/Lambda1VR) |
| Verified locally | The machine has 32-bit OpenXR loader and Monado libraries, plus a Monado runtime manifest. | Test a simulated headset first. Prove that the game’s actual GL context and the selected runtime can share swapchains before committing to the render path. |

The inspected game root is `~/FastGames/SteamLibrary/steamapps/common/Sven Co-op`. The installed `svencoop/liblist.gam` declares `secure 1`, `crcclientdll 1`, `vertical_fov 1` and `largemap_aware 1`. Keep the original client on disk and let Sven and each server apply their normal admission rules. Protocol compatibility and acceptance by a particular server both need live evidence.

| Local module | SHA-256 for the first compatibility profile |
| --- | --- |
| `hw.so` | `8cead76a51204a4ba1036c85cc2099b7c3542950d924846a9aa2ccf619df7dfd` |
| `svencoop/cl_dlls/client.so` | `50580344e1c59b3c77e8e4e52ed9f185fcec7da2da936873ec122f12c735a022` |
| `svencoop/dlls/server.so` | `7a980bbd4b03f7380092e45d0a7515085ffb5142e62589d87e2596e90d89d2ca` |

## Prove the client integration first

1. **Load a passive adapter.** Use a separate launch profile and an out-of-tree i386 shared library scoped to the game process. Start by observing the original callbacks and SDL/OpenGL frame boundaries. Test an existing client plugin framework only if it supports these exact Linux binaries. MetaHookSv documents a Windows x86 distribution. SvenBXT reports missing Linux 5.26 debug information. A Windows/WGL adapter can follow the Linux proof. [MetaHookSv](https://github.com/MetaHookSv/MetaHookSv) · [Linux 5.26 issue](https://github.com/ScriptedSnark/SvenBXT/issues/11)
2. **Map the real frame.** The installed client exports `Initialize`, `CL_CreateMove`, `V_CalcRefdef`, `HUD_Redraw`, `HUD_Frame`, `HUD_GetStudioModelInterface`, `HUD_PostRunCmd` and `HUD_OnClientDisconnect`. The renderer imports `SDL_GL_CreateContext` and `SDL_GL_SwapWindow`. Trace one menu, one live world frame, a spectator view and a map load. Verify structure sizes, calling conventions, callback order, thread, viewport, GL context and UI ownership before writing to any engine data.
3. **Prove real stereo before expanding controls.** Test whether Sven honors the SDK’s `ref_params_t.nextView` loop. Preserve native secondary views, including spectator insets and portals. For each main eye, set its runtime pose, asymmetric projection, culling frustum and render target. Verify that Sven’s projection setup and framebuffer clears respect them. If the loop fails, isolate the engine’s render-only world pass with a build-specific adapter. A final-buffer capture alone cannot supply stereo. [Valve view parameters](https://github.com/ValveSoftware/halflife/blob/master/common/ref_params.h)
4. **Gate ordinary-server support early.** Compare stock, passive-adapter and active-VR runs against the same unmodified dedicated server. Record sign-on, resource downloads, Steam authentication, prediction corrections, map transitions and reconnects. Repeat on a regular community server that permits the mod. If the client is refused, record the exact build and reason, then pursue an accepted integration with the operator or Sven team. Mark that combination unsupported until it passes.

### OpenXR frame and menu behavior

Use `XR_KHR_opengl_enable` and validate the runtime’s GL requirements against the live context, starting with GLX. One frame owner handles session events, frame timing, image acquisition, rendering, release and submission. Locate the head, each eye and controller spaces at the same predicted display time. Apply one calibrated tracking-to-Sven transform, including body yaw and recentering. Start at Lambda’s 40 game units per metre. Use the runtime’s eye separation and field of view. [Khronos rendering specification](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/rendering.adoc)

Keep the stock simulation and command cadence. Reuse one simulation snapshot across the two eye passes. Count movement commands, prediction, animation events, sound, haptics, particles and UI updates against the desktop baseline to catch double execution. Restore GL state after each pass. Exercise unequal eye/window dimensions, multisample resolves, color space, mirror output, skipped frames, focus loss, runtime restart and video-mode changes. When the session is unavailable, release held input and offer the original desktop view.

**Floating menus** use Sven’s own GameUI, VGUI and HUD. Render the UI once into an alpha-capable surface and submit a view-space `XrCompositionLayerQuad` visible to both eyes. Start 1.5 m ahead and 2.0 m wide, preserve the surface aspect ratio and expose width, distance and vertical offset. The panel follows the head even before a map loads. Keep gameplay HUD placement independently adjustable. Offer a comfortable screen view for forced-camera scenes.

Transform the active controller’s aim ray into the exact panel pose used for submission. Intersect the front face, reject misses and map the hit through any letterboxing into Sven’s logical cursor coordinates. Route hover, trigger press/release, drag, scroll and Back to the owning UI. Cover the server browser, password entry, options, welcome dialog, scoreboard, votes, chat, console and disconnect errors. Provide controller-accessible text input and a both-stick menu shortcut where a system button is reserved.

The legacy port caught a welcome-dialog bug while the engine still reported gameplay input. Check cursor and modal ownership as well as game state. A UI press stays consumed until a genuine release, including across dialog dismissal and focus loss. A synthetic pointer-up clears the UI drag only. Check that holding the trigger through dismissal produces zero gameplay actions.

## Lambda1VR feature targets

These are acceptance targets. The first column follows the existing PC port and Team Beef controls. The final column identifies behavior that requires server cooperation or a specific proof.

| Feature | On ordinary Sven servers | Extra validation or VR-server capability |
| --- | --- | --- |
| Display and comfort | Six-degree head tracking, stereo, recenter, seated/standing height, resolution scale, MSAA, movement vignette, mirror and screen mode | Check face-scale objects, asymmetric frusta, water, moving platforms, large maps and scripted cameras on hardware. |
| Input | Right/left-handed default, Alt, Alt2 and one-controller schemes. Touch, Index, Vive, Microsoft motion and simple-controller fallback. Grip and aim poses, rebindable actions and per-hand haptics | Verify profile changes, missing actions, sustained effects, simultaneous pulses and cancellation on tracking loss. |
| Movement | Head- or hand-relative walking, run, strafe, snap/smooth turn, room-scale movement with wall pushback, physical/button crouch, jump and quick crouch-jump | Reconcile physical offsets with normal collision and prediction. Test ladders and swimming. Independent hand-directed ladder movement needs matching server logic. |
| Interaction | Use button and reach gestures, item selection, backpack draw/return, flashlight, head/reverse torch, visible hands, use cues, scoreboard and voice controls | Use Sven’s existing target and range rules. Test doors, buttons, revives, carried items, map scripts and inventory resets. |
| First-person presentation | Tracked viewmodels, left-hand mirroring and culling, two-hand stabilization, proximity zoom, recoil options, aim indicator, grip-tap reload and grip modifier | Validate each built-in item family and a scripted custom item. Build model-specific offsets and a generic fallback. Keep predicted effects synchronized with server outcomes. |
| Game interactions | Convert controller intent into ordinary Sven view angles, buttons and movement. The crowbar and wrench use motion to trigger a stock attack. Hand grenades can use the swing direction on release. | Hand-origin interaction, velocity-based grenade launches and controller-dependent special actions need an additional authoritative capability. Test each separately from avatar sharing. |
| Friends’ movements | Ordinary servers display normal Sven animations. | Opted-in viewers receive tracked heads and both hands, with independent arms, wrist rotation and graceful tracking loss. |

Sven’s ordinary command supplies one gameplay view direction. Build movement in the selected head/hand frame, then express it relative to that command’s yaw so looking sideways does not rotate travel. Test with head and controller facing different directions. Keep the visible interaction cue aligned with the server’s result, especially at close range. The Xash `NET_EXT_VR_USERCMD` format and legacy `updatevr` commands belong to the old stack. On ordinary connections send **zero VR extensions, probes or pose packets**. [Valve command reference](https://github.com/ValveSoftware/halflife/blob/master/common/usercmd.h)

## Optional VR server and visible waves

Start with **cosmetic avatar poses**. Run a small native plugin on the Sven dedicated server and a pose relay on the same host. The plugin owns game identity, visibility and lifecycle. The relay owns network I/O. Use bounded local queues so a slow relay cannot stall a game tick. Test a pinned Linux i386 build of the Sven-compatible Metamod project against the dedicated-server package. The installed server exports `GetEntityAPI2` and `GiveFnptrsToDll`. Verify the plugin’s callbacks on the actual server binary. AngelScript can handle a low-rate join command if needed. [Sven server guide](https://wiki.svencoop.com/Running_a_server) · [Metamod for Sven](https://github.com/metamod-svencoop/metamod) · [Sven client commands](https://wiki.svencoop.com/CConCommandSystem)

### Connection and pose format

1. **Discover passively.** Test a versioned server-info key visible through the stock client API. If Sven filters it, use a configured VR-server profile with a verified server identity. Require an exact endpoint match and advertised capability before any automatic negotiation. Unknown, mismatched or unavailable endpoints stay in ordinary mode. [Valve client API reference](https://github.com/ValveSoftware/halflife/blob/master/engine/APIProxy.h)
2. **Bind the two connections.** After game sign-on and opt-in, establish authenticated QUIC to the configured relay on the game host. The relay issues a short-lived single-use challenge. Return it through one plugin command on the existing game connection. The plugin associates the authenticated sender’s slot, connection generation and map epoch with that relay session. Assign a fresh avatar ID. Send roster bindings and resets reliably. Reject attempts to select another player’s identity. [QUIC datagrams](https://www.rfc-editor.org/rfc/rfc9221.html)
3. **Send current poses.** Start at 20 Hz using unordered datagrams. Use self-contained samples so one loss heals on the next update. A proposed v1 record has an 18-byte header and three 14-byte transforms, **60 bytes total**, or 1.2 kB/s per source before transport overhead. Header fields are version and validity flags (one byte each), map epoch and avatar ID (four each), sequence (two), sample time in milliseconds (four) and body yaw (two). Each transform has three signed 16-bit offsets in sixteenths of a game unit and a normalized quaternion packed into four signed 16-bit components. Specify byte order, ranges, wraparound and golden test vectors before coding.
4. **Match the stock player.** Express the HMD and both grip poses relative to the predicted player origin in a yaw-relative frame. Reconstruct against the receiving client’s interpolated Sven player origin using the sample’s yaw. Keep aim and grip distinct. On receipt, validate version, size, sequence, age, reach, movement bounds, quaternion and negotiated rate. The relay assigns accepted identity and time. Forward only to participating recipients for whom the server currently includes that player. Prove visibility via the server’s final entity-inclusion result, then enforce per-recipient bandwidth budgets. [Valve server callbacks](https://github.com/ValveSoftware/halflife/blob/master/engine/eiface.h)
5. **Handle interruptions.** Start with a 75–100 ms interpolation buffer aligned to the stock entity timeline. Interpolate position and use shortest-arc quaternion interpolation. Limit extrapolation to 50 ms. Fade a missing limb toward native animation after 250 ms and clear stale state by 500 ms. Reset immediately on death, respawn, teleport, map change, disconnect, user-slot reuse or an identity mismatch. Rebind after reconnect. A blocked relay port leaves ordinary play available.

The pose relay has presentation authority only. For a later gameplay extension, prove a server-side callback that pairs a validated pose with its exact predicted movement command, including loss and replay. Negotiate that feature separately. Where exact pairing or authoritative validation fails, retain Sven’s ordinary behavior.

### Inverse kinematics on the viewing client

A read-only scan of `svencoop/models/player/<name>/<name>.mdl` found **101 Studio v10 player models and 22 distinct ordered bone-name/parent layouts**. All 101 contain `Bip01 Head` and direct left and right `Arm → Arm1 → Arm2 → Hand` chains. Gordon and Gina have 41 bones each, Barney has 34. Their arm indices differ. Resolve names and parent relationships per model checksum and measure actual limb lengths. [Valve Studio model layout](https://github.com/ValveSoftware/halflife/blob/master/engine/studio.h)

Use `HUD_GetStudioModelInterface` to trace the player draw path. Prove access after animation evaluation and before attachment calculation, lighting and mesh submission. Preserve the engine’s pelvis, legs, gait and scripted state. Blend constrained neck/head motion into the base animation. Use a two-bone solve for each upper arm and forearm, a stable outward elbow direction, limited shoulder adjustment and calibrated grip-to-wrist rotation. Clamp unreachable goals and prevent elbow flips at full extension. Apply the same solved pose to both eyes, update child bones and attachments, then restore per-draw state. [Valve Studio interfaces](https://github.com/ValveSoftware/halflife/blob/master/common/r_studioint.h)

Start with Gordon waving to Barney. Repeat left-handed, while walking and crouching, and with one controller temporarily unavailable. Test a downloaded model with an unfamiliar skeleton. Fall back per limb or to the stock animation when a chain cannot be mapped. A desktop viewer can run this path with OpenXR disabled. Stock clients see the standard model animation.

## Initial implementation backlog

| Order | Deliverable | Exit test |
| --- | --- | --- |
| 1 | Isolated Linux profile, baseline traces, ABI and runtime probe | Stock and passive runs join the same dedicated server, change maps and exit. Unknown builds fail cleanly to the stock launch. |
| 2 | Stereo proof and floating menu | A simulated headset sees two correctly projected world views and a head-following menu. Open options, select a server and dismiss its MOTD without a gameplay input leak. |
| 3 | Playable regular-server slice | Join with a desktop friend on `svencoop1`, move, interact, chat, respawn, reconnect and transition between `hl_c01_a1` and `hl_c01_a2`. Compare command rates and verify zero VR-specific network traffic. |
| 4 | Local avatar proof | Replay recorded or synthetic waving poses on Gordon, Gina and Barney. Two eyes agree. Switching models or losing one hand leaves the other arm stable. |
| 5 | Server plugin, relay and viewer | Two VR players and one stock desktop player share a server. Both VR players can tell which hand the other waved. Repeat with a desktop viewer, late join, slot reuse, relay restart and a map change. |
| 6 | Full interaction parity | Track every matrix row against the reference and collect a pass, explicit compatibility limit or open defect per server mode. Exercise scripted items, survival/revive, spectator mode, ladders, water and cutscenes on `toonrun1`, `hl_c00` and `th_ep1_00` where applicable. |
| 7 | Release qualification | Run on physical Touch and Index hardware with both hands dominant, then qualify Windows separately. A 30-minute mixed session includes at least three map changes and a focus/runtime recovery. Capture stereo and observer video, frame times, network counters and failures. |

For the wave test, inject 5% loss, 100 ms round-trip latency, jitter and packet reordering in a controlled session. Target a visible wave within 200 ms on a LAN, no pose from a previous occupant after slot reuse and no frozen arm after the timeout. Stress a full roster with synthetic poses. Compare server frame time, per-recipient traffic and missed headset frames against the same map and player count without pose sharing. Record the measured limits before choosing release defaults.

## Local references for implementation

Under `~/Documents/lambda1vr`, the inspected checkout heads were `lambda1vr-pc-package@9c330345`, `xash3d-fwgs@8021c545` and `SevenKewp@2bd506a9`. The package’s historical handoff pins are in `SOURCES.md`.

| Reference | Reuse |
| --- | --- |
| `lambda1vr-pc-package/VALIDATION.md` and `tests/README-monado-controls.md` | Simulated controller traces, welcome-dialog regression and evidence boundaries |
| `xash3d-fwgs/ref/gl/gl_openxr.c` and `engine/client/vr/vr_client.c` | Frame ownership, quad geometry, controller profiles, crouch, gestures, turning and input latches |
| `xash3d-fwgs/Documentation/lambda1vr-parity-matrix.md` and `vr-usercmd-sidecar.md` | Feature-by-feature acceptance and the old engine’s command-replay semantics |
| `SevenKewp/cl_dll/vr_client.cpp`, `cl_dll/rendering/view.cpp` and `StudioModelRenderer.cpp` | Tracked presentation, view lifecycle and candidate animation order |
| `Lambda1VR/Projects/Android/jni/src/Lambda1VR/` | Original Team Beef input schemes and behavior when the PC port differs |

Build outside the Steam directory, snapshot any configuration used for live tests and keep the ordinary Steam launch available. Ship the adapter, viewer, optional server components and configuration separately from game files. Use the installed assets and review each source component’s license before incorporating code.
