cmake_minimum_required(VERSION 3.22.1)
project(hauzer_quest LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

get_filename_component(REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../.." ABSOLUTE)
set(HAUZER_WITH_SDL OFF CACHE BOOL "" FORCE)
set(HAUZER_WITH_XR ON CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)

# Use locally generated disc modules when present; fall back to synthetic OPTEST for disc-free builds.
if(NOT HAUZER_GENERATED_SOURCE AND EXISTS "${REPO_ROOT}/build/recomp/CMakeLists.txt")
  set(HAUZER_GENERATED_SOURCE "${REPO_ROOT}/build/recomp" CACHE PATH "" FORCE)
endif()

add_subdirectory("${REPO_ROOT}" hauzer_root)

find_package(OpenXR REQUIRED CONFIG)
find_library(ANDROID_LIB android)
find_library(LOG_LIB log)
find_library(VULKAN_LIB vulkan)
find_library(AAUDIO_LIB aaudio)

target_compile_definitions(hauzer_xr_presenter PRIVATE HAUZER_HAS_OPENXR=1)
target_link_libraries(hauzer_xr_presenter PUBLIC OpenXR::openxr_loader ${VULKAN_LIB} ${LOG_LIB})

add_library(hauzer_quest SHARED
  quest_main.cpp
  "${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c"
)
target_include_directories(hauzer_quest PRIVATE
  "${ANDROID_NDK}/sources/android/native_app_glue"
)
target_compile_definitions(hauzer_quest PRIVATE HAUZER_HAS_OPENXR=1)
target_link_options(hauzer_quest PRIVATE -u ANativeActivity_onCreate)
target_link_libraries(hauzer_quest PRIVATE
  hauzer_xr_presenter
  OpenXR::openxr_loader
  ${VULKAN_LIB}
  ${AAUDIO_LIB}
  ${ANDROID_LIB}
  ${LOG_LIB}
)
