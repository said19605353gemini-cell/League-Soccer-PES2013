cmake_minimum_required(VERSION 3.14)
if(POLICY CMP0091)
  cmake_policy(SET CMP0091 NEW)
endif()
if(NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM)
  set(CMAKE_POLICY_VERSION_MINIMUM 3.5 CACHE STRING "Allow older FetchContent subprojects on CMake 4.x" FORCE)
endif()

set(PACKAGE GameplayFootball)

set(VERSION_MAJOR 0)
set(VERSION_MINOR 8)
set(VERSION_PATCH 12)
set(VERSION ${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH})

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/CMakeModules")

project(GameplayFootball VERSION ${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH} LANGUAGES C CXX)
if(APPLE)
  enable_language(OBJCXX)
endif()
include(CTest)
option(GAMEPLAYFOOTBALL_BUILD_GAME "Build the SDL/OpenGL game executable and runtime libraries." ON)
option(GAMEPLAYFOOTBALL_BUILD_CONFIG_TOOL "Build standalone Windows config.exe utility." OFF)
option(GAMEPLAYFOOTBALL_BUILD_DOCS "Generate API documentation with Doxygen (requires doxygen)." OFF)
option(GAMEPLAYFOOTBALL_STATIC_CRT "Use static MSVC runtime (/MT, /MTd) on Windows." OFF)
option(GAMEPLAYFOOTBALL_USE_SOKOL_GFX "Enable cross-platform sokol_gfx renderer backend." ON)
option(GAMEPLAYFOOTBALL_USE_RMLUI "Enable cross-platform RmlUi + sokol_gfx UI engine." ON)
option(GAMEPLAYFOOTBALL_USE_WEBRTC "Enable cross-platform WebRTC DataChannel P2P (libdatachannel)." ON)
option(GAMEPLAYFOOTBALL_USE_MBEDTLS "Build libdatachannel with MbedTLS instead of OpenSSL via FetchContent." OFF)
if(UNIX AND NOT APPLE AND NOT ANDROID AND NOT EMSCRIPTEN)
  set(_GF_DEFAULT_CURL ON)
else()
  set(_GF_DEFAULT_CURL OFF)
endif()
option(GAMEPLAYFOOTBALL_USE_CURL "Enable libcurl HTTPS client (Linux default; Win/Mac/Android/Web use native OS HTTP)." ${_GF_DEFAULT_CURL})
option(GAMEPLAYFOOTBALL_ANDROID_LITE "Build ultra-lightweight Android Lite edition (Online + Match only, max FPS)." OFF)
if(GAMEPLAYFOOTBALL_ANDROID_LITE)
  add_compile_definitions(GF_ANDROID_LITE=1)
endif()
set(GAMEPLAYFOOTBALL_WEB_ASSETS_DIR "" CACHE PATH "Staged web assets dir for Emscripten preload")
if(EMSCRIPTEN)
  set(GAMEPLAYFOOTBALL_USE_CURL OFF CACHE BOOL "Emscripten uses emscripten_fetch" FORCE)
  set(GAMEPLAYFOOTBALL_USE_WEBRTC OFF CACHE BOOL "Emscripten uses browser RTCPeerConnection" FORCE)
  set(BUILD_TESTING OFF CACHE BOOL "Disable CTest binaries under Emscripten" FORCE)
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -pthread")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -pthread")
  add_compile_options(-pthread)
  add_link_options(-pthread)
endif()
if(MSVC AND (GAMEPLAYFOOTBALL_STATIC_CRT OR VCPKG_TARGET_TRIPLET MATCHES "static"))
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  set(GAMEPLAYFOOTBALL_STATIC_CRT ON CACHE BOOL "Use static MSVC runtime (/MT, /MTd) on Windows." FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Export compile commands for IDE/tooling support
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(UNIX)
   # The legacy engine keeps compatibility parameters in virtual interfaces
   # and dormant diagnostic calculations alongside active code. Keep the
   # broad GCC warning sets while excluding only those two known categories.
   set(GAMEPLAYFOOTBALL_LEGACY_UNUSED_WARNINGS
       "-Wno-unused-parameter -Wno-unused-variable")
   set(CMAKE_CXX_FLAGS_DEBUG
       "${CMAKE_CXX_FLAGS_DEBUG} -g -Wall -Wextra ${GAMEPLAYFOOTBALL_LEGACY_UNUSED_WARNINGS}")
   set(CMAKE_CXX_FLAGS_RELEASE
       "${CMAKE_CXX_FLAGS_RELEASE} -Wall -O3 ${GAMEPLAYFOOTBALL_LEGACY_UNUSED_WARNINGS}")
endif()

if(APPLE)
  list(APPEND CMAKE_PREFIX_PATH "/opt/homebrew" "/usr/local")
  add_compile_definitions(GL_SILENCE_DEPRECATION=1)
endif()

if(WIN32)
  add_compile_definitions(_WIN32_WINNT=0x0601 WINVER=0x0601)
endif()

if(MSVC)
  # SDL2_gfx and the Windows CRT both provide the standard M_PI compatibility
  # macro; their include order can produce C4005 even though the values match.
  # The original engine intentionally mixes float-based world/UI coordinates
  # with integer pixels, frame indices, and container sizes. MSVC reports those
  # established boundaries as C4244/C4267/C4305 throughout the legacy code.
  # Keep the useful warning set enabled while excluding these known, noisy
  # compatibility and conversion categories from Windows builds.
  add_compile_options(/MP /wd4005 /wd4244 /wd4267 /wd4305)
endif()

function(gf_pick_target out_var)
  foreach(candidate IN LISTS ARGN)
    if(TARGET ${candidate})
      set(${out_var} ${candidate} PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out_var} "" PARENT_SCOPE)
