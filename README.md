# Sven Co-op VR

Experimental OpenXR adapter for the stock Sven Co-op 5.26 client. The Linux build can show Sven in a head-relative OpenXR panel. The adapter defines tracked aim and grip actions for both controllers and a dominant-hand pointer for the panel. The gameplay stereo path is experimental and opt-in.

| Target | Status |
| --- | --- |
| Linux i386 | Built and tested with simulated OpenXR in the real client. The game submitted the panel. Separate stereo eye passes ran in the stock game on a local LAN with simulated OpenXR and the PipeWire audio profile. Hardware controller behavior still needs validation. |
| Windows x86 | The shared WGL, controller and foveation code cross-compiles. Windows game integration and runtime tests are pending. |
| Steam Frame controllers | Native left and right profiles are declared with Valve’s paths. Oculus Touch is the fallback. Device validation is pending. |
| Steam Frame standalone | On-device boot and Vulkan rendering are pending. The current OpenGL path provides no foveation. |
| Co-op | The adapter uses Sven’s standard movement command structure. An optional Sven server plugin drives both arms of supported player models on a modded Linux observer. The arm motion and pose timeout were verified with a synthetic wave on a LAN dedicated server. A stock local dedicated server accepted the VR client. Internet server compatibility still needs testing. |

## Build and launch the Linux prototype

Use a 32-bit C toolchain and matching OpenXR loader, OpenGL/GLX, SDL2 and X11 development libraries. Use a runtime that can service a 32-bit OpenXR application with OpenGL. With multilib packages installed, set the CMake and pkg-config paths to select your distribution’s 32-bit libraries.

```sh
cmake -S . -B build-linux -G Ninja \
  -DCMAKE_C_FLAGS=-m32 -DCMAKE_SHARED_LINKER_FLAGS=-m32
cmake --build build-linux
ctest --test-dir build-linux --output-on-failure
```

With Steam and an OpenXR runtime running, launch from a separate local copy of your game installation.

```sh
./scripts/launch-linux.sh "/path/to/Sven Co-op copy" -windowed -w 1280 -h 720
```

The launcher checks the hashes of the game client and renderer before loading the adapter. Use the dominant controller to point at the panel and press its trigger for a click. Use the left View or right Menu button on Steam Frame to send Escape. A press of both thumbsticks also sends Escape. The pointer and button mappings still need testing on hardware.

The default controls are right-handed with 30° snap turning and body-relative movement. Set `SVENVR_HANDEDNESS=left` to swap the dominant hand, `SVENVR_TURN=smooth` for smooth turning, or `SVENVR_MOVE_DIRECTION=head` or `hand` to choose the movement reference. Enter `svenvr_recenter` in the game console to reset the calibrated position and heading.

On PipeWire systems where FMOD crashes while enumerating audio devices, install the 32-bit PipeWire ALSA module and launch with `SVENVR_AUDIO=pipewire`. This selects the PipeWire PCM for Sven and keeps normal audio mixing.

Set `SVENVR_TRACE=1` for renderer diagnostics. Set `SVENVR_STEREO=1` only when testing the experimental two-view path locally. If the game does not complete both passes, the adapter uses the panel.

## Optional multiplayer pose server

See the [server setup](server/README.md) for the built-in AngelScript plugin, sender configuration, and viewer opt-in.

## Build the Windows OpenXR core

With a 32-bit OpenXR SDK and Visual Studio, configure CMake for `Win32`. Set `OpenXR_DIR` to the SDK’s 32-bit CMake package if it is outside the default search paths.

```powershell
cmake -S . -B build-win32 -A Win32
cmake --build build-win32 --config Release
```

This builds the WGL static library. A separate game adapter must connect it to the Windows game’s real render and client callbacks.

## Steam Frame engineering notes

Valve documents a native OpenXR interaction profile and Touch emulation for the controllers. The adapter requests Valve’s profile only when the runtime advertises it. [Steam Frame input](https://partner.steamgames.com/doc/steamhardware/steamframe/input)

Valve documents FEX for x86 executables and Proton with FEX for Windows games. An on-device run must prove that the 32-bit game can use the headset runtime. Valve recommends Linux ARM64 or Android 10 for custom engine builds. The stock game supplies x86 binaries. [Standalone compatibility](https://partner.steamgames.com/doc/steamhardware/steamframe/compatibility) · [Custom engines](https://partner.steamgames.com/doc/steamhardware/steamframe/engines/custom)

The foveation code checks the OpenXR extensions, queries eye-tracked foveation support, and can fall back to a fixed profile. When Vulkan development libraries are present, CMake also builds `svenvr_vulkan_foveation`. This component creates the foveated swapchain, applies the profile and retrieves the runtime’s density images. Configure with `-DSVENVR_BUILD_DESKTOP=OFF` to build and test these components without the i386 desktop target. The remaining renderer work is to render Sven’s eye passes through a Vulkan path that consumes the runtime’s fragment-density attachments. Copying the finished OpenGL frames cannot reduce the cost of rendering the world. [Valve’s foveation guidance](https://partner.steamgames.com/doc/steamhardware/steamframe/engines/custom#foveated_rendering)

See [the implementation plan](MODDING_PLAN.md) for the Lambda1VR feature targets, stock-server interoperability, and the planned optional server component.
