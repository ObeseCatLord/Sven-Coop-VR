cmake_minimum_required(VERSION 3.20)
project(SvenVRServer LANGUAGES CXX)

set(SVENVR_METAMOD_SOURCE "" CACHE PATH "Sven Metamod checkout")
set(sdk "${SVENVR_METAMOD_SOURCE}/include")
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4 OR NOT EXISTS "${sdk}/meta_api.h")
  message(FATAL_ERROR "Use a 32-bit compiler and set SVENVR_METAMOD_SOURCE to the Sven Metamod checkout")
endif()

add_library(svenvr_throw MODULE grenade.cpp)
set_target_properties(svenvr_throw PROPERTIES PREFIX "" CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON)
target_include_directories(svenvr_throw PRIVATE ../src)
target_include_directories(svenvr_throw SYSTEM PRIVATE "${sdk}" "${sdk}/HLSDK/common"
  "${sdk}/HLSDK/dlls" "${sdk}/HLSDK/engine" "${sdk}/HLSDK/pm_shared")
if(MINGW)
  target_link_options(svenvr_throw PRIVATE -Wl,--kill-at -static)
endif()
install(TARGETS svenvr_throw LIBRARY DESTINATION addons/metamod/dlls
  RUNTIME DESTINATION addons/metamod/dlls)
