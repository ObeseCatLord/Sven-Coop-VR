cmake_minimum_required(VERSION 3.20)
project(SvenVR LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

option(SVENVR_BUILD_DESKTOP "Build the x86 desktop OpenXR components" ON)
set(SVENVR_STOCK_SDL_DLL "" CACHE FILEPATH "SDL2.dll from the Sven Co-op 5.26 Windows depot")
find_package(OpenXR CONFIG REQUIRED)

if(SVENVR_BUILD_DESKTOP)
  if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "The stock Sven Co-op 5.26 client needs a 32-bit build")
  endif()
  find_package(OpenGL REQUIRED)
  set(desktop_sources src/desktop_adapter.c src/locomotion.c src/menu_panel.c src/avatar.c
    src/avatar_ik.c src/pose_net.c src/session.c src/controls.c src/foveation.c src/eye_mask.c)
  if(WIN32)
    add_library(svenvr_wgl STATIC src/session.c src/controls.c src/foveation.c src/eye_mask.c)
    target_link_libraries(svenvr_wgl PUBLIC OpenXR::openxr_loader OpenGL::GL d3d11 dxgi dxguid)
    if(SVENVR_STOCK_SDL_DLL)
      if(NOT MINGW)
        message(FATAL_ERROR "The Windows game adapter currently builds with MinGW")
      endif()
      find_package(Python3 REQUIRED COMPONENTS Interpreter)
      find_package(SDL2 REQUIRED CONFIG)
      set(proxy_dir "${CMAKE_CURRENT_BINARY_DIR}")
      set(proxy_def "${proxy_dir}/svenvr-sdl2.def")
      set(stock_imports "${proxy_dir}/libsvenvr-stock-sdl2.a")
      set(xr_imports "${proxy_dir}/libsvenvr-openxr.a")
      add_custom_command(OUTPUT "${proxy_def}" "${stock_imports}"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/windows-sdl-proxy.py"
          "${CMAKE_OBJDUMP}" "${CMAKE_DLLTOOL}" "${SVENVR_STOCK_SDL_DLL}" "${proxy_dir}"
        DEPENDS "${SVENVR_STOCK_SDL_DLL}" scripts/windows-sdl-proxy.py VERBATIM)
      add_custom_command(OUTPUT "${xr_imports}"
        COMMAND "${CMAKE_DLLTOOL}" --kill-at -d "${CMAKE_CURRENT_SOURCE_DIR}/src/openxr-win32.def"
          -l "${xr_imports}"
        DEPENDS src/openxr-win32.def VERBATIM)
      add_library(svenvr_win SHARED src/windows_adapter.c ${desktop_sources} "${proxy_def}")
      add_custom_target(svenvr_win_imports DEPENDS "${stock_imports}" "${xr_imports}")
      add_dependencies(svenvr_win svenvr_win_imports)
      set_target_properties(svenvr_win PROPERTIES PREFIX "" OUTPUT_NAME SDL2)
      target_include_directories(svenvr_win PRIVATE
        "$<TARGET_PROPERTY:SDL2::SDL2,INTERFACE_INCLUDE_DIRECTORIES>"
        "$<TARGET_PROPERTY:OpenXR::openxr_loader,INTERFACE_INCLUDE_DIRECTORIES>")
      target_link_options(svenvr_win PRIVATE -static-libgcc)
      target_link_libraries(svenvr_win PRIVATE "${stock_imports}" "${xr_imports}"
        OpenGL::GL ws2_32 d3d11 dxgi dxguid)
    endif()
  else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SDL REQUIRED IMPORTED_TARGET sdl2)
    find_package(X11 REQUIRED)
    add_library(svenvr SHARED src/linux_adapter.c ${desktop_sources})
    target_link_libraries(svenvr PRIVATE OpenXR::openxr_loader OpenGL::GL OpenGL::GLX
      X11::X11 PkgConfig::SDL m dl)
  endif()
endif()

include(CTest)
if(BUILD_TESTING AND NOT WIN32)
  add_executable(foveation_caps_test tests/foveation_caps.c src/foveation.c)
  target_include_directories(foveation_caps_test PRIVATE src)
  target_link_libraries(foveation_caps_test PRIVATE OpenXR::openxr_loader)
  add_test(NAME foveation_caps COMMAND foveation_caps_test)

  add_executable(frame_bindings_test tests/frame_bindings.c src/controls.c)
  target_include_directories(frame_bindings_test PRIVATE src)
  target_link_libraries(frame_bindings_test PRIVATE OpenXR::openxr_loader m)
  add_test(NAME frame_bindings COMMAND frame_bindings_test)

  add_executable(pose_net_test tests/pose_net.c src/pose_net.c)
  target_include_directories(pose_net_test PRIVATE src)
  target_link_libraries(pose_net_test PRIVATE m)
  add_test(NAME pose_net COMMAND pose_net_test)

  add_executable(avatar_ik_test tests/avatar_ik.c src/avatar_ik.c)
  target_include_directories(avatar_ik_test PRIVATE src)
  target_link_libraries(avatar_ik_test PRIVATE m)
  add_test(NAME avatar_ik COMMAND avatar_ik_test)
  if(SVENVR_BUILD_DESKTOP)
    add_executable(avatar_subscription_test tests/avatar_subscription.c src/avatar.c src/avatar_ik.c)
    target_include_directories(avatar_subscription_test PRIVATE src)
    target_link_libraries(avatar_subscription_test PRIVATE PkgConfig::SDL m)
    add_test(NAME avatar_subscription COMMAND avatar_subscription_test)

    # The software GL probe runs separately under the private Xvfb sandbox.
    add_executable(eye_mask_gl_probe tests/eye_mask_gl.c src/eye_mask.c)
    target_include_directories(eye_mask_gl_probe PRIVATE src)
    target_link_libraries(eye_mask_gl_probe PRIVATE PkgConfig::SDL OpenGL::GL)
  endif()

  add_executable(locomotion_test tests/locomotion.c src/locomotion.c)
  target_include_directories(locomotion_test PRIVATE src)
  target_link_libraries(locomotion_test PRIVATE m)
  add_test(NAME locomotion COMMAND locomotion_test)

  add_executable(menu_panel_test tests/menu_panel.c src/menu_panel.c)
  target_include_directories(menu_panel_test PRIVATE src)
  target_link_libraries(menu_panel_test PRIVATE m)
  add_test(NAME menu_panel COMMAND menu_panel_test)
endif()

find_package(Vulkan QUIET)
if(Vulkan_FOUND)
  add_library(svenvr_vulkan_foveation STATIC src/vulkan_foveation.c
    src/vulkan_eye_targets.c src/foveation.c)
  target_include_directories(svenvr_vulkan_foveation PUBLIC src ${Vulkan_INCLUDE_DIRS})
  target_link_libraries(svenvr_vulkan_foveation PUBLIC OpenXR::openxr_loader Vulkan::Vulkan)
  if(BUILD_TESTING AND NOT WIN32)
    add_executable(vulkan_foveation_test tests/vulkan_foveation.c)
    target_link_libraries(vulkan_foveation_test PRIVATE svenvr_vulkan_foveation)
    add_test(NAME vulkan_foveation_swapchain COMMAND vulkan_foveation_test)
    add_executable(vulkan_eye_targets_test tests/vulkan_eye_targets.c)
    target_link_libraries(vulkan_eye_targets_test PRIVATE svenvr_vulkan_foveation)
    add_test(NAME vulkan_eye_targets COMMAND vulkan_eye_targets_test)
  endif()
endif()
