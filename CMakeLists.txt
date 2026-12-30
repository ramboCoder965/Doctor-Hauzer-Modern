cmake_minimum_required(VERSION 3.20)
project(hauzer_desktop LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(CTest)
option(HAUZER_WITH_SDL "Build the SDL3 desktop window" OFF)
option(HAUZER_WITH_XR "Build the OpenXR/Vulkan virtual screen presenter" OFF)
set(HAUZER_GENERATED_SOURCE "" CACHE PATH "Existing 3dokit generated source directory")

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/3dokit/runtime/runtime.cmake")
  message(FATAL_ERROR "Initialize the toolkit with git submodule update --init")
endif()

if(HAUZER_WITH_SDL)
  # The toolkit treats SDL3 as optional. A windowed build needs it.
  if(CMAKE_DISABLE_FIND_PACKAGE_SDL3)
    message(FATAL_ERROR "HAUZER_WITH_SDL requires SDL3 package discovery")
  endif()
  find_package(SDL3 3.2 CONFIG REQUIRED)
else()
  set(CMAKE_DISABLE_FIND_PACKAGE_SDL3 ON)
endif()

if(HAUZER_GENERATED_SOURCE)
  get_filename_component(generated_dir "${HAUZER_GENERATED_SOURCE}" ABSOLUTE
    BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
  if(NOT EXISTS "${generated_dir}/CMakeLists.txt")
    message(FATAL_ERROR "No 3dokit generated CMakeLists.txt in ${generated_dir}")
  endif()
else()
  find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
  set(generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
  file(GLOB_RECURSE toolkit_python CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/3dokit/*.py")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${toolkit_python})
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env PYTHONIOENCODING=utf-8
      "${Python3_EXECUTABLE}" -m 3dokit.recomp --optest --out "${generated_dir}"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    RESULT_VARIABLE generate_result
    ERROR_VARIABLE generate_error
  )
  if(NOT generate_result STREQUAL "0")
    message(FATAL_ERROR
      "Could not generate the synthetic module with ${Python3_EXECUTABLE}.\n"
      "Install the Python requirements for the desktop build.\n"
      "${generate_error}")
  endif()
endif()

add_subdirectory("${generated_dir}" runtime)

# Shared reusable host core (cooperative lifecycle, preferences, language picker, upscaling, localization).
add_library(hauzer_core STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/src/core/hauzer_3d_scene.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/core/hauzer_prefs.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/core/hauzer_session.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/core/hauzer_upscaler.cpp"
  "${generated_dir}/pf_names.cpp"
)
target_include_directories(hauzer_core PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
  "${CMAKE_CURRENT_SOURCE_DIR}/3dokit/runtime"
)
target_link_libraries(hauzer_core PUBLIC tdk_arm_core tdk_pf recomp)

if(HAUZER_WITH_SDL)
  add_executable(hauzer_desktop
    "${CMAKE_CURRENT_SOURCE_DIR}/src/desktop/hauzer_desktop.cpp"
  )
  target_link_libraries(hauzer_desktop PRIVATE hauzer_core)
  if(TARGET SDL3::SDL3-static)
    target_link_libraries(hauzer_desktop PRIVATE SDL3::SDL3-static)
  else()
    target_link_libraries(hauzer_desktop PRIVATE SDL3::SDL3)
  endif()
endif()

# Shared OpenXR/Vulkan seated virtual screen presenter (Quest 3 + Steam Frame).
add_library(hauzer_xr_presenter STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/src/xr/xr_presenter.cpp"
)
target_include_directories(hauzer_xr_presenter PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/src/xr"
)
target_link_libraries(hauzer_xr_presenter PUBLIC hauzer_core)
if(HAUZER_WITH_XR)
  find_package(OpenXR QUIET)
  find_package(Vulkan QUIET)
  if(OpenXR_FOUND AND Vulkan_FOUND)
    target_compile_definitions(hauzer_xr_presenter PRIVATE HAUZER_HAS_OPENXR=1)
    target_link_libraries(hauzer_xr_presenter PUBLIC OpenXR::openxr_loader Vulkan::Vulkan)
  endif()
  if(NOT ANDROID)
    add_executable(hauzer_xr
      "${CMAKE_CURRENT_SOURCE_DIR}/src/xr/hauzer_xr_main.cpp"
    )
    target_link_libraries(hauzer_xr PRIVATE hauzer_xr_presenter)
  endif()
endif()

if(BUILD_TESTING AND NOT HAUZER_GENERATED_SOURCE)
  add_executable(test_hauzer_core
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/test_hauzer_core.cpp"
  )
  target_link_libraries(test_hauzer_core PRIVATE hauzer_core)
  add_test(NAME hauzer_core_unit_tests
    COMMAND test_hauzer_core "${CMAKE_CURRENT_SOURCE_DIR}/assets/localization/en.tsv")
  set_tests_properties(hauzer_core_unit_tests PROPERTIES TIMEOUT 60)

  add_executable(test_xr_presenter
    "${CMAKE_CURRENT_SOURCE_DIR}/src/xr/test_xr_presenter.cpp"
  )
  target_link_libraries(test_xr_presenter PRIVATE hauzer_xr_presenter)
  add_test(NAME xr_presenter_unit_tests COMMAND test_xr_presenter)
  set_tests_properties(xr_presenter_unit_tests PROPERTIES TIMEOUT 30)

  set(synthetic_image "${generated_dir}/selftest/optest.aif")
  set(memtest_dir "${CMAKE_CURRENT_BINARY_DIR}/memtest")
  file(MAKE_DIRECTORY "${memtest_dir}")

  add_test(NAME arm60_known_answers
    COMMAND "${Python3_EXECUTABLE}" -m 3dokit.armemu --test)
  set_tests_properties(arm60_known_answers PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    ENVIRONMENT "PYTHONIOENCODING=utf-8"
    TIMEOUT 120)
  add_test(NAME arm60_native_vectors
    COMMAND selftest "${generated_dir}/selftest/optest.txt")
  add_test(NAME audit_tools_checks
    COMMAND "${Python3_EXECUTABLE}" -m unittest discover
      -s "${CMAKE_CURRENT_SOURCE_DIR}/tools" -p test_audit_tools.py)
  add_test(NAME desktop_boot_smoke
    COMMAND pfboot "${synthetic_image}" --max-calls 100 --trace 0)
  add_test(NAME desktop_allocator_smoke
    COMMAND pfboot "${synthetic_image}" --memtest "${memtest_dir}" --ops 1000 --seed 7)
  set_tests_properties(arm60_native_vectors audit_tools_checks desktop_boot_smoke
    desktop_allocator_smoke PROPERTIES TIMEOUT 120)

  if(HAUZER_WITH_SDL)
    add_test(NAME desktop_window_smoke
      COMMAND pfboot "${synthetic_image}" --window --max-calls 100 --trace 0)
    set_tests_properties(desktop_window_smoke PROPERTIES
      ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy;SDL_RENDER_DRIVER=software"
      TIMEOUT 30)
    add_test(NAME hauzer_desktop_synthetic_smoke
      COMMAND hauzer_desktop --synthetic --smoke-frames 5
        --prefs "${CMAKE_CURRENT_BINARY_DIR}/smoke_prefs"
        --nvram "${CMAKE_CURRENT_BINARY_DIR}/smoke_nvram")
    set_tests_properties(hauzer_desktop_synthetic_smoke PROPERTIES
      ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy;SDL_RENDER_DRIVER=software"
      TIMEOUT 30)
  endif()
endif()
