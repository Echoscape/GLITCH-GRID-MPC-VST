# Glitch Grid desktop builds (CLAP + VST3) through clap-wrapper's clap-first flow. These make the release
# downloads. Needs local checkouts of free-audio/clap, free-audio/clap-wrapper and the VST3 SDK
# (steinbergmedia/vst3sdk, tag v3.8.0_build_66; all MIT):
#   cmake -S desktop/clap-first -B build-vst3 -G Ninja -DCMAKE_BUILD_TYPE=Release \
#         -DCLAP_SDK_ROOT=<clap> -DVST3_SDK_ROOT=<vst3sdk> -DCLAP_WRAPPER_ROOT=<clap-wrapper>
#   cmake --build build-vst3        -> build-vst3/assets/glitch-grid/  (Glitch Grid.clap, Glitch Grid.vst3)
# Windows from Linux: add -DCMAKE_TOOLCHAIN_FILE=desktop/clap-first/mingw.cmake -DLLVM_MINGW=<llvm-mingw dir>
# (MinGW names the VST3 "libGlitch Grid.vst3"; rename it to "Glitch Grid.vst3").
cmake_minimum_required(VERSION 3.21)
project(mpc_desktop VERSION 1.2.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES OFF CACHE BOOL "" FORCE)
set(CLAP_WRAPPER_DONT_ADD_TARGETS ON CACHE BOOL "" FORCE)
if(MINGW)
  add_link_options(-static -s)
elseif(UNIX)
  add_link_options(-static-libstdc++ -static-libgcc)
endif()
add_subdirectory(${CLAP_WRAPPER_ROOT} clap-wrapper)


function(mpc_desktop_plugin slug name kind dir cpp)
  if(kind STREQUAL "instrument")
    set(features "\"instrument\",\"synthesizer\",\"stereo\"")
  else()
    set(features "\"audio-effect\",\"stereo\"")
  endif()
  add_library(${slug}-impl STATIC ${cpp} ${MPC_CLAP_DIR}/mpc_clap.cpp)
  target_include_directories(${slug}-impl PRIVATE ${dir}/src ${MPC_FRAMEWORK})
  target_link_libraries(${slug}-impl PUBLIC clap)
  target_compile_definitions(${slug}-impl PRIVATE MPC_CLAP_SEPARATE_ENTRY
    MPC_CLAP_ID="com.echoscape.${slug}" MPC_CLAP_FEATURES=${features} MPC_CLAP_URL="https://github.com/Echoscape")
  make_clapfirst_plugins(
    TARGET_NAME ${slug}
    IMPL_TARGET ${slug}-impl
    OUTPUT_NAME "${name}"
    ENTRY_SOURCE "${MPC_CLAP_DIR}/mpc_clap_entry.cpp"
    BUNDLE_IDENTIFIER "com.echoscape.${slug}"
    BUNDLE_VERSION ${PROJECT_VERSION}
    COPY_AFTER_BUILD FALSE
    PLUGIN_FORMATS CLAP VST3
    ASSET_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/assets/${slug}
  )
endfunction()

set(GG_ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(MPC_CLAP_DIR ${CMAKE_CURRENT_LIST_DIR}/../clap)
set(MPC_FRAMEWORK ${CMAKE_CURRENT_LIST_DIR}/../third_party/mpc-sdk-framework)
mpc_desktop_plugin(glitch-grid "Glitch Grid" effect "${GG_ROOT}" "${GG_ROOT}/src/GlitchGrid.cpp")