endfunction()

# Embedded single-file SQLite3 amalgamation (zero external sqlite3 package)
add_library(gf_sqlite3 STATIC
  "${PROJECT_SOURCE_DIR}/third_party/sqlite3/sqlite3.c"
  "${PROJECT_SOURCE_DIR}/third_party/sqlite3/sqlite3.h"
)
target_include_directories(gf_sqlite3 PUBLIC "${PROJECT_SOURCE_DIR}/third_party/sqlite3")
if(WIN32)
  target_compile_definitions(gf_sqlite3 PRIVATE SQLITE_THREADSAFE=1)
elseif(ANDROID)
  target_link_libraries(gf_sqlite3 PRIVATE ${CMAKE_DL_LIBS})
elseif(UNIX)
  target_link_libraries(gf_sqlite3 PRIVATE ${CMAKE_DL_LIBS} pthread)
endif()
add_library(SQLite::SQLite3 ALIAS gf_sqlite3)
set(SQLite3_INCLUDE_DIRS "${PROJECT_SOURCE_DIR}/third_party/sqlite3")

# Embedded single-file miniz compression library (zero external zlib package)
add_library(gf_miniz STATIC
  "${PROJECT_SOURCE_DIR}/third_party/miniz/miniz.c"
  "${PROJECT_SOURCE_DIR}/third_party/miniz/miniz.h"
)
target_include_directories(gf_miniz PUBLIC "${PROJECT_SOURCE_DIR}/third_party/miniz")
if(WIN32)
  add_compile_definitions(_WIN32_WINNT=0x0601 WINVER=0x0601)
endif()

if(MSVC)
  target_compile_options(gf_miniz PRIVATE /W0)
else()
  target_compile_options(gf_miniz PRIVATE -w)
endif()
set(MINIZ_INCLUDE_DIRS "${PROJECT_SOURCE_DIR}/third_party/miniz")

set(GF_BOOST_INCLUDE_DIRS "")
set(GF_SDL3_TARGET "")

# Cross-platform online transport (libcurl + WebRTC via libdatachannel)
set(GF_CURL_TARGET "")
if(GAMEPLAYFOOTBALL_USE_CURL)
  find_package(CURL REQUIRED)
  gf_pick_target(GF_CURL_TARGET CURL::libcurl CURL::libcurl_static CURL::libcurl_shared)
endif()

set(GF_WEBRTC_TARGET "")
if(GAMEPLAYFOOTBALL_USE_WEBRTC)
  if(GAMEPLAYFOOTBALL_USE_MBEDTLS)
    include(FetchContent)
    add_compile_definitions(MBEDTLS_SSL_DTLS_SRTP=1)
    set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
    set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
    set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
    set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
    set(_gf_fc_override "")
    if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.24")
      set(_gf_fc_override OVERRIDE_FIND_PACKAGE)
    endif()
    FetchContent_Declare(
      mbedtls
      GIT_REPOSITORY https://github.com/Mbed-TLS/mbedtls.git
      GIT_TAG v3.6.2
      GIT_SHALLOW TRUE
      ${_gf_fc_override}
    )
    FetchContent_MakeAvailable(mbedtls)
    if(TARGET mbedtls AND NOT TARGET MbedTLS::mbedtls)
      add_library(MbedTLS::mbedtls ALIAS mbedtls)
    endif()
    if(TARGET mbedcrypto AND NOT TARGET MbedTLS::mbedcrypto)
      add_library(MbedTLS::mbedcrypto ALIAS mbedcrypto)
    endif()
    if(TARGET mbedx509 AND NOT TARGET MbedTLS::mbedx509)
      add_library(MbedTLS::mbedx509 ALIAS mbedx509)
    endif()

    set(USE_MBEDTLS ON CACHE BOOL "" FORCE)
    set(USE_GNUTLS OFF CACHE BOOL "" FORCE)
    set(NO_MEDIA ON CACHE BOOL "" FORCE)
    set(NO_EXAMPLES ON CACHE BOOL "" FORCE)
    set(NO_TESTS ON CACHE BOOL "" FORCE)
    set(NO_WEBSOCKET OFF CACHE BOOL "" FORCE)
    set(_gf_prev_shared_libs "${BUILD_SHARED_LIBS}")
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
      libdatachannel
      GIT_REPOSITORY https://github.com/paullouisageneau/libdatachannel.git
      GIT_TAG v0.22.4
      GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(libdatachannel)
    if(DEFINED _gf_prev_shared_libs AND NOT "${_gf_prev_shared_libs}" STREQUAL "")
      set(BUILD_SHARED_LIBS "${_gf_prev_shared_libs}" CACHE BOOL "" FORCE)
    else()
      unset(BUILD_SHARED_LIBS CACHE)
    endif()
    gf_pick_target(GF_WEBRTC_TARGET datachannel-static datachannel LibDataChannel::LibDataChannelStatic LibDataChannel::LibDataChannel)
  else()
    find_package(LibDataChannel CONFIG REQUIRED)
    gf_pick_target(GF_WEBRTC_TARGET LibDataChannel::LibDataChannelStatic LibDataChannel::LibDataChannel)
  endif()
