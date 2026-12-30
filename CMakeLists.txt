cmake_minimum_required(VERSION 3.24)
project(fo4_spatial_audio LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

include(CTest)

add_library(spatial_project_options INTERFACE)
target_include_directories(spatial_project_options INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_compile_definitions(spatial_project_options INTERFACE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
)
if(MSVC)
    target_compile_options(spatial_project_options INTERFACE
        /W4
        /WX
        /permissive-
        /EHsc
    )
endif()

add_library(spatial_core STATIC
    src/core/bed_limiter.cpp
    src/core/math_spatial.cpp
    src/core/correlation.cpp
    src/core/filter_svf.cpp
    src/core/resampler.cpp
    src/core/quantum_queue.cpp
    src/core/submix_graph.cpp
    src/config/ini_config.cpp
    src/config/logger.cpp
    src/spatial/device_monitor.cpp
    src/spatial/spatial_engine.cpp
    src/proxy/xapo_base.cpp
    src/proxy/spatial_tap_xapo.cpp
    src/proxy/mastering_bed_xapo.cpp
    src/proxy/wrapped_voices.cpp
    src/proxy/wrapped_xaudio2.cpp
    src/proxy/iat_hook.cpp
)
target_link_libraries(spatial_core
    PUBLIC spatial_project_options
    PRIVATE ole32 avrt uuid user32
)

add_library(x3daudio1_7 SHARED
    src/proxy/x3daudio_proxy.cpp
    src/proxy/x3daudio1_7.def
    src/proxy/version.rc
)
set_target_properties(x3daudio1_7 PROPERTIES
    PREFIX ""
    OUTPUT_NAME "x3daudio1_7"
)
target_link_libraries(x3daudio1_7 PRIVATE
    spatial_core
    ole32
    avrt
    uuid
    user32
)

if(BUILD_TESTING)
    add_executable(unit_tests
        tests/test_main.cpp
        tests/test_types_smoke.cpp
        tests/test_math_spatial.cpp
        tests/test_correlation.cpp
        tests/test_filter_resampler.cpp
        tests/test_quantum_queue.cpp
        tests/test_submix_graph.cpp
        tests/test_ini_config.cpp
        tests/test_xaudio27_abi.cpp
    )
    target_compile_definitions(unit_tests PRIVATE
        FO4_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_link_libraries(unit_tests PRIVATE
        spatial_core
        ole32
        avrt
        uuid
        user32
    )
    add_test(NAME unit_tests COMMAND unit_tests)

    add_executable(hw_harness
        tests/hw_harness.cpp
    )
    target_link_libraries(hw_harness PRIVATE
        spatial_project_options
        x3daudio1_7
        ole32
    )
endif()
