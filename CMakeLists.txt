cmake_minimum_required(VERSION 3.21)
project(LSAlt LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS OFF)

if (MSVC)
    add_compile_options(/W4 /permissive-)
endif()

find_package(imgui CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

add_executable(LSAlt WIN32
    src/main.cpp
    src/App.cpp
    src/core/Logger.cpp
    src/core/ConfigManager.cpp
    src/gpu/GpuDeviceManager.cpp
    src/gpu/TexturePool.cpp
    src/capture/CaptureEngineWGC.cpp
    src/capture/CaptureDiagnostics.cpp
    src/scaling/ScalingEngine.cpp
    src/scaling/ResolutionManager.cpp
    src/scaling/ScalingDiagnostics.cpp
    src/presenter/OutputPresenter.cpp
    src/monitor/PerfMonitor.cpp
    src/profiles/GameProfile.cpp
    src/profiles/ProfileManager.cpp
    src/profiles/GameDetector.cpp
    src/profiles/GameSessionController.cpp
    src/profiles/PerformanceHistory.cpp
    src/profiles/BenchmarkHistory.cpp
    src/profiles/ProfileDiagnostics.cpp
    src/benchmark/BenchmarkRunner.cpp
    src/framegen/ShaderCompiler.cpp
    src/framegen/MotionEstimator.cpp
    src/framegen/FrameInterpolator.cpp
    src/framegen/FramePacing.cpp
    src/framegen/FrameGenEngine.cpp
    src/framegen/TestPatternSource.cpp
    src/framegen/DiagnosticTests.cpp
    src/framegen/ThermalMonitor.cpp
    src/framegen/DynamicPerformanceManager.cpp
    src/framegen/FrameScheduler.cpp
    src/ui/UIManager.cpp
    src/ui/panels/HomePanel.cpp
    src/ui/panels/ScalingPanel.cpp
    src/ui/panels/FrameGenPanel.cpp
    src/ui/panels/GameLibraryPanel.cpp
    src/ui/panels/ProfilesPanel.cpp
    src/ui/panels/MonitorPanel.cpp
    src/ui/panels/GpuSettingsPanel.cpp
    src/ui/panels/AdvancedPanel.cpp
    src/ui/panels/AboutPanel.cpp
    src/ui/panels/BenchmarkPanel.cpp
)

target_include_directories(LSAlt PRIVATE src)

target_link_libraries(LSAlt PRIVATE
    imgui::imgui
    nlohmann_json::nlohmann_json
    d3d11
    dxgi
    dxguid
    d3dcompiler
    pdh
    psapi
    comctl32
    comdlg32
    dwmapi
    wbemuuid
    runtimeobject
)

target_compile_definitions(LSAlt PRIVATE
    UNICODE _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    # C++/WinRT (used by CaptureEngineWGC) still pulls in <experimental/coroutine>
    # under C++17; newer MSVC STL versions hard-error on that header unless this
    # is defined. Required for this toolchain; not a behavior change.
    _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
)

set_target_properties(LSAlt PROPERTIES OUTPUT_NAME "LSAlt")

# Frame Generation / Scaling Engine HLSL sources are compiled at runtime
# (see ShaderCompiler) so they must sit next to the executable, not be
# baked in.
add_custom_command(TARGET LSAlt POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:LSAlt>/shaders/framegen"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/src/framegen/shaders"
        "$<TARGET_FILE_DIR:LSAlt>/shaders/framegen"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:LSAlt>/shaders/scaling"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/src/scaling/shaders"
        "$<TARGET_FILE_DIR:LSAlt>/shaders/scaling"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:LSAlt>/shaders/presenter"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/src/presenter/shaders"
        "$<TARGET_FILE_DIR:LSAlt>/shaders/presenter"
    COMMENT "Copying Frame Generation / Scaling / Presenter HLSL shaders next to the executable"
)

option(BUILD_TESTING "Build the LSAlt test suite (requires GoogleTest)" OFF)
include(CTest)

if(BUILD_TESTING)
    # Add GoogleTest for unit testing (pinned version, offline capable)
    option(GOOGLETEST_DOWNLOAD "Download GoogleTest from the internet" OFF)
    if(GOOGLETEST_DOWNLOAD)
        include(FetchContent)
        FetchContent_Declare(
            googletest
            URL https://github.com/google/googletest/archive/refs/tags/release-1.12.1.zip
        )
        # For Windows: use the same CRT as the parent project
        set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
        FetchContent_MakeAvailable(googletest)
    else()
        # Expect googletest source tree at third_party/googletest
        add_subdirectory(third_party/googletest)
    endif()

    include(GoogleTest) # provides gtest_discover_tests

    add_executable(frame_timer_tests
        test/FrameTimerTests.cpp
    )

    target_include_directories(frame_timer_tests PRIVATE src)

    target_link_libraries(frame_timer_tests PRIVATE
        GTest::gtest
        GTest::gtest_main
    )

    gtest_discover_tests(frame_timer_tests)

    add_executable(benchmark_tests
        test/benchmark_tests.cpp
        src/benchmark/BenchmarkRunner.cpp
        src/core/Logger.cpp
        src/profiles/BenchmarkHistory.cpp
        src/profiles/GameProfile.cpp
    )

    target_include_directories(benchmark_tests PRIVATE src)

    target_link_libraries(benchmark_tests PRIVATE
        nlohmann_json::nlohmann_json
        GTest::gtest
        GTest::gtest_main
    )

    target_compile_definitions(benchmark_tests PRIVATE
        UNICODE _UNICODE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )

    gtest_discover_tests(benchmark_tests)
endif()


