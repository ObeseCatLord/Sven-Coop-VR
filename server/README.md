# SvenVR pose server

This optional Sven Co-op 5.26 AngelScript plugin receives opt-in tracked hand positions over Sven’s game connection. The server derives the player identity from that connection. The client accepts the full positive integer range for Sven’s user IDs, including IDs above 99,999 on long-running servers. It bounds the hand offsets and submission rate, solves a two-segment arm for each tracked hand, and sends cosmetic beam overlays to opted-in nearby viewers with line of sight. Modded Linux and Windows observers can opt into player-model IK. That mode keeps each bone at its original length. It clamps out-of-reach hand targets and temporarily rotates and translates the Studio mesh matrices while drawing. Models with recognized shoulder, elbow, and wrist bones can include helper bones between those joints. Unsupported arm chains retain their stock animation.

Copy `poses.as` into `svencoop/scripts/plugins/SvenVR/` on the server. Add the inner plugin entry in `svenvr_plugins.txt` to the server’s active plugin list, usually `svencoop/default_plugins.txt`. Keep the existing entries. Restart or reload plugins and change maps so the stock beam sprite is precached. [Sven plugin installation](https://wiki.svencoop.com/Running_Scripts#Plugins)

If you have `svenvr-pose-server.tar.gz`, extract it in a staging directory and copy its `svencoop` tree into the server installation. Then add the plugin entry as above. The archive contains the AngelScript relay. The optional native grenade and ladder plugin has separate build instructions below.

Join a server that has the pose plugin installed, then enter `svenvr_pose_share` in the game console. This enables pose sending in stereo VR and player-model viewing in VR or on a monitor. Run it again to disable both. This console choice replaces any startup selection for the running game. It expires on disconnect or when the peer changes, so opt in again after reconnecting. A map change that keeps the connection open keeps the selection. By default the client sends no pose or subscription messages to ordinary servers. Sven handles all text messages normally on connections that do not match the selected endpoint.

To select a recurring server at launch, run the VR client in stereo and set `SVENVR_POSE_SERVER` to the server’s hostname or IPv4 address followed by its game port. The client resolves hostnames when it starts. It sends pose messages only while connected to one of the resolved IPv4 addresses on that exact port. Restart the game to pick up changes to the hostname’s addresses. For a local test server, use the following launch command.

```sh
SVENVR_POSE_SERVER=127.0.0.1:27037 \
  ./scripts/launch-linux.sh "/path/to/Sven Co-op copy" +connect 127.0.0.1:27037
```

If you host and play in the same Sven process through **Create Game**, set
`SVENVR_POSE_SERVER=loopback` on the hosting client. Install the plugin for the
host’s local server as usual. Friends joining over the network set
`SVENVR_POSE_SERVER` to the endpoint they connect to. Use `127.0.0.1:port`
when you and a separate dedicated server share a machine.
[Sven’s listen-server guide](https://wiki.svencoop.com/Running_a_server)

For a friend joining through Sven’s Steam relay with `connect STEAM_1:1:12345678`,
set `SVENVR_POSE_SERVER=STEAM_1:1:12345678`, using the host’s actual Steam ID.
`STEAM_0` is also accepted as the legacy public-universe prefix. Pose sharing
requires Sven’s current Steam peer to match that account exactly. The hosting
player still uses `loopback`. [Sven’s Steam P2P connection syntax](https://wiki.svencoop.com/Change_log/5.19)

In the observer’s game console, enter `cmd .svenvrwatch 1` and close the menu. Any Sven 5.26 client can opt in. Use `cmd .svenvrwatch 0` to stop viewing. The observer opts in again after a map change. The sender transmits poses only while connected to the configured endpoint.

The server keeps only each sender’s latest sample. Every 50 ms it rotates
through nearby senders for each viewer and allows up to 896 bytes of pose or
beam messages before deferring the next sender. That is a ceiling of 17.9 kB/s
per viewer for those messages, before game traffic and packet overhead.
For unmodified viewers, arm beams last 100 to 300 ms depending on how many
players are sending poses. This reduces gaps between beam updates in busy rooms
without increasing the message budget.
An out-of-range viewer can receive the current sample if the players move within 768 game units before it expires and the visibility check passes. A sample blocked by solid geometry stays eligible for another visibility check after 75 ms. Samples waiting more than 300 ms are dropped. [Sven scheduler](https://wiki.svencoop.com/Scheduler)

Update both the viewer and the plugin to get compact full-wrist poses. The viewer requests subscription mode 10 after the older formats. The plugin encodes the same integer coordinates, full wrist rotation, and head angles into a 53-byte relay message including message overhead. Older viewers and plugins keep using the decimal formats. The reliable lifecycle messages use the same format in either case.

Clients with `SVENVR_USE_CUE=1` can request a short-lived marker for the first visible surface within 64 game units. The server checks the surface’s use capabilities and sends the marker only to the requesting player. It handles at most one request per player every 150 ms. The marker has no effect on targeting or entity state. [Sven’s entity capability API](https://sven-coop.github.io/CBaseEntity)

## Experimental physical grenades

The native throw module extends Sven’s stock hand grenade for clients that explicitly enable the feature. It can move the stock projectile to the throwing hand and apply two-thirds of tracked hand velocity plus player velocity, as Lambda1VR does. Sven still handles the pin, ammunition, damage, fuse, and ownership. The module uses the game’s release command for the hand sample. It accepts a single fresh throw from the releasing player, checks the hand’s distance and the path from the player’s eye, and keeps the stock launch if it cannot attribute one new grenade to that release. [Lambda1VR-PC stock grenade adaptation](https://github.com/ObeseCatLord/SevenKewp/blob/2bd506a9ead4a969d3cac34cd7bae07eab39500b/dlls/weapon/CHandGrenade.cpp#L174-L198)

Install the pose relay and Sven Metamod interface 5:18 on the Sven 5.26 server. The tested Windows x86 Metamod package comes from release `v20261206b`. Put the SvenVR module in `svencoop/addons/metamod/dlls/`. Add the matching line to `svencoop/addons/metamod/plugins.ini` and restart the server. [Sven Metamod](https://github.com/metamod-svencoop/metamod) · [Tested Metamod release](https://github.com/hzqst/metamod-fallguys/releases/tag/v20261206b)

```text
linux addons/metamod/dlls/svenvr_throw.so
win32 addons/metamod/dlls/svenvr_throw.dll
```

Build the optional module from the repository root with a 32-bit Linux C++ toolchain and the Sven Metamod checkout. On Windows, configure an i686 MinGW build with `-DCMAKE_SYSTEM_NAME=Windows -DCMAKE_CXX_COMPILER=i686-w64-mingw32-g++` in place of `-DCMAKE_CXX_FLAGS=-m32`.

```sh
cmake -S server -B build-server -DSVENVR_METAMOD_SOURCE=/path/to/metamod -DCMAKE_CXX_FLAGS=-m32
cmake --build build-server
```

Launch the VR client with `SVENVR_SERVER_THROWS=1` and follow the pose-sharing setup above. The client waits for the pose relay and native throw module to confirm support on the selected connection. Run `svenvr_pose_status` to check for `Physical grenade server support confirmed`. This confirms the server’s reply. The full path from the headset through an authenticated Steam connection still needs verification.

The throw fixture runs the stock Linux or Windows 5.26 dedicated server with an isolated bot. It injects a sample at the native movement-command callback and checks a matching release, malformed data, a tag on the preceding held command, an expired grant, and an obstructed hand path. The Windows fixture uses Wine and the runner’s private X11 display.

```sh
./scripts/run-isolated-test.sh -- bash "$PWD/tests/run-stock-throw.sh" \
  "/path/to/Sven Co-op" /path/to/metamod.so /path/to/metamod-source

./scripts/run-isolated-test.sh --x11 -- bash "$PWD/tests/run-stock-throw.sh" --windows \
  "/path/to/Windows Sven Co-op" /path/to/metamod.dll /path/to/metamod-source
```

## Experimental ladder steering

Use version 2 of the native module from the [Metamod setup above](#experimental-physical-grenades) alongside the pose relay. Select the server for pose sharing and launch the client with `SVENVR_LADDER_AIM=head` or `SVENVR_LADDER_AIM=hand`. Move the stick and check `svenvr_pose_status` for `Independent ladder server support confirmed`. Stock servers, keyboard movement, and jump-offs keep Sven’s ordinary controls.

The Linux fixture generates the steering data in the client adapter using simulated controller poses, checks client prediction, and replays the same data at the stock server’s movement callback. Both hooks restore the weapon angle after climbing. The Windows server fixture uses a fixed sample. Delivery through a live game client still needs verification.

## Player-model IK

Launch the observing client with `SVENVR_POSE_SERVER` set to its endpoint for the server. Stereo VR clients start model viewing automatically after joining the configured server. Set `SVENVR_AVATAR=0` to start with viewing off. For a monitor-only observer, launch with `SVENVR_OPENXR=0 SVENVR_AVATAR=1` to start viewing automatically. You can also enter `svenvr_avatar` after joining and return to the game. Use the same command to toggle viewing off or back on. The renderer applies incoming hand positions to compatible Studio v10 arm chains and blends back to the game animation when the pose stream stops. The client clears previous poses as soon as it sees a connection change, including on the first player draw before the subscription resumes. It restores model viewing after reconnecting to the configured server or entering the next map. Switching model viewing off clears that preference.

When `svenvr_avatar` turns viewing off, the client clears its local poses immediately. If Sven’s command queue refuses the unsubscribe, the client retries on the current connection. Disconnecting or turning viewing back on cancels that retry.

Update both the plugin and client to recover model viewing after a live plugin reload. While in gameplay on the configured server, the client checks a confirmed subscription every second. Older relays keep the four-second check. If the server has lost it, the relay sends a reliable reset reply at most once per player every 750 ms. If a previously confirmed viewer receives neither an acknowledgement nor a valid new pose for four seconds, it also requests a fresh subscription. Both recovery paths clear the old poses and choose a new nonce. Delayed messages for the old subscription are rejected. Beam overlays still require the map to precache the beam sprite. [Sven plugin reload commands](https://wiki.svencoop.com/Running_Scripts#Console_commands)

For map transitions, the observer also checks the level reported by the game client. It clears the old animation during loading and subscribes with a new nonce when gameplay resumes. The client also clears the previous stream on the stock `InitHUD` sign-on message, even if the connection and map name have stayed the same. The previous subscription’s packets cannot animate a player after the new sign-on.

Spectators and players watching a scripted camera can subscribe while the connected map is rendering. This only requests other players’ poses. Sending your own tracked pose still follows the gameplay input and focus rules.

Update both the plugin and the observing client to use player-relative hand poses. The observer anchors the hands to the player’s current rendered position, so they follow the body between network updates. When receiving the legacy world-space format, the current observer accepts Sven’s extended map coordinates. If a legacy wrist is far from the rendered player after a teleport, that limb uses stock animation until a nearby pose is available. Existing senders work with either relay format. [Sven’s extended map limits](https://wiki.svencoop.com/Change_log/5.0#Game_engine)

Updated stereo senders include physical leaning and crouching in their hand offsets. In-range positions at the edge of the server’s pose radius are rounded inward when ordinary rounding would put them outside the radius. If one controller loses tracking while the other keeps sending, the observer blends that arm back to the stock animation over 110 ms. If no pose packets arrive, the pose expires after 350 ms. A wrist that resumes tracking blends back in over 85 ms. A second tracking loss during that blend starts from the wrist’s current blend weight. The head also recovers over 85 ms after a stream timeout. Fresh updates during recovery keep the original recovery deadline. The elbow rotates around the shoulder-to-wrist line during the transition, even when the stock and tracked bends oppose each other. Both arm segments keep their original lengths. The observer keeps wrist roll continuous when a recovering controller crosses 180°. Full wrist rotations already include roll and use the legacy twist only while changing between pose formats.

The observer normally interpolates new wrist and head poses over 85 ms. When two consecutive packets arrive at least 125 ms apart, the viewer can spread the motion over up to 200 ms to reduce pauses on busy relays. A return to the usual packet rate restores the 85 ms interval. Tracking timeout and recovery use their own timing.

When a sender opens a menu, loses OpenXR focus, or becomes inactive or spectates in Sven, the client asks the plugin to clear the visible pose. While paused, the client can queue the stop twice to tolerate packet loss. If Sven refuses to queue a stop, the slot stays pending and the client retries after 125 ms while the last pose could still be visible. A fresh pose submitted to the engine replaces the pending stop and continues the same stream. The retry stays pending across a brief resume until the engine queues a fresh pose or the last pose expires. Older plugins and poses that miss both stop commands use the normal expiry.

Turning off `svenvr_pose_share` stops new poses immediately. The client queues a reliable stop for a recent pose and falls back to the unreliable queue if needed. If both queues refuse it, the client retries every 250 ms until the existing pose expires or Sven accepts the stop. A refused viewer unsubscribe also retries on the original connection. Disconnecting, signing on again, or re-enabling sharing cancels pending retries. A stop that reaches the server ahead of a queued pose blocks that pose during the 75 ms update interval, including when the relay has yet to receive its first sample or the previous pose has already expired.

Update the sender, server plugin, and observer to see full wrist rotation from both grip poses. Pitch, yaw and roll turn the hand and its attached bones around the solved wrist. The forearm and upper arm retain their lengths. Older versions continue to use their supported pose format, including the earlier wrist-twist format. While the current format is confirmed, the sender refreshes only that capability. An updated plugin replies reliably over the game connection. If replies expire, the client resumes probing the earlier formats so it can recover after the server changes plugin versions.

Update the sender, plugin, and observer to see head pitch and roll as well as yaw. The observer limits the motion and rotates the head and its descendants around the stock neck pivot. The head can keep moving when both controllers lose tracking and blends back to the stock animation when headset poses stop. Older senders and servers continue to provide heading-only motion.

With the updated plugin and observer, a disconnect clears that player's pose immediately. The observer rejects delayed packets from the old connection, even when a new player takes the same slot. Death and respawn also clear the queued pose. If the relay sent a pose since the last reset, it reliably tells that viewer to restore stock animation and reject late poses from the previous life. A disconnect notice goes to viewers the relay previously sent that player's pose to. The next valid pose can resume IK on the same connection. Older observers retain the usual pose timeout. [Sven player disconnect hook](https://wiki.svencoop.com/Hooks)

The beam overlay remains available through `cmd .svenvrwatch 1` for clients without the mod. After a plugin reload, those clients can subscribe again on a map that already loaded the overlay sprite. When installing the plugin during a running map, change maps once to load the sprite before subscribing. The player-model mode preserves the stock lower body and gameplay state. Held Studio models can follow matching upper-arm, forearm, wrist, and head bones. This carries meshes such as the Egon’s forearm-mounted gun along with the hand gesture while preserving the held rig’s own joint lengths. Models without matching joints use stock animation. Held-model behavior still needs in-game verification across the weapon roster.

The player-model relay treats solid glass as transparent for its line-of-sight check, so a nearby teammate stays animated through a window. If a tracked teammate goes behind solid cover or out of range, the relay sends viewers with active IK a single reliable reset. During a gap in tracking updates, it rechecks the last delivered pose as long as it may still be visible. Those checks never resend an old pose. The affected viewer returns to stock animation until a newer visible pose reaches them. Other viewers continue independently. [Sven’s trace API](https://sven-coop.github.io/CUtility) · [Glass trace options](https://sven-coop.github.io/IGNORE_GLASS)

## Verification

On either client, run `svenvr_pose_status` in Sven’s console to check the endpoint, sender and viewer. `endpoint matched` means the current connection matches the configured server. `relay capability 4` means a recent reply confirmed full wrist support. A zero means the client has no current capability reply. `Viewer requested` means the client sent a subscription request. `Viewer confirmed` means the current relay acknowledged that subscription, even if no player is sending poses yet. `wrist samples applied` counts distinct pose samples for which the viewer solved at least one tracked wrist. The left and right counts show which wrists reached the player model. Both eyes share those counts. The lines below the totals report received samples, applied wrists, maximum arm-length change, and each wrist’s vertical range relative to its rendered shoulder for each player slot and server userid. Counters and ranges for a slot start fresh when another player takes it. A wrist fading after tracking loss adds no samples or height changes to that hand.

For a live two-player check, face each other on a server with the pose plugin and stand still while you wave. Run `svenvr_pose_status` on the observer before the first wave and again after waving with each hand. On your partner’s player line, check that the received and applied wrist counts rise and that `wrist height range` grows for the waved hand. `max arm length delta` shows the largest absolute change in an observed player model’s upper-arm or forearm length compared with its stock animated length. Verify that it stays close to zero as each hand moves. Swap roles and repeat. Counters reset on map changes and reconnects. If received poses increase while applied wrists do not, check the sender’s hand tracking and whether the observer can see a compatible player model.

A smoke test on a stock Sven 5.26 LAN dedicated server forwarded a synthetic wave to a second game client. The observer logged application of the pose to the remote player’s Studio mesh.

The `pose_console` test loads the built Linux adapter and uses stand-ins for Sven’s engine callbacks. It checks command registration, opt-in, disconnect and explicit opt-out. It verifies that opt-out uses the reliable command queue, falls back to the unreliable queue when refused, and prevents further pose packets.

The `avatar_loopback` test runs the current client sender and observer over real UDP loopback with a test relay and synthetic Studio skeleton. It verifies wrist motion, head pitch, fixed arm lengths, restoration of stock animation after a timeout, and rejection of late packets even after the pose has expired. It also checks gradual recovery, a second tracking loss during recovery, a death and respawn, sequence wraparound, and reuse of a disconnected player’s slot. Run it through the repository’s GPU-isolated test runner.

```sh
./scripts/run-isolated-test.sh -- "$PWD/build-linux/avatar_subscription_test" --loopback
```

The same test applies a 50 ms delay on each network leg with jitter, delays one pose so it arrives out of order, and drops the first sample of the second wave. Under that fixture clock, the wrist visibly rose after 125 ms and 200 ms, respectively. Both arms kept their stock lengths throughout and returned to stock animation after the stream stopped. These timings characterize the client path under controlled input. The `avatar_steam_peer` variant simulates Sven reporting a Steam peer and runs the same wave over the fixture’s private UDP bridge. Authenticated Steam relay traffic still needs live verification.

The stock Sven 5.26 dedicated server ran a budget fixture with 31 synthetic senders and one viewer. With maximum-length user IDs, the busiest compact tick used 848 bytes and the longest wait between a sender’s turns was 100 ms. The decimal-format run used up to 824 bytes per tick and had a 200 ms gap. The scheduled relay forwarded 24 poses to current and legacy viewers. The fixture uses Sven’s command tokenizer, the production pose parser, and the real connection user ID of a stock server bot. It also checks that the server rejects an overreach sample and blocks an immediate retry. The test replays the current viewer’s compact payloads through UDP loopback and the client’s Studio hook. It checks three ordered poses, then tests a 20-sample wave with 50 ms on each leg, jitter, one dropped sample and one reordered sample. It verifies both wrist peaks, unchanged arm and held-model segment lengths, and recovery when the stream stops. The server kills the sender while its final raised pose is queued. Replaying the death reset restores the observer’s stock animation and rejects a delayed pose from the previous life. The fixture then issues `as_reloadplugin SvenVR` with the bots still connected and replays the replacement subscription and its first full-wrist pose. Build the Linux tests and run the [isolated dedicated-server test](../tests/run-stock-relay.sh).

```sh
./scripts/run-isolated-test.sh -- bash "$PWD/tests/run-stock-relay.sh" "/path/to/Sven Co-op"
```

Pass `--same-map` to the isolated stock-relay script to restart the current map during the test. The UDP observer simulates the new sign-on with the same connection and map name, verifies old poses are rejected, and resumes tracking on a new subscription.

Pass `--pose-server-archive /absolute/path/to/svenvr-pose-server.tar.gz` to test a packaged relay. The fixture stages its script and adds its plugin entry to the private copy of Sven’s plugin list, preserving the existing entries.

Pass `--client-archive /absolute/path/to/svenvr-linux-i386.tar.gz` to make the Linux UDP observer load the packaged adapter. Build the `avatar_adapter_test` target with the native renderer enabled. The fixture verifies which shared library the observer will load before starting the server.

After reload, the fixture kicks the sender through Sven’s server console while the replacement waits for the same player slot. The server sends a reliable retirement message and relays the replacement’s first full-wrist pose under a new user ID. The observer replay injects the former player’s last packet both before and after the replacement pose. It checks that the original animation returns at disconnect, the replacement moves only in response to their own packet, and the arm lengths stay fixed.

After the map changes, the fixture uses the stock server’s command parser to send a complete pose, a left-hand-only pose, a head-only pose, and a complete pose again. The observer replays those messages and checks that only the missing hand fades when tracking is lost on one side, head tracking continues when both hands are absent, and both hands return without stretching their arms.

If OpenXR loses headset orientation tracking or supplies no renderable frame, the sender requests a pose reset even if Sven builds no movement command. When orientation returns before position tracking, sharing resumes with the head only. Each wrist returns as its tracked pose becomes available.

The server also watches the stock position of players whose poses may still be visible. A discontinuous position jump clears the queued sample and sends the same reliable reset used at death. If the stock entity jumps before the reset reaches the observer, the observer clears the cached pose and uses stock animation until it receives a newer pose. Ordinary movement has a time-based allowance between position checks. Short teleports inside that allowance use the normal pose update and expiry rules. If a reset or slot reuse arrives between eye passes, the observer uses stock animation for the remaining passes and applies the fresh pose on the next frame. The stock fixture checks small movement and a 512-unit reposition, then replays the reset ahead of a delayed pose and a fresh wrist update. [Sven teleport behavior](https://wiki.svencoop.com/Trigger_teleport)

The same relay fixture supports the stock Windows Sven 5.26 dedicated server under Wine. The default replay uses the Linux UDP and Studio observer. Supply the optional extra library directory if that Linux test binary needs additional 32-bit libraries. [Sven server command API](https://sven-coop.github.io/CEngineFuncs)

```sh
./scripts/run-isolated-test.sh --x11 -- bash "$PWD/tests/run-stock-relay.sh" --windows "/path/to/Windows Sven Co-op"
```

To replay the captured packets through the Win32 build of the Studio observer, build `avatar_subscription_test` in your configured Windows adapter build and pass its executable to `--wine-observer`. You can stage the Windows depot and the shared game files in the same temporary directory.

```sh
cmake --build build-win32 --target avatar_subscription_test
./scripts/run-isolated-test.sh --x11 -- bash "$PWD/tests/run-stock-relay.sh" \
  --windows-depot "/path/to/depot_225842" \
  --wine-observer "$PWD/build-win32/avatar_subscription_test.exe" \
  --full-roster "/path/to/Sven Co-op"
```

For the Linux server with the Win32 observer, use the same private X11 runner and omit `--windows-depot`. Keep `--wine-observer` to select the Win32 replay.

The initial wave is also replayed against Gordon with the Egon, Barney with dual Uzis, and Gina with the crossbow. The fixture starts from the installed player and weapon reference poses and reproduces the stock renderer’s bone merge. It checks that the player and weapon geometry moves, every bone transform stays rigid, and every parent-to-child length is preserved. The server’s death reset restores the original player and weapon matrices exactly. The fixture reads the models from the local game installation.

Pass `--full-roster` to replay the wave against every installed base-game player rig and every arm- or head-attached `p_*.mdl`. Each player is paired with the crowbar, and each held model is paired with Gordon. The test checks each rig’s joint lengths, vertex motion and stock-pose restoration. The two headcrab models also follow the head during a head-only sample while both arms retain their stock poses.

To verify the engine message fields on Linux, capture a simulated Monado wave using the README’s `SVENVR_PROBE_POSE_WAVE` command and pass `--engine-messages` to the relay step. Use a matching Sven Metamod i386 library and its source checkout.

```sh
bash "$SVENVR_TEST_ROOT/tests/run-stock-relay.sh" --full-roster \
  --monado-wave "$PWD/wave.txt" \
  --engine-messages /path/to/metamod.so /path/to/metamod-source \
  "/path/to/Sven Co-op" /path/to/32-bit-libraries
```

The temporary Metamod hook observes the stock engine’s `TextMsg` calls. It checks that the sender receives a reliable capability reply, the observer receives its subscription acknowledgement and six unreliable poses, and the final reset uses reliable delivery. The UDP observer replays each captured `TextMsg` payload, including its leading type byte and terminator, through the client’s message handler and Studio renderer. The hook runs on a LAN server with fixture bots. Steam-authenticated game-client delivery remains a separate check.

Pass `--crowd` to run the stock server with 32 bots in the same visible area. Each bot submits 20 compact poses and subscribes to the other 31. The fixture checks all 992 sender-viewer pairs, measures the longest gap between relayed updates to a viewer, and checks the 896-byte budget for each viewer on each tick. It replays two viewers’ streams through separate Studio observers over UDP loopback. Both viewers see each other wave and can track 30 other players at fixed arm lengths. Each observer rejects packets from the other viewer's subscription, and all models return to stock animation after the poses expire. On Linux, add `--engine-messages` to compare the captured pose bytes and recipients with Sven’s engine message calls.

```sh
./scripts/run-isolated-test.sh -- bash "$PWD/tests/run-stock-relay.sh" --crowd "/path/to/Sven Co-op"
```

For the Windows server under Wine, use the private X11 runner and pass `--windows --crowd` to the test script. You can also substitute `--crowd` for `--full-roster` in the Windows depot example. The bot run exercises server scheduling and delivery to the send API. Authenticated gameplay is needed to measure delivery through Sven’s game connection to remote clients.

Server frame time, traffic overhead, and delivery to an authenticated client
still need a full live match.

The loopback fixture verifies the client pose path. Live two-client verification of the latest protocol on an authenticated Steam session remains open.
