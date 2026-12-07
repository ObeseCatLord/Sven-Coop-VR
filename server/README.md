# SvenVR pose server

This optional Sven Co-op 5.26 AngelScript plugin receives opt-in tracked hand positions over Sven’s game connection. The server derives the player identity from that connection. It bounds the hand offsets and submission rate, solves a two-segment arm for each tracked hand, and sends cosmetic beam overlays to opted-in nearby viewers with line of sight. This is a networked IK overlay. The original player model animation still runs.

Copy `poses.as` into `svencoop/scripts/plugins/SvenVR/` on the server. Add the inner plugin entry in `svenvr_plugins.txt` to the server’s active plugin list, usually `svencoop/default_plugins.txt`. Keep the existing entries. Restart or reload plugins and change maps so the stock beam sprite is precached. [Sven plugin installation](https://wiki.svencoop.com/Running_Scripts#Plugins)

Run the Linux VR client with experimental stereo and the server’s IPv4 address and game port. For example, for a local test server:

```sh
SVENVR_STEREO=1 SVENVR_POSE_SERVER=127.0.0.1:27037 \
  ./scripts/launch-linux.sh "/path/to/Sven Co-op copy" +connect 127.0.0.1:27037
```

In the observer’s game console, enter `cmd .svenvrwatch 1` and close the menu. Any Sven 5.26 client can opt in. Use `cmd .svenvrwatch 0` to stop viewing. The observer opts in again after a map change. The sender transmits only when connected to the configured endpoint and has valid tracked hands. A lost sample expires visually in a tenth of a second.
