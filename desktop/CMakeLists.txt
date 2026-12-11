# Desktop builds of Glitch Grid (the MPC build uses the MPC Plugin SDK's tools/build.py instead).
#
#   Windows VST2 (x64):  cmake -S desktop -B build-win -A x64      && cmake --build build-win --config Release
#   Linux CLAP:          cmake -S desktop -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build-linux
#   Both targets build on every OS: glitch_grid_vst2 (.dll/.so/.dylib) and glitch_grid_clap (.clap).
#
# The CLAP headers (MIT) are fetched from github.com/free-audio/clap unless CLAP_INCLUDE_DIR points at a copy.
cmake_minimum_required(VERSION 3.16)
project(GlitchGridDesktop CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(GG_ROOT ${CMAKE_CURRENT_LIST_DIR}/..)
set(GG_SOURCES ${GG_ROOT}/src/GlitchGrid.cpp)
set(GG_INCLUDES ${GG_ROOT}/src ${CMAKE_CURRENT_LIST_DIR}/third_party/mpc-sdk-framework)

if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # no VC++ redistributable needed
  add_compile_options(/O2 /fp:fast /utf-8)
elseif(MINGW)
  add_link_options(-static -s)
else()
  add_compile_options(-O2)
  if(NOT APPLE)
    add_link_options(-static-libstdc++ -static-libgcc -Wl,--gc-sections)
  endif()
endif()

# --- VST2 (Windows: glitch-grid.dll) -------------------------------------------------------------------
add_library(glitch_grid_vst2 MODULE ${GG_SOURCES})
target_include_directories(glitch_grid_vst2 PRIVATE ${GG_INCLUDES})
set_target_properties(glitch_grid_vst2 PROPERTIES OUTPUT_NAME glitch-grid PREFIX "")

# --- CLAP (glitch-grid.clap) -----------------------------------------------------------------------------
if(NOT CLAP_INCLUDE_DIR)
  include(FetchContent)
  FetchContent_Declare(clap GIT_REPOSITORY https://github.com/free-audio/clap.git GIT_TAG 1.2.11 GIT_SHALLOW TRUE)
  FetchContent_GetProperties(clap)
  if(NOT clap_POPULATED)
    FetchContent_Populate(clap)
  endif()
  set(CLAP_INCLUDE_DIR ${clap_SOURCE_DIR}/include)
endif()
add_library(glitch_grid_clap MODULE ${GG_SOURCES} ${CMAKE_CURRENT_LIST_DIR}/clap/mpc_clap.cpp)
target_include_directories(glitch_grid_clap PRIVATE ${GG_INCLUDES} ${CLAP_INCLUDE_DIR})
target_compile_definitions(glitch_grid_clap PRIVATE
  MPC_CLAP_ID="com.echoscape.glitch-grid"
  MPC_CLAP_FEATURES=\"audio-effect\",\"multi-effects\",\"glitch\",\"stereo\"
  MPC_CLAP_URL="https://github.com/Echoscape/GLITCH-GRID-MPC-VST")
set_target_properties(glitch_grid_clap PROPERTIES OUTPUT_NAME glitch-grid PREFIX "" SUFFIX ".clap")

# --- CLAP test host (Linux/macOS) ------------------------------------------------------------------------
if(NOT WIN32)
  add_executable(claphost ${CMAKE_CURRENT_LIST_DIR}/test/claphost.cpp)
  target_include_directories(claphost PRIVATE ${CLAP_INCLUDE_DIR})
  target_link_libraries(claphost PRIVATE ${CMAKE_DL_LIBS})
endif()