endif()

# Find required modern libraries
if(GAMEPLAYFOOTBALL_BUILD_GAME)
  if(EMSCRIPTEN OR IOS OR ANDROID)
    set(GF_GLAD_TARGET "")
    set(GLAD_INCLUDE_DIR "")
    if(ANDROID)
      set(GF_OPENGL_TARGET GLESv3)
    else()
      set(GF_OPENGL_TARGET "")
    endif()
    set(_GF_NEEDS_GLAD OFF)
    include(FetchContent)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    if(ANDROID)
      set(_gf_sdl_tag "release-3.4.22")
    else()
      set(_gf_sdl_tag "release-3.2.8")
    endif()
    FetchContent_Declare(
      SDL3
      GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
      GIT_TAG ${_gf_sdl_tag}
      GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(SDL3)
    gf_pick_target(GF_SDL3_TARGET SDL3::SDL3-static SDL3::SDL3)
    set(SDL3_INCLUDE_DIR "${sdl3_SOURCE_DIR}/include")
  else()
    set(_GF_NEEDS_GLAD OFF)
    if(UNIX AND NOT APPLE AND NOT ANDROID)
      set(_GF_NEEDS_GLAD ON)
    endif()
    if(_GF_NEEDS_GLAD)
      find_package(OpenGL REQUIRED)
      find_package(glad CONFIG REQUIRED)
      gf_pick_target(GF_GLAD_TARGET glad::glad)
    else()
      set(GF_GLAD_TARGET "")
    endif()
    find_package(SDL3 CONFIG REQUIRED)

    gf_pick_target(GF_SDL3_TARGET SDL3::SDL3-static SDL3::SDL3)
    if(ANDROID)
      set(GF_OPENGL_TARGET GLESv3)
    elseif(_GF_NEEDS_GLAD AND TARGET OpenGL::GL)
      gf_pick_target(GF_OPENGL_TARGET OpenGL::GL)
    else()
      set(GF_OPENGL_TARGET "")
    endif()
  endif()

  if(EMSCRIPTEN OR IOS OR ANDROID)
    set(STB_INCLUDE_DIR "${PROJECT_SOURCE_DIR}/third_party/include")
    set(MINIAUDIO_INCLUDE_DIR "${PROJECT_SOURCE_DIR}/third_party/include")
    set(SOKOL_INCLUDE_DIR "${PROJECT_SOURCE_DIR}/third_party/include")
    if(GAMEPLAYFOOTBALL_USE_SOKOL_GFX)
      add_compile_definitions(GF_USE_SOKOL_GFX=1)
    endif()
  else()
    if(EXISTS "${PROJECT_SOURCE_DIR}/third_party/include/stb_image.h")
      set(STB_INCLUDE_DIR "${PROJECT_SOURCE_DIR}/third_party/include" CACHE PATH "" FORCE)
    else()
      if(NOT STB_INCLUDE_DIR)
        unset(STB_INCLUDE_DIR CACHE)
      endif()
      find_path(STB_INCLUDE_DIR NAMES stb_image.h stb_truetype.h)
    endif()
    if(NOT SDL3_INCLUDE_DIR)
      unset(SDL3_INCLUDE_DIR CACHE)
    endif()
    find_path(SDL3_INCLUDE_DIR NAMES SDL3/SDL.h
      PATHS "${_VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include"
      NO_CMAKE_FIND_ROOT_PATH
    )
    if(NOT SDL3_INCLUDE_DIR)
      find_path(SDL3_INCLUDE_DIR NAMES SDL3/SDL.h)
    endif()
    if(_GF_NEEDS_GLAD)
      if(NOT GLAD_INCLUDE_DIR)
        unset(GLAD_INCLUDE_DIR CACHE)
      endif()
      find_path(GLAD_INCLUDE_DIR NAMES glad/glad.h
        PATHS "${_VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include"
        NO_CMAKE_FIND_ROOT_PATH
      )
      if(NOT GLAD_INCLUDE_DIR)
        find_path(GLAD_INCLUDE_DIR NAMES glad/glad.h)
      endif()
    else()
      set(GLAD_INCLUDE_DIR "")
    endif()
    if(EXISTS "${PROJECT_SOURCE_DIR}/third_party/include/miniaudio.h")
      set(MINIAUDIO_INCLUDE_DIR "${PROJECT_SOURCE_DIR}/third_party/include" CACHE PATH "" FORCE)
    else()
      if(NOT MINIAUDIO_INCLUDE_DIR)
        unset(MINIAUDIO_INCLUDE_DIR CACHE)
      endif()
      find_path(MINIAUDIO_INCLUDE_DIR NAMES miniaudio.h)
    endif()
    if(GAMEPLAYFOOTBALL_USE_SOKOL_GFX)
      if(EXISTS "${PROJECT_SOURCE_DIR}/third_party/include/sokol_gfx.h")
        set(SOKOL_INCLUDE_DIR "${PROJECT_SOURCE_DIR}/third_party/include" CACHE PATH "" FORCE)
      else()
        if(NOT SOKOL_INCLUDE_DIR)
          unset(SOKOL_INCLUDE_DIR CACHE)
        endif()
        find_path(SOKOL_INCLUDE_DIR NAMES sokol_gfx.h)
      endif()
      if(NOT SOKOL_INCLUDE_DIR)
        message(FATAL_ERROR "Could not locate sokol_gfx.h.")
      endif()
      add_compile_definitions(GF_USE_SOKOL_GFX=1)
    endif()
  endif()
  if(NOT SDL3_INCLUDE_DIR)
    message(FATAL_ERROR "Could not locate SDL3/SDL.h.")
  endif()
  if(_GF_NEEDS_GLAD AND NOT GLAD_INCLUDE_DIR)
    message(FATAL_ERROR "Could not locate glad/glad.h.")
  endif()
  if(NOT STB_INCLUDE_DIR)
    message(FATAL_ERROR "Could not locate stb headers (stb_image.h / stb_truetype.h).")
  endif()
  if(NOT MINIAUDIO_INCLUDE_DIR)
    message(FATAL_ERROR "Could not locate miniaudio.h.")
  endif()

  set(GF_RMLUI_TARGET "")
  set(RMLUI_INCLUDE_DIR "")
  if(GAMEPLAYFOOTBALL_USE_RMLUI)
    include(FetchContent)
    set(_gf_rml_prev_shared "${BUILD_SHARED_LIBS}")
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

    # Standalone FreeType (no zlib/bzip2/png/brotli/harfbuzz deps -> works cleanly on Win/Mac/Linux/Android/Web)
    set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
    set(_gf_fc_override "")
    if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.24")
      set(_gf_fc_override OVERRIDE_FIND_PACKAGE)
    endif()
    FetchContent_Declare(
      freetype
      GIT_REPOSITORY https://github.com/freetype/freetype.git
      GIT_TAG VER-2-13-3
      GIT_SHALLOW TRUE
      ${_gf_fc_override}
    )
    FetchContent_MakeAvailable(freetype)
    if(TARGET freetype AND NOT TARGET Freetype::Freetype)
      add_library(Freetype::Freetype ALIAS freetype)
    endif()
    set(FREETYPE_FOUND TRUE CACHE BOOL "" FORCE)
    set(FREETYPE_INCLUDE_DIRS "${freetype_SOURCE_DIR}/include" CACHE PATH "" FORCE)
    set(FREETYPE_LIBRARIES freetype CACHE STRING "" FORCE)
    if(TARGET freetype)
      if(MSVC)
        target_compile_options(freetype PRIVATE /W0)
      else()
        target_compile_options(freetype PRIVATE -w)
      endif()
    endif()

    # RmlUi 6.1 (HTML/CSS layout engine, custom sokol_gfx RenderInterface)
    set(RMLUI_BACKEND "auto" CACHE STRING "" FORCE)
    set(RMLUI_FONT_ENGINE "freetype" CACHE STRING "" FORCE)
    set(RMLUI_SVG_PLUGIN OFF CACHE BOOL "" FORCE)
    set(RMLUI_LOTTIE_PLUGIN OFF CACHE BOOL "" FORCE)
    set(RMLUI_LUA_BINDINGS OFF CACHE BOOL "" FORCE)
    set(RMLUI_SAMPLES OFF CACHE BOOL "" FORCE)
    set(RMLUI_TESTS OFF CACHE BOOL "" FORCE)
    set(RMLUI_TRACY_PROFILING OFF CACHE BOOL "" FORCE)
    set(RMLUI_THIRDPARTY_CONTAINERS ON CACHE BOOL "" FORCE)
    set(RMLUI_PRECOMPILED_HEADERS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
      rmlui
      GIT_REPOSITORY https://github.com/mikke89/RmlUi.git
      GIT_TAG 6.1
      GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(rmlui)

    if(DEFINED _gf_rml_prev_shared AND NOT "${_gf_rml_prev_shared}" STREQUAL "")
      set(BUILD_SHARED_LIBS "${_gf_rml_prev_shared}" CACHE BOOL "" FORCE)
    else()
      unset(BUILD_SHARED_LIBS CACHE)
    endif()

    gf_pick_target(GF_RMLUI_TARGET rmlui_core RmlUi::Core rmlui)
    if(NOT GF_RMLUI_TARGET)
      message(FATAL_ERROR "Could not locate RmlUi core library target.")
    endif()
    foreach(_rml_tgt IN ITEMS rmlui_core)
      if(TARGET ${_rml_tgt})
        target_compile_definitions(${_rml_tgt} PUBLIC RMLUI_STATIC_LIB)
        if(MSVC)
          target_compile_options(${_rml_tgt} PRIVATE /W0)
        else()
          target_compile_options(${_rml_tgt} PRIVATE -w)
        endif()
      endif()
    endforeach()
    set(RMLUI_INCLUDE_DIR "${rmlui_SOURCE_DIR}/Include")
    add_compile_definitions(GF_USE_RMLUI=1 RMLUI_STATIC_LIB=1)
  endif()
endif()

# Source files
include(sources.cmake)

# Helper function: apply common include dirs to an OBJECT library target
function(gf_target_includes tgt)
  target_include_directories(${tgt} PRIVATE
    ${PROJECT_SOURCE_DIR}/src
    ${OPENGL_INCLUDE_DIR}
    ${GLAD_INCLUDE_DIR}
    ${SDL3_INCLUDE_DIR}
    ${STB_INCLUDE_DIR}
    ${MINIAUDIO_INCLUDE_DIR}
    ${SOKOL_INCLUDE_DIR}
    ${SQLite3_INCLUDE_DIRS}
    ${MINIZ_INCLUDE_DIRS}
    ${RMLUI_INCLUDE_DIR}
  )
endfunction()

add_library(gf_mathlib STATIC
  src/base/log.cpp
  ${BASE_MATH_SOURCES}
  ${BASE_MATH_HEADERS})
target_include_directories(gf_mathlib PUBLIC
  ${PROJECT_SOURCE_DIR}/src
)

add_library(gf_ballphysicslib STATIC
  src/onthepitch/ballphysics.cpp
  src/onthepitch/ballphysics.hpp)
target_link_libraries(gf_ballphysicslib PUBLIC gf_mathlib)
target_include_directories(gf_ballphysicslib PUBLIC
  ${PROJECT_SOURCE_DIR}/src
)

message(STATUS "Online backend: Cross-platform WebRTC + Native HTTP + WebSocket Signaling")

add_library(gf_basisu STATIC
  "${PROJECT_SOURCE_DIR}/third_party/basisu/basisu_transcoder.cpp"
  "${PROJECT_SOURCE_DIR}/third_party/basisu/basisu_transcoder.h"
  "${PROJECT_SOURCE_DIR}/third_party/zstd/zstd.c"
  "${PROJECT_SOURCE_DIR}/third_party/zstd/zstd.h"
)
target_include_directories(gf_basisu PUBLIC
  "${PROJECT_SOURCE_DIR}/third_party/basisu"
  "${PROJECT_SOURCE_DIR}/third_party/zstd"
)
target_compile_definitions(gf_basisu PUBLIC
  BASISD_SUPPORT_KTX2=1
  BASISD_SUPPORT_KTX2_ZSTD=1
  BASISD_SUPPORT_PVRTC1=0
  BASISD_SUPPORT_PVRTC2=0
  BASISD_SUPPORT_FXT1=0
  BASISD_SUPPORT_ATC=0
)
if(WIN32)
  add_compile_definitions(_WIN32_WINNT=0x0601 WINVER=0x0601)
endif()

if(MSVC)
  target_compile_options(gf_basisu PRIVATE /W0)
else()
  target_compile_options(gf_basisu PRIVATE -w)
endif()

add_library(onlinelib STATIC
  ${ONLINE_SOURCES}
  ${ONLINE_HEADERS}
  $<$<BOOL:${APPLE}>:src/online/http_apple.mm>
)
target_include_directories(onlinelib PUBLIC
  ${PROJECT_SOURCE_DIR}/src
)
target_link_libraries(onlinelib PUBLIC gf_mathlib)
if(APPLE)
  target_link_libraries(onlinelib PUBLIC "-framework Foundation")
endif()
if(ANDROID AND SDL3_INCLUDE_DIR)
  target_include_directories(onlinelib PRIVATE ${SDL3_INCLUDE_DIR})
endif()
if(GF_CURL_TARGET)
  target_compile_definitions(onlinelib PUBLIC GF_USE_CURL=1)
  target_link_libraries(onlinelib PUBLIC ${GF_CURL_TARGET})
endif()
if(GF_WEBRTC_TARGET)
  target_compile_definitions(onlinelib PUBLIC GF_USE_WEBRTC=1)
  target_link_libraries(onlinelib PUBLIC ${GF_WEBRTC_TARGET})
endif()
if(WIN32)
  target_link_libraries(onlinelib PUBLIC ws2_32 crypt32 bcrypt iphlpapi normaliz)
  if(NOT GF_CURL_TARGET)
    target_link_libraries(onlinelib PUBLIC winhttp)
  endif()
endif()
if(UNIX AND NOT APPLE AND NOT ANDROID)
  target_link_libraries(onlinelib PUBLIC pthread)
endif()

if(GAMEPLAYFOOTBALL_BUILD_GAME)
  if(ANDROID OR EMSCRIPTEN OR IOS)
    add_compile_definitions(GF_USE_MINIAUDIO=1)
  else()
    add_compile_definitions(GF_USE_MINIAUDIO=1 SDL_MAIN_HANDLED)
  endif()

  # Compile it as multiple OBJECT libraries (note: not compiling physics,
  # as not used by gameplayfootball)

  add_library(baselib OBJECT ${BASE_SOURCES} ${BASE_HEADERS}
          ${BASE_GEOMETRY_HEADERS} ${BASE_MATH_HEADERS})
  gf_target_includes(baselib)

  add_library(systemscommonlib OBJECT ${SYSTEMS_COMMON_SOURCES}
          ${SYSTEMS_COMMON_HEADERS})
  gf_target_includes(systemscommonlib)

  add_library(systemsgraphicslib OBJECT ${SYSTEMS_GRAPHICS_SOURCES}
          ${SYSTEMS_GRAPHICS_HEADERS} ${SYSTEMS_GRAPHICS_OBJECTS_HEADERS}
          ${SYSTEMS_GRAPHICS_RESOURCES_HEADERS} ${SYSTEMS_GRAPHICS_RENDERING_HEADERS})
  gf_target_includes(systemsgraphicslib)
  if(APPLE)
    set_source_files_properties(
      "${PROJECT_SOURCE_DIR}/src/systems/graphics/rendering/sokol_metal_bridge.mm"
      PROPERTIES COMPILE_FLAGS "-fobjc-arc"
    )
  endif()

  add_library(systemsaudiolib OBJECT ${SYSTEMS_AUDIO_SOURCES}
          ${SYSTEMS_AUDIO_HEADERS} ${SYSTEMS_AUDIO_OBJECTS_HEADERS}
          ${SYSTEMS_AUDIO_RESOURCES_HEADERS} ${SYSTEMS_AUDIO_RENDERING_HEADERS})
  gf_target_includes(systemsaudiolib)

  add_library(loaderslib OBJECT ${LOADERS_SOURCES} ${LOADERS_HEADERS})
  gf_target_includes(loaderslib)
  target_compile_definitions(loaderslib PRIVATE GF_USE_BASISU=1)
  target_include_directories(loaderslib PRIVATE "${PROJECT_SOURCE_DIR}/third_party/basisu")

  add_library(typeslib OBJECT ${TYPES_SOURCES} ${TYPES_HEADERS})
  gf_target_includes(typeslib)

  add_library(frameworklib OBJECT ${FRAMEWORK_SOURCES} ${FRAMEWORK_HEADERS})
  gf_target_includes(frameworklib)

  add_library(scenelib OBJECT ${SCENE_SOURCES} ${SCENE_HEADERS}
          ${SCENE2D_HEADERS} ${SCENE3D_HEADERS} ${SCENE_OBJECTS_HEADERS}
          ${SCENE_RESOURCES_HEADERS})
  gf_target_includes(scenelib)

  add_library(managerslib OBJECT ${MANAGERS_SOURCES} ${MANAGERS_HEADERS})
  gf_target_includes(managerslib)

  add_library(utilslib OBJECT ${UTILS_SOURCES} ${UTILS_HEADERS}
          ${UTILS_EXT_HEADERS})
  gf_target_includes(utilslib)

  add_library(gui2lib OBJECT ${UTILS_GUI2_SOURCES} ${UTILS_GUI2_HEADERS}
          ${UTILS_GUI2_WIDGETS_HEADERS})
  gf_target_includes(gui2lib)

  set(OWN_LIBRARIES $<TARGET_OBJECTS:baselib> $<TARGET_OBJECTS:systemscommonlib>
          $<TARGET_OBJECTS:systemsgraphicslib>
          $<TARGET_OBJECTS:systemsaudiolib> $<TARGET_OBJECTS:loaderslib>
          $<TARGET_OBJECTS:typeslib> $<TARGET_OBJECTS:frameworklib>
          $<TARGET_OBJECTS:scenelib> $<TARGET_OBJECTS:managerslib>
          $<TARGET_OBJECTS:utilslib> $<TARGET_OBJECTS:gui2lib>)

  # Join all created OBJECT libraries into the single blunted2 library.
  add_library(blunted2 STATIC ${BLUNTED_CORE_SOURCES} ${BLUNTED_CORE_HEADERS} ${OWN_LIBRARIES})
  gf_target_includes(blunted2)
  target_link_libraries(blunted2 PUBLIC
    gf_basisu
    gf_miniz
    ${GF_SDL3_TARGET}
    ${GF_GLAD_TARGET}
    ${GF_RMLUI_TARGET}
  )

  add_library(leaguelib STATIC ${LEAGUE_SOURCES} ${LEAGUE_HEADERS})
  gf_target_includes(leaguelib)

  add_library(gamelib STATIC ${GAME_SOURCES} ${GAME_HEADERS})
  gf_target_includes(gamelib)
  target_link_libraries(gamelib PRIVATE gf_ballphysicslib onlinelib)

  add_library(hidlib STATIC ${HID_SOURCES} ${HID_HEADERS})
  gf_target_includes(hidlib)

  add_library(menulib STATIC ${MENU_SOURCES} ${MENU_HEADERS})
  gf_target_includes(menulib)
  target_link_libraries(menulib PRIVATE SQLite::SQLite3 onlinelib ${GF_RMLUI_TARGET})

  add_library(datalib STATIC ${DATA_SOURCES} ${DATA_HEADERS})
  gf_target_includes(datalib)

  set(LIBRARIES gamelib hidlib menulib datalib leaguelib onlinelib blunted2
     SQLite::SQLite3 gf_miniz ${GF_SDL3_TARGET} ${GF_GLAD_TARGET} ${GF_RMLUI_TARGET})
  if(WIN32)
    list(APPEND LIBRARIES d3d11 dxgi d3dcompiler)
  elseif(IOS)
    list(APPEND LIBRARIES
      "-framework Metal"
      "-framework QuartzCore"
      "-framework UIKit"
      "-framework Foundation"
      "-framework AudioToolbox"
      "-framework AVFoundation"
      "-framework CoreAudio"
      "-framework CoreHaptics"
      "-framework GameController"
      "-framework CoreGraphics"
      "-framework CoreMotion"
      "-framework Security"
      "-framework CoreFoundation"
    )
  elseif(APPLE)
    list(APPEND LIBRARIES "-framework Metal" "-framework QuartzCore")
  endif()
  if(GF_OPENGL_TARGET)
    list(APPEND LIBRARIES ${GF_OPENGL_TARGET})
  elseif(_GF_NEEDS_GLAD AND OPENGL_LIBRARIES)
    list(APPEND LIBRARIES ${OPENGL_LIBRARIES})
  endif()
  if(UNIX AND NOT APPLE AND NOT EMSCRIPTEN)
    list(APPEND LIBRARIES dl m)
    if(NOT ANDROID)
      list(APPEND LIBRARIES pthread)
    endif()
  endif()

  if(ANDROID)
    add_library(gameplayfootball SHARED ${CORE_SOURCES} ${CORE_HEADERS})
    set_target_properties(gameplayfootball PROPERTIES OUTPUT_NAME "main")
    list(APPEND LIBRARIES EGL android log)
    if(ANDROID_ABI STREQUAL "arm64-v8a")
      target_link_options(gameplayfootball PRIVATE "-Wl,-z,max-page-size=16384")
    endif()
  elseif(WIN32)
    add_executable(gameplayfootball WIN32 ${CORE_SOURCES} ${CORE_HEADERS})
    if(WIN32)
  add_compile_definitions(_WIN32_WINNT=0x0601 WINVER=0x0601)
endif()

if(MSVC)
      target_link_options(gameplayfootball PRIVATE "/ENTRY:mainCRTStartup")
    endif()
  elseif(IOS)
    add_executable(gameplayfootball MACOSX_BUNDLE ${CORE_SOURCES} ${CORE_HEADERS})
    set_target_properties(gameplayfootball PROPERTIES
      MACOSX_BUNDLE_INFO_PLIST "${PROJECT_SOURCE_DIR}/ios/Info.plist.in"
    )
  else()
    add_executable(gameplayfootball ${CORE_SOURCES} ${CORE_HEADERS})
  endif()
  target_link_libraries(gameplayfootball PRIVATE ${LIBRARIES})
  target_include_directories(gameplayfootball PRIVATE
    ${PROJECT_SOURCE_DIR}/src
    ${OPENGL_INCLUDE_DIR}
    ${GLAD_INCLUDE_DIR}
    ${SDL3_INCLUDE_DIR}
    ${STB_INCLUDE_DIR}
    ${MINIAUDIO_INCLUDE_DIR}
    ${SOKOL_INCLUDE_DIR}
    ${SQLite3_INCLUDE_DIRS}
    ${MINIZ_INCLUDE_DIRS}
    ${RMLUI_INCLUDE_DIR}
  )
  
  if(APPLE)
    set_target_properties(gameplayfootball PROPERTIES
      BUILD_WITH_INSTALL_RPATH TRUE
      INSTALL_RPATH "@executable_path;@loader_path"
    )
  elseif(EMSCRIPTEN)
    set_target_properties(gameplayfootball PROPERTIES SUFFIX ".js")
    target_link_options(gameplayfootball PRIVATE
      "-pthread"
      "-sPTHREAD_POOL_SIZE=8"
      "-sALLOW_MEMORY_GROWTH=1"
      "-sINITIAL_MEMORY=268435456"
      "-sMAXIMUM_MEMORY=2147483648"
      "-sSTACK_SIZE=2097152"
      "-sUSE_WEBGL2=1"
      "-sFULL_ES3=1"
      "-sMIN_WEBGL_VERSION=2"
      "-sMAX_WEBGL_VERSION=2"
      "-sFETCH=1"
      "-sLZ4=1"
      "-sEXPORTED_RUNTIME_METHODS=[\"ccall\",\"cwrap\",\"UTF8ToString\",\"stringToUTF8\",\"lengthBytesUTF8\",\"HEAPU8\"]"
      "-sEXPORTED_FUNCTIONS=[\"_main\",\"_malloc\",\"_free\",\"_gf_webrtc_on_gather_done\",\"_gf_webrtc_on_open\",\"_gf_webrtc_on_close\",\"_gf_webrtc_on_message\",\"_gf_ws_on_open\",\"_gf_ws_on_close\",\"_gf_ws_on_message\",\"_gf_on_web_audio_fetched\",\"_gf_inject_ime_text\",\"_gf_inject_ime_key\",\"_gf_notify_ime_state\"]"
      "-lidbfs.js"
    )
    if(GAMEPLAYFOOTBALL_WEB_ASSETS_DIR AND EXISTS "${GAMEPLAYFOOTBALL_WEB_ASSETS_DIR}")
      target_link_options(gameplayfootball PRIVATE
        "SHELL:--preload-file ${GAMEPLAYFOOTBALL_WEB_ASSETS_DIR}@/"
      )
    endif()
  elseif(UNIX)
    set_target_properties(gameplayfootball PROPERTIES
      BUILD_WITH_INSTALL_RPATH TRUE
      INSTALL_RPATH "$ORIGIN;$ORIGIN/lib"
    )
    # musl (Void Linux musl, Alpine) gives new threads a 128 KiB stack
    # unless the executable asks for more; glibc uses 8 MiB. The game, AI and
    # pitch threads need well over 16 KiB, so ask for glibc's size everywhere.
    # glibc ignores this note.
    target_link_options(gameplayfootball PRIVATE "LINKER:-z,stack-size=8388608")
  endif()
  if(ANDROID OR EMSCRIPTEN)
    # Android APK / Emscripten WASM bundles assets separately.
  else()
    add_custom_command(TARGET gameplayfootball POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:gameplayfootball>/data
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/data/football.config
        $<TARGET_FILE_DIR:gameplayfootball>/football.config
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/data/football.config
        $<TARGET_FILE_DIR:gameplayfootball>/data/football.config
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/data/online_config.json
        $<TARGET_FILE_DIR:gameplayfootball>/online_config.json
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/data/online_config.json
        $<TARGET_FILE_DIR:gameplayfootball>/data/online_config.json
      COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${PROJECT_SOURCE_DIR}/data/databases
        $<TARGET_FILE_DIR:gameplayfootball>/databases
      COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${PROJECT_SOURCE_DIR}/data/locale
        $<TARGET_FILE_DIR:gameplayfootball>/locale
      COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${PROJECT_SOURCE_DIR}/data/media
        $<TARGET_FILE_DIR:gameplayfootball>/media
      COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${PROJECT_SOURCE_DIR}/data/ui
        $<TARGET_FILE_DIR:gameplayfootball>/ui
      COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${PROJECT_SOURCE_DIR}/data/locale
        $<TARGET_FILE_DIR:gameplayfootball>/data/locale
      COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${PROJECT_SOURCE_DIR}/data/ui
        $<TARGET_FILE_DIR:gameplayfootball>/data/ui
      COMMENT "Copying runtime assets for gameplayfootball"
    )
  endif()
  # On Windows + modern CMake, copy imported shared-library DLLs next to the
  # executable so local runs and CI packaging find SDL/OpenAL/SQLite without
  # requiring PATH edits. Falls back to scripts/package_windows.ps1 for
  # classic Find-module builds that lack TARGET_RUNTIME_DLLS metadata.
  if(WIN32 AND CMAKE_VERSION VERSION_GREATER_EQUAL "3.21" AND NOT GAMEPLAYFOOTBALL_STATIC_CRT)
    add_custom_command(TARGET gameplayfootball POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_RUNTIME_DLLS:gameplayfootball>
        $<TARGET_FILE_DIR:gameplayfootball>
      COMMAND_EXPAND_LISTS
      COMMENT "Copying runtime DLLs beside gameplayfootball"
    )
  endif()

  # Standard install targets for packaging and distribution
  install(TARGETS gameplayfootball
    RUNTIME DESTINATION bin
  )
  install(FILES ${PROJECT_SOURCE_DIR}/data/football.config
    DESTINATION bin
  )
  install(DIRECTORY ${PROJECT_SOURCE_DIR}/data/databases
    ${PROJECT_SOURCE_DIR}/data/locale
    ${PROJECT_SOURCE_DIR}/data/media
    ${PROJECT_SOURCE_DIR}/data/ui
    DESTINATION bin
  )
  install(DIRECTORY ${PROJECT_SOURCE_DIR}/data/locale
    DESTINATION bin/data
  )
  install(FILES ${PROJECT_SOURCE_DIR}/data/football.config
    DESTINATION bin/data
  )

  if(WIN32 AND GAMEPLAYFOOTBALL_BUILD_CONFIG_TOOL)
    add_executable(config WIN32
      ${PROJECT_SOURCE_DIR}/tools/config_tool/config_main.cpp
      ${PROJECT_SOURCE_DIR}/src/base/properties.cpp
      ${PROJECT_SOURCE_DIR}/src/base/utils.cpp
    )
    target_include_directories(config PRIVATE
      ${PROJECT_SOURCE_DIR}/src
      ${MINIZ_INCLUDE_DIRS}
      ${SDL3_INCLUDE_DIR}
    )
    target_compile_definitions(config PRIVATE
      UNICODE
      _UNICODE
      SDL_MAIN_HANDLED
    )
    target_link_libraries(config PRIVATE
      gf_mathlib
      gf_miniz
      ${GF_SDL3_TARGET}
      comctl32
      msimg32
      shell32
    )
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
      add_custom_command(TARGET config POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          $<TARGET_FILE:config>
          ${PROJECT_SOURCE_DIR}/config.exe
        COMMENT "Copying config.exe to project root beside OyunuBaslat.bat"
      )
    endif()
  endif()
endif()

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

# ── Doxygen documentation target (task 5.1) ────────────────────────────────
if(GAMEPLAYFOOTBALL_BUILD_DOCS)
  find_package(Doxygen REQUIRED)
  # Generate Doxyfile from template, substituting project version
  configure_file(
    ${PROJECT_SOURCE_DIR}/Doxyfile.in
    ${PROJECT_SOURCE_DIR}/Doxyfile
    @ONLY
  )
  set(DOXYGEN_IN  ${PROJECT_SOURCE_DIR}/Doxyfile)
  set(DOXYGEN_OUT ${PROJECT_SOURCE_DIR}/docs)
  add_custom_target(docs
    COMMAND ${DOXYGEN_EXECUTABLE} ${DOXYGEN_IN}
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    COMMENT "Generating API documentation with Doxygen"
    VERBATIM
  )
endif()

# ── CPack Packaging ──────────────────────────────────────────────────────────
set(CPACK_PACKAGE_NAME "GameplayFootball")
set(CPACK_PACKAGE_VENDOR "League-Soccer Contributors")
set(CPACK_PACKAGE_VERSION ${VERSION})
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Gameplay Football / League-Soccer")
set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/LICENSE")
set(CPACK_RESOURCE_FILE_README "${PROJECT_SOURCE_DIR}/README.md")
include(CPack)

