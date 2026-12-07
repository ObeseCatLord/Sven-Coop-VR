cmake_minimum_required(VERSION 3.20)
project(SvenVR LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "The stock Sven Co-op 5.26 client needs a 32-bit build")
endif()

find_package(OpenXR CONFIG REQUIRED)
find_package(OpenGL REQUIRED)

if(WIN32)
  # Compile the common OpenXR backend with WGL. The stock Windows client
  # adapter is a separate ABI integration.
  add_library(svenvr_wgl STATIC src/session.c src/controls.c src/foveation.c)
  target_link_libraries(svenvr_wgl PUBLIC OpenXR::openxr_loader OpenGL::GL)
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL REQUIRED IMPORTED_TARGET sdl2)
  find_package(X11 REQUIRED)
  add_library(svenvr SHARED src/linux_adapter.c src/session.c src/controls.c src/foveation.c)
  target_link_libraries(svenvr PRIVATE OpenXR::openxr_loader OpenGL::GL OpenGL::GLX
    X11::X11 PkgConfig::SDL m dl)
endif()

include(CTest)
if(BUILD_TESTING AND NOT WIN32)
  add_executable(foveation_caps_test tests/foveation_caps.c src/foveation.c)
  target_include_directories(foveation_caps_test PRIVATE src)
  target_link_libraries(foveation_caps_test PRIVATE OpenXR::openxr_loader)
  add_test(NAME foveation_caps COMMAND foveation_caps_test)

  add_executable(frame_bindings_test tests/frame_bindings.c src/controls.c)
  target_include_directories(frame_bindings_test PRIVATE src)
  target_link_libraries(frame_bindings_test PRIVATE OpenXR::openxr_loader)
  add_test(NAME frame_bindings COMMAND frame_bindings_test)
endif()
