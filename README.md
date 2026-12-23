# Sven Co-op VR

Experimental OpenXR adapter for the stock Sven Co-op 5.26 client. The Linux launcher starts stereo gameplay by default. Floating menus support tracked aim and grip actions from both controllers, with priority given to the dominant hand.

| Target | Status |
| --- | --- |
| Linux i386 | Built and tested with simulated OpenXR in the real client. The game submitted the panel. Separate stereo eye passes ran in the stock game on a local LAN with simulated OpenXR and the PipeWire audio profile. Hardware controller behavior still needs validation. |
| Windows x86 | The experimental adapter submitted stereo gameplay through OpenXR under GE-Proton and sent controller poses to a LAN server. Native Windows hardware validation is pending. |
| Controllers | Native bindings cover Steam Frame, Index, Quest, Rift, Rift S, WMR, Reverb G2, Vive wands, Vive Cosmos and PICO Neo3, 4, 4 Ultra and G3. Physical validation is pending. |
| Steam Frame standalone | The ARM64 diagnostic submitted stereo, a scope inset, HUD and a floating menu through the device’s native SteamVR OpenXR runtime. Strict foveation failed its density-map format check. Gameplay still requires the i386 compatibility environment. |
| Co-op | The adapter uses Sven’s standard movement commands. The optional server plugin relayed both simulated hand waves on the stock Linux dedicated server. Replaying those messages through the packaged observer preserved joint lengths. Earlier Linux builds also joined a local LAN and applied live poses to player models. Steam authentication for the current build remains unverified in the isolated runner. |

## Install from a release

Install stock Sven Co-op 5.26 from Steam first, then download the installer for
the device you're using. [GitHub releases](https://github.com/ObeseCatLord/Sven-Coop-VR/releases)

| Device | Installer |
| --- | --- |
| Windows x64 | `svenvr-installer-windows-x86_64.exe` |
| Linux x86-64 | `svenvr-installer-linux-x86_64` |
| Steam Frame or Linux ARM64 | `svenvr-installer-linux-arm64` |

Close Sven Co-op and open the installer. On Linux, first enable **Allow executing file as program** in the download’s properties or run `chmod +x svenvr-installer-linux-*`. The installer finds your Steam copy and automatically installs or updates the mod. Open the same installer again to check GitHub for a newer release. It verifies downloads and includes an offline copy.

**Play from Steam** after installation. Windows uses a proxy DLL. On Linux, the installer backs up the verified `svencoop.sh` beside the game and adds a wrapper that starts VR without editing your Steam settings. Steam Frame selects its compatibility mode automatically. On desktop Linux you can use `GAMEEXE=svencoop_linux %command%` to play without VR. If Steam verifies or replaces game files, rerun the installer.

For a specific copy, pass `--game "/path/to/Sven Co-op"`. Use `status` to compare versions, `--offline` to skip GitHub, or `install --dry-run` to check without installing. Run the installer with `uninstall` to restore the original launcher or SDL library. Clear any older manual VR launch options after uninstalling. Back up or remove older manual installations before using this installer. [Installer details](installer/README.md)

ARM64 uses the i386 client in Steam's compatibility environment. The ARM64 installer includes a native OpenXR diagnostic at `svenvr/frame-arm64/svenvr_xr_info`. Standalone gameplay on Steam Frame remains experimental.

## Build and launch the Linux prototype

For a packaged Linux build, extract `svenvr-linux-i386.tar.gz` into your Steam installation of Sven Co-op 5.26. It creates a `svenvr` folder beside `svencoop_linux`. Use the Steam launch option below. To uninstall, clear the launch option and remove the `svenvr` folder. For the optional co-op relay, use the separate `svenvr-pose-server.tar.gz` and its server README.

Use a 32-bit C toolchain and matching OpenXR loader, OpenGL/GLX, SDL2 and X11 development libraries. Use a runtime that can service a 32-bit OpenXR application with OpenGL. With multilib packages installed, set the CMake and pkg-config paths to select your distribution’s 32-bit libraries.

```sh
cmake -S . -B build-linux -G Ninja \
  -DCMAKE_C_FLAGS=-m32 -DCMAKE_SHARED_LINKER_FLAGS=-m32
cmake --build build-linux
```

With Steam and an OpenXR runtime running, launch from a separate local copy of your game installation.

```sh
./scripts/launch-linux.sh "/path/to/Sven Co-op copy" -windowed -w 1280 -h 720
```

The launcher checks the hashes of the game client and renderer before loading the adapter. It tries OpenGL first. If the runtime does not provide a working OpenGL session, the Vulkan-enabled build can try Vulkan. Set `SVENVR_STEREO=0` to keep gameplay on a floating VR panel or `SVENVR_OPENXR=0` to play on a monitor with the adapter loaded.

To launch from Steam, build the i386 payload and copy its `svenvr` directory into the installed Sven Co-op 5.26 directory. Use this Steam launch option. It tries OpenGL first, and the same panel and monitor overrides apply. Clear the launch option to run Sven normally. [Build the Steam Linux payload](#steam-frame-engineering-notes)

```sh
GAMEEXE=svenvr/steam-entry-linux.sh %command%
```

Point either controller at the panel and pull its trigger to click or drag. The weapon hand takes priority when both point at the panel. The clicking hand receives the haptic pulse and owns the drag through release, even at the panel edge. If that hand loses tracking, Sven VR releases the mouse button at the last pointer position. Release the next controller’s trigger before clicking again. The off-hand thumbstick scrolls where you point. Press both thumbsticks together, or use Steam Frame’s left View or right Menu button, to open or close Sven’s menu. Selecting **Resume game** returns to stereo gameplay. The controller mappings still need testing on physical hardware.

Scripted map cameras play on a floating screen using their original framing. The screen fades in at the start. When the map returns the view to a player, the last camera image fades to black and stereo fades back in. Each step takes 0.2 seconds by default. Set `SVENVR_CINEMA_FADE=0` for immediate transitions, or set a duration of up to 2 seconds. The controller menu remains available during the sequence.

To open the VR keyboard, squeeze the off-hand grip and click its stick. In menus, first point and click the text field. In gameplay, the shortcut opens Sven’s chat. Point either controller at a key and pull that controller’s trigger. Use **Done** to close the keyboard or **Enter** to submit. The bottom row gives you arrow keys, Home, End, Delete, and Tab for editing and console navigation. Hold the trigger over an arrow, Backspace, or Delete to repeat it.

Set `SVENVR_KEYBOARD=wayvr` to use a running WayVR installation on Linux. The adapter uses the overlay commands in WayVR 26.12, `wayvrctl window-set-visible kbd 1` to open the keyboard and `wayvrctl window-list --visible` to check it. The grip-and-stick shortcut closes it, and dismissing it in WayVR also clears Sven VR’s keyboard mode. The built-in keyboard opens if WayVR fails to show its overlay. WayVR sends keystrokes to the desktop or app you last interacted with in its overlay. [WayVR keyboard](https://github.com/wayvr-org/wayvr/blob/main/README.md#the-keyboard) [WayVR 26.12 CLI](https://github.com/wayvr-org/wayvr/blob/v26.12.0/wayvrctl/src/main.rs)

Set `SVENVR_KEYBOARD=steamvr` to request SteamVR’s OpenVR keyboard. The Steam Linux and Windows previews include Valve’s 32-bit OpenVR loader. Set `SVENVR_OPENVR_LIBRARY` to use a different compatible loader. SteamVR must be available in the same session. Menu text uses SteamVR’s masked-input mode. Selecting Done passes the text to the same game window once OpenXR focus returns. Closing the SteamVR keyboard without Done, changing the game window, or disconnecting from the server cancels entry. The built-in keyboard opens if SteamVR refuses the request or shuts down while the keyboard is open. [OpenVR keyboard API](https://github.com/ValveSoftware/openvr/blob/master/headers/openvr_capi.h)

Use Sven’s bundled SDL2 library for the built-in keyboard and SteamVR text entry. The Linux launcher uses that library from the game directory. If another launcher substitutes sdl2-compat, the adapter declines synthetic text events to avoid a crash. WayVR sends its own keystrokes. [SDL2 compatibility event conversion](https://github.com/libsdl-org/sdl2-compat/blob/release-2.32.72/src/sdl2_compat.c)

During co-op play, hold the off-hand stick click while unzoomed to view Sven’s scoreboard on the floating panel. Releasing it returns to stereo. The two-stick menu shortcut still takes priority. On Steam Frame’s native profile, hold D-pad Left or X for the scoreboard, including while zoomed. Press D-pad Up or Y to toggle the keyboard. These shortcuts work in either handedness mode.

The menu and scripted-camera screen open at eye height and stay level in the room while you look around. Brief loss of headset position tracking keeps the existing placement. Reopening the menu or running `svenvr_recenter` places it again. A placement change or interruption in OpenXR focus ends an active drag at its last position. Set `SVENVR_PANEL_FOLLOW_HEAD=1` if you prefer the screen to follow your headset. On Linux or Windows, set `SVENVR_PANEL_WIDTH` (default 2 m), `SVENVR_PANEL_DISTANCE` (default 2 m), or `SVENVR_PANEL_OFFSET` (default 0 m) to adjust the panel. Positive offset moves the panel up.

The default controls are right-handed with 30° snap turning and body-relative movement. In two-handed layouts, small stick movements give finer speed control using Lambda1VR’s squared response curve. Full stick deflection reaches full speed in any direction. Set `SVENVR_HANDEDNESS=left` to swap the dominant hand, `SVENVR_TURN=smooth` for smooth turning, or `SVENVR_MOVE_DIRECTION=head` or `hand` to choose the movement reference. Hand-relative walking follows the headset while the movement hand still has a tracked grip but temporarily loses aim. Enter `svenvr_recenter` in the game console to reset the calibrated position and heading.

If the OpenXR runtime closes or the adapter returns to desktop mode, start the runtime and enter `svenvr_restart_openxr` in Sven’s console. This opens a fresh session and recenters tracking while Sven stays connected to the server. If the runtime signals session loss during a controller query, Sven closes the current OpenXR frame without acquiring an image or submitting layers.

Set `SVENVR_TURN_ANGLE` from 0 to 180 to choose the snap angle in degrees. In smooth mode the same setting controls speed, with full stick deflection turning at eight times that value in degrees per second. The smooth default is 120° per second, and small deflections turn more slowly using Lambda1VR’s response curve. Set the angle to 0 to turn physically only.

In experimental stereo mode, physical headset movement is clipped against Sven’s solid geometry. Both eyes use the same correction, preserving their separation. Horizontal wall clearance follows Lambda1VR, and ceilings and floors limit height separately from leaning. Physical leaning moves the camera while the player’s collision hull continues to use ordinary Sven movement. Set `SVENVR_HEAD_COLLISION=0` to disable camera clipping.

Set `SVENVR_LEAN_RADIUS=0.75` to apply Lambda1VR-PC’s three-quarter-metre lean limit. Outside that radius, the head and hands share a shifted tracking origin. The lean limit defaults to off and applies while room-scale walking is disabled. Returning from a menu or loading screen recenters horizontal position while preserving height and heading. Set `SVENVR_LEAN_RESUME_CENTER=0` to retain the previous lean center when gameplay resumes.

Set `SVENVR_EYE_SCALE` between `0.5` and `2.0` to scale the OpenXR eye targets on Linux or Windows. The default `1.0` uses the runtime’s recommendation. The same scale applies to both eyes, within the runtime’s limits, and carries over if foveated rendering falls back to ordinary stereo. The menu, HUD and scope keep their separate target sizes. OpenGL capture still depends on the source window resolution for scene detail. Steam Frame’s preflight reports the chosen eye dimensions.

Sven VR and the Vulkan preflight report the active display refresh rate when the runtime exposes it through OpenXR. Set `SVENVR_REFRESH_RATE=90` to request 90 Hz on a runtime that offers that rate, or leave it unset to use the runtime’s choice. The log reports a rate change when the runtime confirms it. On Steam Frame, set the actual rate in SteamVR’s per-application video settings. [Valve’s Steam Frame settings](https://partner.steamgames.com/doc/steamhardware/steamframe/vrpreferences)

Stereo gameplay shows Sven’s HUD to both eyes on a transparent panel just below the middle of the view. The desktop window shows the world without it. If the runtime has no composition layer to spare, Sven draws the HUD in the right eye instead.

Set `SVENVR_HUD=wrist` in OpenGL or native Vulkan stereo to mount Sven’s lower-left HUD region on the off hand and the lower-right region on the weapon hand. Sven’s standard layout uses these corners for health, suit and ammo. The HUD panels follow the tracked grips and move to the weapon hand while bracing or using one controller. Upper and lower-center HUD elements keep their original head-relative placement. If tracking or the available OpenXR layer count prevents that layout, the HUD returns to a single head-relative panel when a layer is available. The OpenGL path uses the stock HUD drawing when the scope or weapon grid needs the last layer.

Set `SVENVR_MSAA` to `2`, `4`, or `8` for native Vulkan gameplay on Linux or Windows. The setting applies to the stereo scene and picture-in-picture scope. The default is single-sample rendering. When a sample count is unavailable, the renderer tries a lower one and reports the result. The foveated path keeps its runtime density map and resolves directly into the eye swapchain. Steam Frame’s preflight reports the sample counts it can submit.

Set `SVENVR_DEPTH_COMPOSITION=1` to let the OpenXR runtime use the native Vulkan gameplay depth for reprojection when it supports `XR_KHR_composition_layer_depth`. Depth submission requires single-sample eye targets and compatible depth swapchains for both eyes. If the runtime can’t provide those targets, stereo continues with color submission and local depth testing. The simulated Monado test confirmed that the runtime accepted both depth images. Steam Frame reprojection still needs on-device validation. [Khronos OpenXR composition depth](https://raw.githubusercontent.com/KhronosGroup/OpenXR-Docs/main/specification/sources/chapters/extensions/khr/khr_composition_layer_depth.adoc)

Set `SVENVR_FOVEATION_LEVEL` to `1` for low, `2` for medium, or `3` for high on runtimes that support native Vulkan foveation. The default is medium. Set `0` to use ordinary Vulkan stereo. Steam Frame’s preflight uses and reports the selected level. For a level-0 comparison, use `SVENVR_FRAME_MODE=vulkan` to check ordinary stereo and the scope. [Valve’s foveation documentation](https://partner.steamgames.com/doc/steamhardware/steamframe/engines/custom#foveated_rendering)

Set `SVENVR_COMFORT_MASK` to a value from 0 to 1 to narrow the view while moving or using smooth turning. The default is 0. A value of 0.7 produces a strong mask. Both eyes fade together in OpenGL capture and native Vulkan. The floating menu, HUD, and scope stay clear.

Squeeze the off-hand grip to steady your aim when the controllers are 15–50 cm apart. Outside that range, aim follows the dominant controller. If either controller loses aim or grip tracking, release and squeeze again once tracking returns. [Lambda1VR-PC two-handed aim](https://github.com/ObeseCatLord/SevenKewp/blob/2bd506a9ead4a969d3cac34cd7bae07eab39500b/cl_dll/vr_client.cpp#L286-L305)

In experimental stereo mode, the first-person weapon model follows the dominant grip position and the controller aim, including two-handed aiming. The two eyes share the same weapon pose. Set `SVENVR_TRACKED_VIEWMODEL=0` to use the stock head-mounted model. With `SVENVR_HANDEDNESS=left`, Sven mirrors the tracked viewmodel using its stock Studio rendering path. Sven uses its stock firing origin.

In OpenGL and native Vulkan stereo, a free tracked hand uses Gordon’s gloves from the installed game. The whole glove follows the grip pose and keeps its original dimensions. The dominant glove appears while unarmed. The off-hand glove clears during two-handed aim and when the flashlight prop occupies that hand. Set `SVENVR_HAND_MODEL=0` to hide the free hands.

Swing the dominant controller to use the stock crowbar or pipe wrench. The VR gesture sends the usual primary attack using the controller’s aim, and the server applies Sven’s normal reach, cooldown and damage. Slow down between swings. Trigger attacks still work. Losing weapon tracking clears the stored swing. Set `SVENVR_PHYSICAL_MELEE=0` to disable the gesture.

For the stock hand grenade, hold the trigger through the pin-pull animation, swing the dominant hand, and release the trigger. The grenade follows the swing direction and uses Sven’s normal launch speed, spawn point, and fuse. A quick release, a still hand, or an interrupted swing uses ordinary aim. Set `SVENVR_PHYSICAL_GRENADE=0` to use controller aim for every throw. [Lambda1VR-PC hand grenade](https://github.com/ObeseCatLord/SevenKewp/blob/2bd506a9ead4a969d3cac34cd7bae07eab39500b/dlls/weapon/CHandGrenade.cpp#L155-L198)

Servers can opt into experimental hand-origin and velocity-based grenade launches with the SvenVR Metamod module. To try it, set `SVENVR_SERVER_THROWS=1` and select that server for pose sharing. The ordinary directional throw applies until the server confirms support. [Server module setup](server/README.md#experimental-physical-grenades)

Set `SVENVR_VIEWMODEL_GRIP=1` to align supported first-person models by their animated right wrist. This shifts the entire model to the tracked grip and applies the same placement to both eyes. Models with an unfamiliar wrist name or an out-of-range pose use the usual tracked mount. The stock animation continues to move the weapon and animated bones relative to the wrist.

Set `SVENVR_VIEWMODEL_FORWARD_CM`, `SVENVR_VIEWMODEL_SIDE_CM` or `SVENVR_VIEWMODEL_UP_CM` to move the model relative to the grip. Each accepts −30 to 30 cm. Positive side moves toward the dominant side. These three adjustments affect only the model, so they leave the shot and your co-op wrist pose aligned to tracking.

Set `SVENVR_WEAPON_PITCH` from −45° to 45° to tilt the gun aim, scope, and model together. Positive pitches down. The default is 0°. `SVENVR_CROWBAR_PITCH` can override that value for the crowbar. Hand grenades, tripmines, satchels, and snarks keep their tracked pitch.

Headset camera recoil defaults to off, as in Lambda1VR. Set `SVENVR_WEAPON_RECOIL=1` to see Sven’s weapon recoil in both eyes. The setting affects the headset view. Tracked weapon aim, the scope, and Sven’s firing logic continue to use their usual inputs.

Controller haptics follow Lambda1VR’s firing patterns for supported pistols, shotguns, SMGs, rifles, the M249, and the Gauss gun. A braced automatic weapon or shotgun also pulses the support hand. The Gauss gun vibrates the dominant hand while its charge events arrive and plays a separate pulse on discharge. Damage with a known source pulses the hand nearest the hit direction, with both hands used for close, front, or rear hits. Near radiation, the dominant hand pulses faster and more strongly as Sven’s Geiger reading rises. Sven’s own gameplay events drive the pulses in single-player and co-op. A stronger pulse takes priority on the same hand. Gameplay pulses stop when you open a panel, and a controller losing tracking stops only that hand’s pulse. Set `SVENVR_GAMEPLAY_HAPTICS=0` to disable gameplay pulses while keeping controller feedback for menu clicks and the backpack.

In stereo mode, use a weapon’s normal zoom control to open a **picture-in-picture scope**. The circular lens shows a separate render while the surrounding view stays at normal magnification. Its crosshair follows the controller or two-handed aim at about the distance of the dominant hand. Its apparent size stays steady as the hand moves. Set `SVENVR_SCOPE_FOLLOW_AIM=0` for a centered headset-relative inset. The inset also centers if grip position is unavailable. Its camera starts at Sven’s predicted player eye position, so leaning your headset does not shift the reticle’s line of sight. The scope camera accounts for the inset’s size so Sven’s weapon zoom magnifies the target inside it. The native Vulkan renderer draws the inset directly and retains foveation on runtimes that support it. The OpenGL capture path can supply the scope when native rendering is unavailable. Both paths require an OpenXR runtime that supports two simultaneous composition layers. Each zoom starts with Lambda1VR-style aim stabilization. Click the off-hand stick while zoomed to toggle it. The scope camera and the shot command share the filtered aim, and snap turning stays immediate. Set `SVENVR_SCOPE_STABILIZE=0` to start zooms without stabilization.

With the stock crossbow or sniper rifle, brace the weapon with both hands and bring the dominant grip within 28 cm of the headset to request zoom. If a conflicting input delays the request, keep the weapon braced and close. Move it past 33 cm or release the support grip to leave a gesture-activated zoom. The inset follows Sven’s actual zoom state, and manual secondary fire takes priority. Set `SVENVR_SCOPE_PROXIMITY=0` to disable the gesture. Live weapon gameplay still needs verification.

If the compositor rejects a frame containing the scope and other overlays, the next frame reserves the overlay slot for the scope. If the scope fails on its own, stereo gameplay continues without the inset for that OpenXR session. The desktop game keeps its stock weapon FOV in that case.

If the weapon controller loses aim tracking while zoomed, the inset centers and follows Sven’s normal aim. The surrounding view stays at normal magnification. The inset follows the controller again when aim tracking returns. Release the off-hand stick click after unzooming before holding it to open the scoreboard. An interruption in either hand’s aim or grip tracking also keeps gesture-activated zoom open. Once tracking is back, move the weapon past the release distance or release the support grip to unzoom.

When you switch weapons, the old lens closes while Sven restores its normal field of view. A fresh zoom opens the lens for the new weapon.

Set `SVENVR_SCOPE_MOUNT="4 2 3 4"` to mount the circular inset on the tracked weapon model. The four values are forward, right, up, and lens diameter in GoldSrc units. This example is a starting point for tuning a viewmodel. The mount mirrors its lateral offset for left-handed play and uses the lens’s size and distance to calculate its zoom. Without a tracked weapon model, the inset uses your usual aim-following or centered layout.

The Linux monitor keeps the wide gameplay view during OpenGL lens capture.

Set `SVENVR_SCOPE_MOUNT=stock` to position the inset on the animated eyepiece of Sven Co-op 5.26’s stock crossbow or M40A1 viewmodel. An unrecognized weapon model uses the usual scope placement. Custom models can use the four-value mount setting.

Set `SVENVR_AIM_SIGHT=beam` for a red laser beam or `SVENVR_AIM_SIGHT=dot` for a dot. Both follow one- or two-handed aim from Sven’s predicted firing origin. The beam stops at the first obstruction and uses scene depth. Each eye checks whether it can see the dot. The scope crosshair takes over while zoomed, and the RPG keeps its own guidance sight. The sight defaults to off. Double-click the off-hand stick while unzoomed to cycle through beam, dot, and off. Holding that stick click still opens the scoreboard. The same cycle is available through `svenvr_cycle_aim_sight` in the game console.

While the inset is open, push the movement stick up or down to adjust the lens between 0.8× and 2× relative to the stock magnification. Return the stick to center between steps and before walking after you unzoom. Physical movement, turning, and keyboard movement remain available. Switching weapons closes the old inset even if Sven is still reporting its zoom level. The next weapon zoom starts at stock magnification. This adjustment affects the view through the lens. Sven’s zoom state still controls the weapon.

Push the dominant stick up for the previous weapon or down for the next weapon. In the default and Alt2 layouts, hold the selector stick nearly straight up or down for 150 ms to start cycling, as in Lambda1VR-PC. Return to center between steps. Follow-up steps are immediate for four seconds. Set `SVENVR_WEAPON_STICK_HOLD_MS=0` for immediate selection or give a duration in milliseconds up to 1000. Set `SVENVR_WEAPON_STICK_UP_NEXT=1` in Default or Alt2 to make up select the next weapon and down select the previous one. With fast switch disabled, pull the trigger after cycling to confirm the highlighted weapon. Release and pull again to fire. This also applies to the one-controller layout. [Lambda1VR-PC stick selection](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/engine/client/vr/vr_client.c#L1252-L1309)

Reach behind your head with the dominant controller and squeeze the grip to draw your crowbar if you have one. A short pulse marks the reach zone. Keep holding the grip, bring the weapon forward, and swing it. Release the grip to return to your previous weapon. Set `SVENVR_BACKPACK_WEAPON` to an owned stock or custom weapon’s classname, such as `weapon_pipewrench` or `weapon_shotgun`. The adapter uses the same inventory as Sven’s weapon selector. Set `SVENVR_BACKPACK_WEAPON=off` to disable the gesture. The Alt2 layout uses a narrower reach zone to leave more room for dominant-hand flashlight controls.

While unzoomed, hold the off-hand grip and press that hand’s first face button to open the weapon grid. Use its second face button in the Alt layout. Point your weapon hand at an owned weapon and release the face button while still holding the grip to equip it. Release the grip first to cancel. Move the weapon-hand stick up or down to change pages when you carry more than twelve weapons. The grid uses Sven’s standard weapon selection commands for ordinary servers. Set `SVENVR_WEAPON_GRID=0` to disable it. The pages after your weapons hold [Sven’s co-op commands](#co-op-commands). [Lambda1VR-PC weapon grid](https://github.com/ObeseCatLord/xash3d-fwgs/blob/baf05f36d2221ee564ad47d17be3c9bb41483db8/ref/gl/gl_openxr.c)

### Co-op commands

Keep the weapon grid open and move the weapon-hand stick down past your weapons to reach three pages of Sven commands. They cover Sven’s stock key bindings and the commands, votes, team messages, camera and media player of its command menu.

| Page | Commands |
|---|---|
| 1 | Call medic, grenade warning, tertiary fire, last weapon, drop weapon, drop ammo, drop second ammo, NPC return, NPC find cover, NPC move there, NPC attack, vote menu |
| 2 | Inventory, unstuck, spray logo, map briefing, server info, vote yes, vote no, classic mode vote, survival mode vote, suicide, third person, first person |
| 3 | Team messages: need backup, follow me, stay together, enemy spotted, affirmative, negative, low on health, low on ammo. Media player, next song, previous song, stop song |

Most commands run when you release the button. **Tertiary fire**, **NPC move there**, **NPC attack** and **Spray logo** need a target. After you choose one, an aim beam appears. Point at the target and pull the trigger. That pull does not fire your weapon. **Suicide** waits for a trigger pull too, so choosing it by accident does nothing. The order is cancelled after 10 seconds or when you open the grid again. While the grid is open, commands such as **Drop weapon** use the direction you are looking.

When a map or server shows a numbered text menu, its choices become the first page of the grid. The grid opens while you are dead, so you can still call a medic.

With one controller, hold the grip and the first face button for 0.4 seconds. The grid opens in front of you and stays there while you hold the grip. Point at a tile and pull the trigger to choose it, or release the grip to cancel. A shorter press keeps its usual jump and crouch swap. On a PICO G3, center the stick while holding Menu, then push it diagonally down to either side. The grid stays open while you hold Menu.

In the default layout, hold the dominant grip and press that hand’s second face button for Sven’s tertiary attack, the stock `+alt1`. With the crowbar, hold the dominant grip and swing forward to throw it along the swing. Set `SVENVR_CROWBAR_THROW=0` to turn off the throwing gesture.

While spectating, stick turns and your headset set the view, and roaming flight follows the direction you look. A server that turns your view, for example through a teleporter, points the headset view the same way even if you have turned in your room.

Tap the dominant grip and release within 200 ms to reload. Hold it for 200 ms before pulling the trigger to use secondary fire. Each trigger pull keeps its fire mode until released. Set `SVENVR_RELOAD_TIMEOUT_MS` to change that shared threshold from 0 to 1,000 ms. At 0, grip shifts the trigger immediately and the grip-tap reload is disabled. The dominant bumper and second face button also give direct reload and secondary fire where available. In the default layout, the second face button gives tertiary fire while that grip is held.

Click the dominant stick to Use. Set `SVENVR_GESTURE_USE=1` to also Use by reaching either controller more than 35 cm horizontally from the headset. Retract the controller to release. `SVENVR_GESTURE_USE_DISTANCE` sets the reach in metres. Bracing with both hands suspends reach gestures. After bracing or losing tracking, retract the interrupted hand and reach again. Sven applies its usual interaction targeting and range.

Set `SVENVR_USE_CUE=1` on the client and enable pose sharing on a server running the updated SvenVR pose plugin. Aim at a nearby usable surface while unzoomed to see a small cyan marker. The server checks the first visible surface within 64 game units and sends the cue only to you. Use still follows Sven’s existing targeting and controls. [Sven’s entity capability API](https://sven-coop.github.io/CBaseEntity)

Press and release the off-hand second face button to toggle Sven’s flashlight. For push-to-talk, squeeze the off-hand grip first and hold that same button. Release either control to stop transmitting. Losing the voice control or its tracking also stops transmission. Voice chat uses Sven’s microphone settings and server rules. The default right-handed bindings use left Y on Touch, left B on Index, and left D-pad Right on Steam Frame. Set `SVENVR_FLASHLIGHT_REQUIRES_HEAD=1` to require the flashlight hand to be within 25 cm of the side of your headset when you toggle it. Push-to-talk works from the usual position. The game and server apply their usual flashlight rules. [Sven flashlight command](https://wiki.svencoop.com/Console/Commands/Impulse)

Linux OpenGL moves Sven’s existing wall and model lights with the controller. Native Vulkan projects a cone onto map surfaces. Both paths use Sven’s collision trace to limit the beam’s reach and follow two-handed aim while you brace a weapon. With two controllers, Sven’s stock flashlight model follows the free hand and the beam starts at its lens. Bracing a weapon hides the model. Set `SVENVR_FLASHLIGHT_MODEL=0` for the light alone, `SVENVR_HEAD_FLASHLIGHT=1` to aim with your headset, or `SVENVR_REVERSE_FLASHLIGHT=1` to point the flashlight and light backward.

For seated or standing play, run `svenvr_recenter` in your normal posture. Set `SVENVR_HEIGHT_ADJUST` from `-1` to `1` to lower or raise both eyes by that many metres. The default is `0`. Sven’s geometry limits the adjustment when head collision is enabled. Physical crouch measures from your first tracked posture after recentering. Brief position-tracking losses keep that calibration, and Sven uses its usual player height for movement and firing.

Set `SVENVR_PHYSICAL_CROUCH=1` on Linux or Windows to crouch by lowering your headset. Recenter in your normal playing posture first. Set `SVENVR_CROUCH_THRESHOLD` from `0.15` to `0.70` metres to choose how far you need to lower your head. The default is 32 cm. Rising 9 cm above the trigger height releases the crouch. The camera compensates while the stock player finishes standing, for up to 250 ms. Under a low ceiling, the view then follows the stock crouched height. Button crouch remains available.

Set `SVENVR_CROUCH_HEIGHT_RATIO=0.85` with physical crouch enabled to use Lambda1VR’s percentage controls. The ratio uses a 1.7 m reference height at your recentered posture, so `0.85` crouches after a drop of about 25.5 cm and releases after rising about 3.4 cm. Values greater than 0 and below 0.98 override the metre threshold. [Lambda1VR-PC crouch calibration](https://github.com/ObeseCatLord/xash3d-fwgs/blob/5ffb9ccd9228d5f10c44dae0f808c3793abc67f5/engine/client/vr/vr_client.c#L359-L383)

Set `SVENVR_ROOM_SCALE=1` to walk the player body by walking in your tracked space. Physical horizontal motion uses Sven’s ordinary movement commands, so the server applies its usual movement limits and collision. `SVENVR_POSITIONAL_FACTOR` scales this motion from 0.25 to 2, with a default of 1. Room-scale walking pauses while swimming and while the menu is open. Physical crouching and stick movement remain available. The default keeps Sven’s existing lean and peek behavior.

When VR input adds movement, the client caps the combined keyboard, thumbstick, and room-scale command at Sven’s current player speed limit. This keeps the requested direction when a map or server lowers that limit.

Press jump twice within 300 ms and hold the second press to crouch mid-jump, as in Lambda1VR. Set `SVENVR_QUICK_CROUCH_JUMP=0` to make every press a normal jump. Set `SVENVR_SWAP_JUMP_DUCK=1` to exchange the jump and crouch inputs in Default, Alt, and Alt2, with either dominant hand.

In the two-controller layouts, jump, crouch, and the off-hand Use bindings work while either aim or grip is still tracked. If the jump action becomes unavailable, release it before starting a new double press.

The movement stick also sets Sven’s directional buttons for ladders and scripted controls such as vehicles. On stock servers, aim toward the ladder with the weapon controller and push forward to climb. With an updated SvenVR server module, try `SVENVR_LADDER_AIM=head` or `SVENVR_LADDER_AIM=hand` to steer the climb with your headset or off-hand pitch while aiming with the weapon controller. Both use the heading from your movement settings. One-handed mode uses headset pitch. If the selected tracker loses its steering pose, Sven resumes ordinary ladder controls. [Experimental server setup](server/README.md#experimental-ladder-steering)

While swimming, push forward and look up or down to swim along that slope, as in Lambda1VR. Your weapon still follows the controller. Jump and button crouch override look steering to ascend or descend. Keyboard swimming keeps the direction and depth that Sven calculated before the weapon angle is applied. Swim speed can vary with weapon angle when Sven caps the combined movement inputs. Set `SVENVR_SWIM_LOOK=0` to restore water steering from the weapon’s pitch.

### Controller profiles

The adapter binds each hand’s OpenXR aim and grip pose separately. Aim controls
the pointer and weapon direction. Grip supplies the held model position and
networked wrist pose. The adapter drops the wrist pose when the runtime loses
positional tracking. Haptics are sent to the active hand.

| Controller | Input layout |
| --- | --- |
| Steam Frame | Left D-pad Down and Right or right A and B for the two face actions. Left D-pad Up or right Y for the keyboard, and left D-pad Left or right X for the scoreboard. View or Menu opens the menu. Both hands have analog grips and shoulder bumpers. |
| Valve Index | A and B on both hands, analog grips and both stick clicks for the menu |
| Quest and Rift family | Left X and Y, right A and B, analog grips and left Menu. Includes Touch, Touch Plus and Touch Pro profiles where the runtime supports them. |
| Original Windows Mixed Reality | Thumbsticks for movement and turning. Use the separate trackpad’s center or top for the first button, bottom for the second, and sides for a bumper. |
| HP Reverb G2 | Left X and Y, right A and B, analog grips and either menu button when exposed |
| Vive wands | Touch the pads for movement and turning. Click center for a stick click, top for the first button, bottom for the second, or either side for a bumper. One-controller mode gives the pad sides dedicated shortcuts. |
| Vive Cosmos | Left X and Y, right A and B, grip clicks, shoulder buttons and left Menu |
| PICO Neo3, 4 and 4 Ultra | Left X and Y, right A and B, analog grips and thumbsticks. Use Menu or both stick clicks where the runtime reserves Menu. The 4 Ultra supports both PICO's vendor-specific profile and the standardized OpenXR profile. |
| PICO G3 | Use the one-controller layout for the stick, trigger, and Menu. The OpenXR profile has no squeeze, face buttons, or haptic output. Position-dependent actions require tracked positions from the runtime. |

Runtime-reserved buttons can remain unavailable. If the runtime rejects a
profile's suggested paths, the adapter keeps the paths the runtime accepts
and logs the number retained. Click both sticks to open the menu on controllers
with clickable sticks. The Khronos Generic
Controller profile provides both tracked poses, full stick movement, two face
actions per hand, and haptics when the runtime advertises it. SteamVR can use
it to remap Steam Frame controls when native bindings are unavailable. The
Khronos Simple Controller profile supplies tracked
pointing and Select for clicking or firing. It has no movement axes. Both
head-relative and room-anchored menu pointers require tracked controller
orientation. A controller with a valid inferred position can still point
while its orientation is tracked. Set
`SVENVR_TRACE=1` to see the profile OpenXR selected for each hand. After a
controller disconnects, loses both its aim and grip poses, or an action becomes inactive, release the affected held
buttons, trigger, or grip before using them again. The same release is required
if OpenXR switches a trigger or grip between its analog value and click binding. A source switch cancels any pending grip-tap action, including reload.
Losing the flashlight button
clears its pending toggle and stops push-to-talk if it was active. Center a
held thumbstick or lift your thumb from a trackpad before its movement and
turning resume. If a WMR trackpad loses its position while clicked, the
thumbstick keeps working and the pad needs a fresh click. A Vive wand also
cancels a pending pad shortcut if its position becomes unavailable during
the click. If the runtime loses the wand’s touch input while still reporting a
pad position, that hand’s pad movement pauses. Lift your thumb or center it once
touch input returns. The other hand can continue tracking and accepting input.
[OpenXR interaction profiles](https://registry.khronos.org/OpenXR/specs/1.1/html/xrspec.html#well-known-paths)
· [Valve’s Steam Frame binding paths](https://partner.steamgames.com/doc/steamhardware/steamframe/input)

On PipeWire systems where FMOD crashes while enumerating audio devices, install the 32-bit PipeWire ALSA module and launch with `SVENVR_AUDIO=pipewire`. This selects the PipeWire PCM for Sven and keeps normal audio mixing.

While OpenXR is pacing frames, the adapter asks SDL to disable desktop mirror vsync. It restores the previous interval when desktop play resumes. Set `SVENVR_TRACE=1` for renderer diagnostics, including average mirror swap and XR frame start times every 180 frames. If the game does not complete both eye passes, the adapter uses the panel.

### Alternate layouts

Set `SVENVR_CONTROLS=alt` or `SVENVR_CONTROLS=alt2` on Linux or Windows.
Both layouts work with either dominant hand and keep grip-tap reload and
grip-modified secondary fire. The off-hand trigger slows movement.

| Layout | What changes |
| --- | --- |
| Alt | Jump and crouch use the weapon hand’s second and first face buttons. The off hand’s first face button controls flashlight and voice. Hold the off hand’s second face button to open the stock weapon chooser, then move the weapon-hand stick left or right to cycle. Release to confirm when fast switch is disabled. Turning stays paused until the stick centers. |
| Alt2 | The weapon-hand stick moves. The off-hand stick turns and cycles weapons. The off hand’s second and first face buttons jump and crouch. The weapon hand’s first face button controls flashlight and voice, and its second opens the scoreboard. |

### One-controller mode

Set `SVENVR_CONTROLS=one-hand` on Linux or Windows. Use `SVENVR_HANDEDNESS=left`
for the left controller. The thumbstick moves relative to your head by default,
and you turn physically. `SVENVR_MOVE_DIRECTION` can still select head, hand or
body-relative movement. Movement uses Lambda1VR-PC’s four-sample stick filter
for finer low-speed control. The thumbstick also scrolls when a menu is open.

| Weapon-hand input | Action |
| --- | --- |
| Trigger or second face button | Primary or secondary fire, respectively |
| Tap grip | Reload |
| Click stick | Jump, then crouch if held for 250 ms |
| Tap and release the first face button | Toggle crouch |
| Hold grip for 200 ms and move stick up or down | Cycle weapons |
| Hold grip for 200 ms and move the thumbstick right or hold it left | Toggle flashlight or hold for push-to-talk, respectively |
| Hold grip and click stick | Use |
| Hold grip and press first or second face button | Swap the jump and crouch order, or toggle faster movement, respectively |
| Hold grip and the first face button for 0.4 seconds | Open the weapon and command grid |
| Grip and both face buttons | Toggle menu |
| Grip, first face button and stick click, or grip and Menu | Toggle keyboard |
| Grip, second face button and stick click, or grip and left pad click on a Vive wand | Hold for scoreboard |
| Bumper, or grip and bumper | Toggle flashlight, or hold for push-to-talk, on controllers with a bumper and a separate movement stick |

If a second controller is connected, click its stick to cycle the aim sight
or press its second face button to toggle the flashlight. The shortcuts only
respond to fresh presses during gameplay.

With one Vive wand, hold grip and tap the right side of the pad to toggle the menu. Hold that click for 550 ms to toggle the keyboard. Grip plus left pad shows the scoreboard. Without grip, left pad is push-to-talk and right pad toggles the flashlight.

With a PICO G3, tap Menu to open or close the game menu. Hold Menu for 550 ms
with the stick and trigger idle to toggle the keyboard. While holding Menu,
move the stick up or down to cycle weapons, move it right for the flashlight,
or hold it left to reload. Center the stick while holding Menu, then hold it
diagonally up-left for push-to-talk or up-right for the scoreboard. Hold it
diagonally down for the weapon and command grid. Hold Menu
and click the stick to Use, or press the trigger again for secondary fire,
including weapon zoom. Without Menu, the trigger fires and the stick moves,
jumps, or crouches.

The two-hand mode remains the default. In one-controller mode, after cycling
weapons, release the grip or Menu and return the stick to center to resume
movement.
Center the thumbstick after holding grip to arm the flashlight and voice
gestures. Release grip or return the stick toward center to stop transmitting.

## Optional multiplayer pose server

See the [server setup](server/README.md) for the built-in AngelScript plugin, sender configuration, and viewer opt-in.

## Isolated development tests

Run automated graphics and game tests on a Linux host inside the software-only test sandbox. The runner hides the host GPU devices and display sockets, starts a private Xvfb display with `--x11`, and uses private loopback networking. The source tree is read-only inside the sandbox. `SVENVR_TEST_OUTPUT` points to a writable directory under `.lab` for logs and fixtures. The runner removes that directory after the command exits. Pass `--keep-output` to retain a specific run for inspection.

```sh
./scripts/run-isolated-test.sh --x11 -- glxinfo -B
```

This requires Bubblewrap, Xvfb, xauth, and Mesa software GL. Vulkan is disabled by default. To test software Vulkan, set `SVENVR_LAVAPIPE_ICD` to an installed Lavapipe manifest. This uses Python 3 to check that the manifest names `libvulkan_lvp.so` before starting the test. A sandbox or software runtime failure ends the test. Ordinary CTest runs use CPU code and mocked graphics calls.

### Regular Linux validation

Build the Linux targets with Vulkan and `glslangValidator` available, then run the Linux suite with the in-process i386 Monado runtime and its simulated and remote drivers enabled. Use a colon-separated list of absolute library directories, or pass an empty third argument when the loader can find every dependency. The suite uses a private display, CPU rendering, and private loopback networking. The runner removes its staged game trees and logs after each check.

```sh
SVENVR_LAVAPIPE_ICD=/path/to/lvp_icd.json ./tests/run-linux-validation.sh \
  "/path/to/Sven Co-op" /path/to/monado32/openxr_monado-dev.json \
  /path/to/32-bit-libraries "$HOME/.steam/sdk32"
```

The suite runs Linux CTests, checks both graphics paths, exercises floating panels and the scope on the installed `svencoop1` map, and verifies that either simulated hand can wave through the stock dedicated server relay and UDP observer without stretching any installed player or held model. It also checks reconnects, same-map restarts, the transition to `svencoop2`, a crowded relay with players waving different hands, and stock ladder movement. The swimming check passes commands generated by the Linux adapter with mocked headset and controller poses to a bot in the stock server's `svencoop2` water.

Append the absolute paths to the i386 `metamod.so` library and its source tree to check the engine's outgoing `TextMsg` bytes for both simulated waves and two viewers in the 32-player fixture. With these arguments, the suite also tests physical grenade launches and replays a client-generated ladder command on the stock Linux server. The client and server checks verify that the climb heading changes independently of weapon aim.

To validate a build from `scripts/build-steam-linux.sh`, set `SVENVR_LINUX_PACKAGE_DIR` to the absolute output directory containing both archives and `SHA256SUMS`. The suite verifies the checksums and uses the archived client for the installed launcher and ordinary-server join checks. For the wave, restart, map-change, and crowd checks, the stock server runs the archived relay and the UDP observer loads the archived client adapter for pose decoding and Studio IK. Test executables and renderer probes come from `build-linux`. CTests that link to the adapter use the archived library.

The ordinary Linux server and the simulated-wave relay both answer a stock LAN ping and Steam sign-on challenge over UDP. The ordinary-server test then launches the two real clients. Exit status 77 means both clients stopped at Steam initialization after the server checks passed. Exit status 1 indicates a failed check.

To run CTest through the sandbox, copy its test manifest into the writable scratch directory. The built test binaries are executed from the read-only build directory.

```sh
./scripts/run-isolated-test.sh -- bash -ceu '
  cp "$SVENVR_TEST_ROOT/build-linux/CTestTestfile.cmake" .
  ctest --output-on-failure
'
```

The CTest suite includes a UDP loopback wave with packet loss and reordering. It checks that the observer's Studio mesh receives the pose, both arm segments retain their lengths, and stock animation returns after poses time out. The client tests also verify that a remote player’s head blends back into the tracked pose after a packet gap.

To check ordinary-server sign-on, run the stock and modded Linux clients against the same unmodified LAN dedicated server in private X11. The test requires the server to log both players entering the map and the modded client to submit stereo frames through simulated Monado. Exit status 77 means that both clients stopped at Steam initialization before joining. Steamworks checks for a running Steam process. The runner's private PID namespace hides the desktop Steam process even if its PID file is available. Sven’s dedicated server can still run LAN fixtures in the sandbox. [Steamworks initialization](https://partner.steamgames.com/doc/api/steam_api) · [Sven LAN servers](https://wiki.svencoop.com/Running_a_server/Starting_a_server)

```sh
SVENVR_LAVAPIPE_ICD=/path/to/lvp_icd.json ./scripts/run-isolated-test.sh --x11 -- \
  bash "$PWD/tests/run-stock-client.sh" "/path/to/Sven Co-op" \
  /path/to/monado32/openxr_monado-dev.json /path/to/32-bit-libraries "$HOME/.steam/sdk32"
```

Use the dedicated-server test to exercise the AngelScript scheduler and relay in the stock Linux Sven 5.26 server. It queues a wave for a synthetic sender, checks both current and legacy viewers, and records the current viewer’s messages. The test replays the full-wrist messages over UDP loopback through the client’s Studio IK path. It verifies wrist rotation, fixed arm and held-model lengths, recovery under simulated delay, jitter, loss and reordering, and rejection of a delayed pose after death. It also checks the relay’s bandwidth and update interval with 31 senders. Build the Linux tests first. Supply an optional colon-separated list of absolute library directories if your server or observer needs extra 32-bit libraries. Pass `--keep-output` if you need the server log or the temporary game tree after the run.

```sh
./scripts/run-isolated-test.sh -- bash "$PWD/tests/run-stock-relay.sh" "/path/to/Sven Co-op"
```

The relay test stages symlinks to your Steam installation in its temporary directory. To test the Windows server with shared game assets from a Linux Steam install, add the Windows binary depot with `--windows-depot`. Wine uses a fresh prefix in that same temporary directory.

```sh
./scripts/run-isolated-test.sh --x11 -- bash "$PWD/tests/run-stock-relay.sh" \
  --windows-depot "/path/to/depot_225842" --full-roster "/path/to/Sven Co-op"
```

Run the stock ladder fixture with `--ladder`. It uses a dedicated server and a bot on `svencoop2` to check that forward and up movement values alone leave an attached player stationary, and that the forward button climbs according to the command’s yaw and pitch.

```sh
./scripts/run-isolated-test.sh -- bash "$PWD/tests/run-stock-relay.sh" --ladder "/path/to/Sven Co-op"
```

For a live OpenXR controller smoke test, build the in-process 32-bit Monado runtime with `XRT_BUILD_DRIVER_REMOTE=ON` and `XRT_MODULE_AUX_VIVE=ON`. Use a runtime that supports the `mndrmt3` protocol. This fixture reuses Lambda1VR-PC’s Monado input sender to drive both Index hand poses, trigger, grip and stick inside the isolated runner. [Lambda1VR-PC controller fixture](https://github.com/ObeseCatLord/Lambda1VR-PC/blob/faeefc5067e0ec48d54036064445ad6a555f237b/tests/monado-remote-input.py)

```sh
SVENVR_LAVAPIPE_ICD=/path/to/lvp_icd.json ./scripts/run-isolated-test.sh --x11 -- \
  bash "$PWD/tests/run-monado-controls.sh" /path/to/monado32/openxr_monado-dev.json \
  /path/to/32-bit-libraries
```

For a build with the native Vulkan renderer, set `SVENVR_PROBE_CROUCH_TEST=1` inside the isolated command to add tracked head movements and verify the configurable crouch threshold and release.

To drive the avatar from the same simulated controller, capture a low–high–low right-hand wave through the production pose sender and submit its commands to the stock dedicated server. The test supplies the client's engine callbacks, verifies that an ordinary connection sends no pose commands, then opts into the test relay and supplies its capability reply. The server fixture uses bots and records the production relay's compact messages. The observer replays those messages over UDP into the Studio renderer using the installed Gordon and Egon models. It checks that the right wrist rises and returns, the left stays in place during the wave, and the arm and attachment lengths stay fixed. It moves the tracked right controller just outside the relay’s reach and checks that its arm fades toward stock animation and blends back when the hand returns. The probe also simulates losing the headset’s position reference while both controllers remain tracked. The observer keeps the tracked head rotation and returns both arms and the held weapon to their stock animation until positional tracking resumes. The sender then stops sharing and the observer checks that the server's reliable reset restores stock animation and rejects a late copy of the last pose. Supply an optional final library path if the dedicated server needs extra 32-bit libraries.

```sh
SVENVR_LAVAPIPE_ICD=/path/to/lvp_icd.json ./scripts/run-isolated-test.sh --x11 -- bash -ceu '
  SVENVR_PROBE_POSE_WAVE="$PWD/wave.txt" bash "$SVENVR_TEST_ROOT/tests/run-monado-controls.sh" "$1" "$2"
  shift 2
  bash "$SVENVR_TEST_ROOT/tests/run-stock-relay.sh" --full-roster --monado-wave "$PWD/wave.txt" "$@"
' -- /path/to/monado32/openxr_monado-dev.json /path/to/32-bit-libraries "/path/to/Sven Co-op"
```

`--full-roster` replays the same Monado capture against every installed base-game player rig and held model. Omit it for the Gordon and Egon smoke test. Run `export SVENVR_TEST_WAVE_HAND=left` before both commands inside the isolated shell to verify a left-hand wave. The default is a right-hand wave.

Set `SVENVR_PROBE_POSE_OPT_OUT=1` alongside `SVENVR_PROBE_POSE_WAVE` to capture the explicit opt-out command with the reliable engine callback stand-in. The regular Linux suite uses this path for the left hand and uses the temporary tracking pause and retry for the right hand. Both stops go through the stock relay parser and must restore stock animation on the UDP observer.

Run the desktop comfort-mask pixel check under the private software display.

```sh
./scripts/run-isolated-test.sh --x11 -- "$PWD/build-linux/eye_mask_gl_probe"
```

## Build and run the experimental Windows adapter

Use an i686 MinGW toolchain, Python 3, SDL2 development headers and the 32-bit OpenXR SDK. Point `SVENVR_STOCK_SDL_DLL` to the original `SDL2.dll` from the Steam Windows depot for Sven Co-op 5.26. Set `SDL2_DIR` and `OpenXR_DIR` to the corresponding CMake package directories if needed.

```powershell
cmake -S . -B build-win32 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=path/to/mingw-i686.cmake -DSVENVR_STOCK_SDL_DLL=path/to/original/SDL2.dll
cmake --build build-win32 --target svenvr_win svenvr_xr_info
python scripts/install-windows.py "C:\Games\Sven VR Test" build-win32/SDL2.dll path/to/x86/openxr_loader.dll
```

Use an isolated copy of the Steam game files for installation. The Python installer records file hashes in `.svenvr-windows.json` and refuses to overwrite unrecognized files. For an older installation without this receipt, start from a clean isolated game copy. The installer checks the game build, retains the stock SDL library as `svenvr_stock_sdl2.dll`, and copies `svenvr_xr_info.exe` when it is next to the built adapter. Use `--probe PATH` if the probe is elsewhere. If replacing a file fails, the installer restores the previous installation. If another file lock also prevents restoration, it prints where it saved the previous files. To undo the installation in that copy, restore `svenvr_stock_sdl2.dll` to `SDL2.dll`.

To create a Windows installer ZIP from a configured i686 build, use the matching x86 loader DLL and OpenXR SDK checkout. Configure with `-DSVENVR_REQUIRE_VULKAN_WORLD=ON` for a package that supports the native Vulkan renderer and Steam Frame preflight. Such a build requires the 32-bit Vulkan loader from the graphics driver. The ZIP contains the adapter, the OpenXR loader and its licenses, the preflight probe, and the installer. Pass `--openvr-sdk /path/to/OpenVR` to build with the OpenVR headers and include the i386 SteamVR keyboard loader and license. It uses the recipient’s own copy of Sven Co-op.

```sh
python scripts/package-windows.py build-win32 path/to/x86/openxr_loader.dll path/to/OpenXR-SDK svenvr-windows-x86.zip
```

Extract the ZIP and run `python SvenVR/install-windows.py "C:\Games\Sven VR Test"`. The installer finds the packaged adapter, loader, and probe alongside the script.

Start the 32-bit OpenXR runtime and keep Steam running. Launch from the game copy with `SVENVR_STEREO=1` to enable stereo.

```powershell
Set-Location "C:\Games\Sven VR Test"
Set-Content -Encoding ascii steam_appid.txt 225840
$env:SVENVR_STEREO = "1"
./svencoop.exe -windowed
```

The adapter writes diagnostics to `svenvr.log` in that directory. It tries native WGL first. If the runtime rejects WGL and offers D3D11, the adapter copies the rendered OpenGL images into D3D11 swapchains using CPU readback. Both eyes, the HUD and the scope copy in the background while Sven keeps drawing, then finish together at the end of the frame. This path prioritizes compatibility and still incurs a per-frame copy and upload.

The stock Windows client submitted its floating menu and separate gameplay eye passes with GE-Proton 11-14 and simulated Monado. The optional SvenVR LAN server forwarded its controller poses to a Linux observer, which logged receipt for the remote player's model. This mixed-platform test ended before mesh application was observed. Valve’s Proton Experimental failed runtime negotiation in this setup.

## Steam Frame engineering notes

Valve documents a native OpenXR interaction profile and Touch emulation for the controllers. The adapter requests Valve’s profile only when the runtime advertises it. [Steam Frame input](https://partner.steamgames.com/doc/steamhardware/steamframe/input)

Valve documents FEX for x86 executables and Proton with FEX for Windows games. An on-device run must prove that the 32-bit game can use the headset runtime. Valve recommends Linux ARM64 or Android 10 for custom engine builds. The stock game supplies x86 binaries. [Standalone compatibility](https://partner.steamgames.com/doc/steamhardware/steamframe/compatibility) · [Custom engines](https://partner.steamgames.com/doc/steamhardware/steamframe/engines/custom)

To build the Linux i386 payload against Valve’s Sniper SDK, install Docker and use a local checkout of the OpenXR SDK. The build has been verified with OpenXR SDK 1.1.57. It includes the 32-bit OpenXR loader and requires the native Vulkan renderer. Set `SVENVR_OPENVR_SDK` to a local OpenVR SDK checkout to build SteamVR keyboard support. The build bundles the SDK’s Linux i386 loader when present. [Valve’s Steam Runtime SDK guidance](https://github.com/ValveSoftware/steam-runtime#building-in-the-runtime)

```sh
./scripts/build-steam-linux.sh "/path/to/OpenXR-SDK" "$PWD/build-steam-linux"
```

The script keeps the finished Steam payload, the Linux client and pose-server archives, and their `SHA256SUMS` file. It removes the build intermediates. It also removes an SDK image it downloaded for the build. Set `SVENVR_KEEP_STEAM_SDK=1` to cache that image for repeat builds. Existing Docker images are reused.

Copy the `svenvr` directory printed by the build into the Steam-installed Linux Sven Co-op 5.26 directory on the headset. A build made outside the SDK may require a newer glibc than the target provides. If you already build in a compatible i386 SDK, you can stage the adapter with `cmake --install build-linux --component linux-steam --prefix "/path/to/staging"`. For that manual build, add the matching i386 `libopenxr_loader.so.1` if the target lacks one.

Set the Linux Sven Co-op title’s Steam launch options to the following. Sven’s launcher runs the adapter inside the same Steam session with stereo enabled and native Vulkan preferred. If the runtime rejects Vulkan setup and offers OpenGL, the adapter falls back to ordinary OpenGL stereo. Clearing the launch options restores the ordinary Steam launch. [Valve’s Steam launch options](https://partner.steamgames.com/doc/steamhardware/steamframe/loadgames)

```sh
SVENVR_FRAME_MODE=play GAMEEXE=svenvr/steam-entry-linux.sh %command%
```

To preflight in that same compatibility environment, replace `play` with `preflight`. Use `controllers` to also check both controller poses and profiles, `eye-tracking` to require a frame with valid gaze, or `vulkan` to diagnose ordinary Vulkan submission. The result and probe exit status appear on the console and are saved to `svenvr/frame-check.log` when the file is writable. Restore `SVENVR_FRAME_MODE=play` for Frame gameplay. You can also use `scripts/launch-linux.sh --check-frame` with the path to an isolated Linux game copy when you already have a shell in the target runtime.

The preflight checks the game build, the i386 loader, Valve’s native controller profile, the foveation extensions, and the compositor’s layer limit. It checks the Vulkan density-map format and verifies that every runtime density image covers its eye framebuffer before creating the foveated targets. While the headset is awake, it submits stereo and a scope quad, then displays a separate floating panel using the same Vulkan image transfer as the in-game menu. The controller check requires both native Frame controllers to have simultaneous tracked aim and grip poses, with active triggers, grips, thumbstick axes and clicks, face controls, bumpers, and dedicated keyboard and scoreboard buttons on both hands. Gameplay and physical controller behavior still need an on-device test.

For the Windows x86 version under Proton, install the Vulkan-enabled adapter and the i386 probe beside the game using the Windows installer. To check the same Proton prefix Steam uses for Sven, set one of the following as the Steam title’s launch options. The game stays in desktop mode during the check, starts the probe in its own Windows environment, and writes the result to `frame-check.log` beside `svencoop.exe`.

```sh
SVENVR_FRAME_MODE=preflight %command%
SVENVR_FRAME_MODE=controllers %command%
SVENVR_FRAME_MODE=eye-tracking %command%
SVENVR_FRAME_MODE=vulkan %command%
```

Use `preflight` for the Frame foveation check, `controllers` to also check both controller profiles and poses, `eye-tracking` to require successful eye-tracked stereo, and `vulkan` to check ordinary Vulkan stereo, scope and menu submission. For gameplay, use the same Frame play preset as the Linux launcher. It enables OpenXR stereo and the native Vulkan renderer, with a fallback to the other OpenXR graphics bindings. Set an individual `SVENVR_*` option explicitly to override its default.

```sh
SVENVR_FRAME_MODE=play %command%
```

On native Windows, run `.\svenvr_xr_info.exe --require-frame` beside the game or set `SVENVR_FRAME_MODE` in the same environment from which you start Sven. Add `--check-controllers` to the standalone probe to verify both hands on the native profile. Add `--check-eye-tracking` with `--require-frame` to require an actual submitted stereo frame with the tracked profile and valid centers for both eyes. The headset must be worn. The probe can show a fixed-foveation frame while waiting for gaze. Run `--check-controllers` by itself on either platform to test a runtime without requiring Steam Frame’s profile or foveation. The input check uses the same action set and grip and aim spaces as gameplay. It lists the controls bound by the runtime, including menu buttons and haptics when available. [Khronos interaction profiles](https://raw.githubusercontent.com/KhronosGroup/OpenXR-Docs/main/specification/sources/chapters/input.adoc)

The Windows probe needs the x86 Vulkan loader and the runtime’s Vulkan OpenXR binding. `--check-vulkan` checks ordinary swapchain allocation if the runtime lacks the Steam Frame extension set. [Valve’s standalone compatibility guide](https://partner.steamgames.com/doc/steamhardware/steamframe/compatibility)

The foveation code checks the OpenXR extensions, queries eye-tracked foveation support, and can fall back to a fixed profile. When Vulkan development libraries are present, CMake also builds `svenvr_vulkan_foveation`. It creates the foveated swapchain, applies the profile, and binds each runtime density map to the corresponding eye framebuffer in the Vulkan world render pass. The renderer can supply a depth view for each image. Configure with `-DSVENVR_BUILD_DESKTOP=OFF` to build and test these components without the i386 desktop target. The default gameplay renderer uses OpenGL. If OpenXR rejects non-subsampled foveated images or Vulkan reports an unsupported format or feature when building their render targets, Sven VR retries both eyes with subsampled images when the runtime supports that layout. Gameplay and preflight report the selected layout. While foveated rendering is active, ordinary eye swapchains are deferred until the game needs a fallback. Both modes share the same Vulkan command buffers. On-device Steam Frame validation is pending. [Valve’s foveation guidance](https://partner.steamgames.com/doc/steamhardware/steamframe/engines/custom#foveated_rendering)

The Vulkan module creates the device and graphics binding through `XR_KHR_vulkan_enable2`, using the runtime’s physical-device selection. The `vulkan_xr_probe` test executable checks session creation and swapchain format enumeration in the isolated runner with a private Monado runtime and a Lavapipe ICD. The software test exercised ordinary Vulkan. Density-map and subsampled-image negotiation are covered by mocks. [Khronos Vulkan binding](https://raw.githubusercontent.com/KhronosGroup/OpenXR-Docs/main/specification/sources/chapters/extensions/khr/khr_vulkan_enable2.adoc)

Use `build-linux/svenvr_xr_info` inside the same 32-bit Linux compatibility environment as Sven to check that its loader can reach the headset runtime. It prints the process architecture and bitness, runtime and headset names, composition-layer limit, and Vulkan foveation and controller capabilities. By default the tool creates an OpenXR instance without a graphics session. Add `--check-vulkan` to test ordinary Vulkan swapchain allocation, or `--submit-vulkan-frame` to submit ordinary stereo, the scope, an alpha-blended HUD, and a separate menu frame. The strict Steam Frame probe exercises the same layers with foveation enabled. With a two-layer limit, it tests the scope and HUD on separate stereo frames so the scope keeps the same priority as it does in-game.

For the software preflight regression, pass the 32-bit Monado manifest and any required library directories. The fixture injects runtime loss after frame begin and during view location. Each attempt must end the open frame without layers and exit without acquiring any images.

```sh
SVENVR_LAVAPIPE_ICD=/path/to/lvp_icd.json ./scripts/run-isolated-test.sh -- \
  bash "$PWD/tests/run-preflight-frame-loss.sh" /path/to/monado32/openxr_monado-dev.json /path/to/32-bit-libraries
```

For a native comparison on Steam Frame, build the ARM64 probe in a compatible Linux SDK with CMake, Ninja, X11 headers, Vulkan development libraries, and `glslangValidator`. An optional third argument selects an ARM64 CMake cross toolchain.

```sh
./scripts/build-frame-arm64-probe.sh "/path/to/OpenXR-SDK" "$PWD/build-frame-arm64"
```

Upload the resulting `svenvr-frame-probe-arm64` directory with the SteamOS Devkit Client. Select `svenvr_xr_info` as the start command and Steam Linux Runtime 3.0 ARM64 as the runtime. Add `--require-frame --check-controllers` for the strict foveation and two-controller test. Add `--check-eye-tracking` to also require a submitted eye-tracked frame. Compare the result with `SVENVR_FRAME_MODE=controllers` from the Steam-installed game. If ARM64 passes and the game’s i386 probe fails, the reports narrow the difference to Sven’s compatibility environment. Foveated gameplay on the headset still needs a separate test. [Valve’s Steam Frame deployment guide](https://partner.steamgames.com/doc/steamhardware/steamframe/loadgames)

During eye-tracked rendering, the adapter waits for both previous eye draws before asking the runtime to refresh the density maps. It checks gaze validity and switches both eyes to fixed foveation for frames without a valid gaze. [Khronos eye-tracked foveation extension](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/extensions/meta/meta_foveation_eye_tracked.adoc)

If the runtime rejects both foveation profiles during play, the renderer switches to ordinary Vulkan stereo. When native stereo target allocation runs out of memory on map entry or during that switch, Sven uses OpenGL capture and retries on the same map at most once per second. The scope also uses OpenGL capture while its own target allocation recovers.

If Vulkan runs out of memory while submitting a native eye, Sven releases the image and uses the panel for that frame. A scope-only submission failure leaves stereo visible and retries the scope on the next frame. A device loss ends the VR session.

During an on-headset gameplay run, look for `OpenXR accepted eye-tracked foveated gameplay stereo` or `OpenXR accepted fixed foveated gameplay stereo` in the Linux launch output or Windows `svenvr.log`. The line reports the image layout and whether the accepted frame included the HUD and scope. Enter a map and zoom a scoped weapon to check both layer combinations. The capability probe and gameplay report their own submissions separately.

Build with Vulkan headers and a loader library matching the game’s 32-bit architecture to enable Vulkan presentation. Set `SVENVR_GRAPHICS=prefer-vulkan` to try Vulkan first and fall back to the platform’s other supported bindings if Vulkan setup fails. Set `SVENVR_GRAPHICS=vulkan` to require Vulkan. With no setting, the adapter tries Vulkan after the platform’s existing OpenXR graphics paths. Windows builds with this option require a 32-bit `vulkan-1.dll` at runtime. This transport copies Sven’s OpenGL eyes and menu through CPU memory into OpenXR Vulkan swapchains, which carries a per-frame cost. Foveation requires moving the world draws to Vulkan.

The software-only `vulkan_gl_probe` submits stereo frames, a scope inset and menu panels through the adapter’s capture path and checks the staging image orientation and scope alpha. Run it with private X11, a Lavapipe ICD, and a Monado null compositor with a simulated headset. With a Monado build that also enables OpenGL, set `SVENVR_PROBE_GRAPHICS_FALLBACK=1` to reject Vulkan session creation in the probe and test OpenGL stereo, scope, and floating-menu submission. The same probe checks that strict Vulkan mode and session loss skip the fallback.

For Sven’s i386 path, use a 32-bit Lavapipe ICD and an in-process 32-bit Monado runtime. Build the runtime with its 32-bit dependencies, the simulated driver and null compositor enabled, and `XRT_FEATURE_SERVICE=OFF`. A 64-bit Lavapipe compositor and a 32-bit Lavapipe client could create their Vulkan devices but failed to exchange the swapchain images in this setup. Arch supplies the i386 software driver as `lib32-vulkan-swrast`. [Arch multilib package](https://archlinux.org/packages/multilib/x86_64/lib32-vulkan-swrast/) · [Monado source revision](https://gitlab.freedesktop.org/monado/monado/-/commit/107cd6c77)

```sh
SVENVR_LAVAPIPE_ICD=/path/to/lvp_icd.json ./scripts/run-isolated-test.sh --x11 -- env \
  XR_RUNTIME_JSON=/path/to/monado32/openxr_monado-dev.json \
  LD_LIBRARY_PATH=/path/to/32-bit-libraries \
  XRT_COMPOSITOR_NULL=1 P_OVERRIDE_ACTIVE_CONFIG=simulated SIMULATED_ENABLE=1 \
  "$PWD/build-linux/vulkan_gl_probe"
```

The 32-bit probe verified stereo, the scope and floating panels with the CPU renderer. A separate run used the installed `svencoop1` BSP and submitted both native eye views and a native scope layer. These probes use the adapter’s renderer with a simulated headset. Authenticated game-client and Steam Frame tests remain separate.

With an installed map and the native scope enabled, set `SVENVR_PROBE_EYE_STARTUP_RETRY=1` and `SVENVR_PROBE_SCOPE_TARGET_RETRY=1` to inject out-of-memory results for the first eye and scope framebuffer allocations. The probe checks that it can submit the panel and the captured scope, then recover native stereo and the native scope on the same map.

Set `SVENVR_PROBE_INPUT_SESSION_LOSS=1` on `vulkan_gl_probe` to confirm that controller session loss ends an empty frame before any swapchain acquisition. Run it in the isolated software Vulkan environment above.

Set `SVENVR_PROBE_SCOPE_FENCE_DEFERRAL=1` to simulate a busy scope upload or `SVENVR_PROBE_SCOPE_UPLOAD_RECOVERY=1` to inject an out-of-memory result during an OpenGL lens upload to Vulkan. A busy upload keeps showing the previous lens image if there is one. A failed upload hides the lens for a frame. Both checks verify that stereo continues and the lens recovers. The first check also makes a captured eye late and verifies that the last stereo pair is submitted again.

Set `SVENVR_PROBE_HUD_FENCE_DEFERRAL=1` to verify that a busy Vulkan HUD upload does not hold up stereo or the scope when no earlier HUD image is on screen. The next frame checks that the HUD returns alongside the scope. Set `SVENVR_PROBE_GL_HUD=1` to check the default OpenGL HUD, including a busy image that keeps the previous HUD on screen.

Set `SVENVR_PROBE_SCOPE_MAGNIFICATION=1` with `SVENVR_PROBE_NATIVE_SCOPE=1` to measure magnification from rendered pixels in the lens and both stereo eyes. Pass the installed `svencoop1.bsp` and set `SVENVR_PROBE_CAMERA="-2504 776 -247 180"` to reproduce the test.

Set `SVENVR_PROBE_SCOPE_MIRROR=1` to verify the wide monitor view and the OpenXR scope pixels independently, including the resize fallback. Add `SVENVR_PROBE_MSAA=srgb` to test a four-sample scope source.

With a BSP map passed to the probe, set `SVENVR_PROBE_EYE_FENCE_DEFERRAL=1` to simulate unfinished work for the right eye. The probe checks that neither eye acquires a new swapchain image, submits the previous stereo pair again with its original poses, and then resumes native stereo and the scope. Set `SVENVR_PROBE_EYE_SETUP_RECOVERY=1` to test the floating-panel fallback for a command buffer setup failure.

The capture path resolves multisampled OpenGL frames at their source size before scaling them into the OpenXR eye, menu or scope targets. Set `SVENVR_PROBE_MSAA=1` for the transport probe to verify a four-sample source framebuffer, or set it to `srgb` to use an sRGB source attachment.

With `glslangValidator` installed at build time, the same probe can take the path to a locally installed BSP v30 map. Set `SVENVR_PROBE_LEVEL_PATH=1` and pass a name such as `maps/fixture.bsp` to exercise the loose-file lookup in the probe’s working directory. Set `SVENVR_PROBE_CAMERA` to the eye-center X, Y, Z and yaw in game coordinates, followed by pitch if needed. With `SVENVR_PROBE_NATIVE_SCOPE=1`, set `SVENVR_PROBE_SCOPE_ORIGIN` to three coordinates to place the lens camera in a different part of the map. The probe draws a depth-tested map with each eye’s OpenXR field of view, using the map’s textures and baked lighting. Add `SVENVR_PROBE_SCOPE_DRAW_FALLBACK=1` with the native scope enabled to inject a scope command setup failure and verify that both Vulkan eyes continue while the scope switches to OpenGL capture. Use `SVENVR_PROBE_MAP_RETRY=1` with an absolute BSP path to check recovery after an unreadable map is replaced at the same path. The probe also checks that the native eyes and scope allocate no pixel staging until an OpenGL fallback frame needs it. Optionally set `SVENVR_PROBE_BRUSH` to an inline model index followed by X, Y, Z, pitch, yaw and roll to draw a simulated brush entity. Set `SVENVR_PROBE_BRUSH_CONTENTS=-3` to treat it as water. Set `SVENVR_PROBE_BRUSH_WAVE` to exercise a liquid brush’s wave height or `SVENVR_PROBE_WATER_WAVE` to set the map’s wave height. Set `SVENVR_PROBE_BRUSH_ALPHA` to a value between 0 and 1 to exercise a blended brush, and add `SVENVR_PROBE_BRUSH_ADDITIVE=1` to select additive blending. For an untextured color brush, set `SVENVR_PROBE_BRUSH_COLOR` to three RGB values from 0 to 255. Set `SVENVR_PROBE_STUDIO` to a local player model and `SVENVR_PROBE_STUDIO_COLORS` to two palette hues from 0 through 255 to exercise player colors. Set `SVENVR_PROBE_SKY` and `SVENVR_PROBE_SKY_NEXT` to two installed sky names to exercise a sky change. With the native scope enabled, add `SVENVR_PROBE_DEFER_SKY=1` to check that a pending scope draw defers the change and that the next attempt succeeds. Set `SVENVR_PROBE_DYNAMIC_LIGHT` to an XYZ position, radius and three RGB byte values to render a temporary point light. Set `SVENVR_PROBE_FLASHLIGHT` to seven numbers for the flashlight origin XYZ, direction XYZ and range in map units. [Valve’s BSP layout](https://github.com/ValveSoftware/halflife/blob/master/utils/common/bspfile.h)

Set `SVENVR_PROBE_SPRITE` to an installed path such as `sprites/Xsmoke1.spr` to include a world sprite in the native Vulkan probe. Set `SVENVR_PROBE_TEMP_SPRITE=sprites/muzzleflash1.spr` to exercise temporary sprite capture. Set `SVENVR_PROBE_BEAM=sprites/laserbeam.spr` to draw a synthetic map beam or `SVENVR_PROBE_TEMP_BEAM=sprites/laserbeam.spr` to exercise the temporary beam pool. Set `SVENVR_PROBE_CIRCLE_BEAM=sprites/xbeam3.spr` to draw synthetic rings, tori, disks, and cylinders. Set `SVENVR_PROBE_BEAM_TRAIL=sprites/laserbeam.spr` to exercise a synthetic beam-follow trail. Set `SVENVR_PROBE_PARTICLES=1` to draw synthetic palette-based particles and `SVENVR_PROBE_TRACERS=1` to draw synthetic tracer streaks. Run the probe from a directory where `svencoop/sprites` resolves to the installed assets.

The game adapter can select this experimental renderer with `SVENVR_STEREO=1 SVENVR_GRAPHICS=vulkan SVENVR_VULKAN_WORLD=1`. It reads the current map from the game and uses the collision-corrected stereo cameras. The headset view draws the active BSP using Sven’s loose-file resolver, including maps in `svencoop_addon/maps` and `svencoop_downloads/maps`. If a BSP cannot be read, the headset uses Sven’s stock OpenGL views. The adapter checks once a second for a changed file and retries native rendering when it changes. The renderer also uses the resolver for referenced WAD3 textures, skies, sprites, and Studio model textures. The world supports masked surfaces and up to four baked light layers per surface. For the supported Sven 5.26 Linux and Windows builds, the adapter reads the stock renderer’s current light-style intensities so both eyes and the scope can follow animated and switched map lights. The map’s TGA skybox is visible through its sky surfaces in stereo and in the native scope. Numbered GoldSrc texture sequences animate at 10 frames per second in both eyes and the scope. Inline brushes can select their lettered alternate sequence using Sven’s entity frame. Liquid texture warping also runs in both views. Large liquid faces are split along the same 64-unit grid as Lambda1VR’s renderer. The game’s wave height drives that geometry in both eyes and the scope. The eyes use underwater fog sampled between the two eye cameras. The scope samples its own camera, so the lens can show underwater fog while the peripheral view is above the surface. Both use colors and density from the map’s liquid textures when available and check world geometry and liquid brushes reported by the client. Opaque, masked, and translucent texture-mode brushes use the game client’s render poses. Translucent and additive brushes use Sven’s render amount and are drawn back to front alongside translucent Studio models and sprites. Solid-color translucent brushes blend Sven’s entity RGB color without sampling a texture. Additive effects, including campaign portal brushes, use unlit textures and respect opaque depth in both eyes and the scope. The Vulkan pass caches the union of the map’s potentially visible sets for both eyes. It calculates a separate set from the scope camera. Each pass falls back to the full world when visibility data is unavailable. Studio characters and weapons use the client’s evaluated bone matrices, including the remote VR pose and the tracked weapon pose. The weapon supports left-handed mirroring and depth testing against the world. Studio skins use the original indexed textures and support masked texels. Additive Studio materials such as Tor’s eye highlight or the glowing crowbar blade use a separate blended pass after opaque geometry. The pass tests depth without writing it, so walls and solid parts of the model can occlude the glow. Textures flagged as both masked and additive use masked rendering, matching Lambda1VR’s Xash3D renderer. Missing Studio textures fall back to neutral shading. Chrome materials use each eye’s view and the animated bone normals to generate texture coordinates, following Lambda1VR’s renderer. The renderer uses Sven’s top and bottom player colors on `DM_Base` skins and custom `remap` texture ranges. Each player retains their own colors while sharing the same texture atlas. Active Sven dynamic lights illuminate the static world, textured brushes and Studio models in both eyes and the scope. The renderer selects up to 16 lights based on brightness, radius and distance from the camera. It approximates the stock falloff and leaves additive materials unlit. When the server changes the sky name, the renderer loads the installed replacement without reloading the map. If a replacement is unavailable, both eyes and the scope keep the previous sky. If an eye or scope submission is still pending, the renderer keeps the existing sky and retries the change on a later frame.

Native Vulkan also draws world sprite entities from the installed game. It follows Sven’s selected animation frame, supports timed frame groups, and renders opaque, masked, alpha-blended and additive sprites against scene depth. Camera-facing sprites turn towards each eye and the scope separately. Sprites emitted as temporary entities, such as smoke and sprite-based explosions, use the game’s current render pose and animation frame. Persistent map beams use the same atlas and draw in both eyes and the zoomed scope. The renderer supports fixed endpoints and entity attachments, scrolling textures, and fade along the beam. Temporary point beams also use the shared renderer. Sven supplies their endpoints, age, and scrolling state. Native Vulkan also draws entity-linked rings and expanding tori, disks, and cylinders from the same pool. Beam-follow trails use the stock particle chain for their path and fade, and turn their ribbon toward each eye and the scope. Standalone palette-based particles draw as one depth-tested batch per eye and in the scope. Moving particles fade near expiry. Tracer streaks use Sven’s active tracer list and Lambda1VR’s color, width, and lifetime rules. They draw as a separate additive batch in both eyes and the scope.

Studio entities also use Sven’s render mode and render amount. Translucent and additive models appear in both eyes and the scope and test against the depth of opaque geometry. The sort uses each object’s depth as seen by the current eye or scope camera. Intersecting geometry can still show ordering artifacts.

The native Vulkan mode redirects Sven’s gameplay HUD to a transparent panel just below the middle of the headset view. The desktop window shows the world during this capture. If Vulkan cannot create or start drawing the native scope, Sven renders a separate OpenGL view for the lens. If draw setup fails before Vulkan acquires the scope image, the current frame submits both eyes and skips the lens. The lens returns on the next frame through OpenGL capture. Both eyes keep the native Vulkan path and its active foveation. A runtime with only two composition layers gives the scope priority while zoomed. The floating menu uses the existing capture path. Live HUD layout and legibility still need verification.

When the runtime advertises the required OpenXR extensions and its Vulkan device supports fragment density maps, the experimental renderer requests foveation for both eyes. The adapter initializes both eye swapchains with a fixed profile and applies the eye-tracked profile once the runtime can supply valid gaze during a frame. If gaze is unavailable or one eye’s update fails, both eyes use fixed foveation. If the foveated swapchains or framebuffers cannot be prepared, it draws both eyes through ordinary Vulkan. The density format follows the Vulkan sample’s `VK_FORMAT_R8G8_UNORM` convention. The software environment can exercise ordinary Vulkan. Foveated swapchains, framebuffer configuration, and submission selection are covered by mocks. [Vulkan fragment density map sample](https://docs.vulkan.org/samples/latest/samples/extensions/fragment_density_map/README.html)

See [the implementation plan](MODDING_PLAN.md) for the Lambda1VR feature targets, stock-server interoperability, and the planned optional server component.
