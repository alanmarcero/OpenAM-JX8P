# OpenAM-JX8P: Hardware-Level 1985 JX-8P & PG-800 Synthesizer Emulator (VST3 / AU / LV2 / CLAP / Standalone)
cmake_minimum_required(VERSION 3.22)

if(APPLE)
    if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS deployment target" FORCE)
    endif()
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS Universal architectures" FORCE)
    endif()
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" PLUGIN_VERSION LIMIT_COUNT 1)
string(STRIP "${PLUGIN_VERSION}" PLUGIN_VERSION)
project(OpenJX8P VERSION ${PLUGIN_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_compile_options($<$<AND:$<CXX_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:CXX>>:/Zc:lambda>)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(OpenAMSuite)
include(CTest)

option(JX8P_TRADEMARK_FREE "Use debranded OpenAM faceplate wordmarks" ON)

# Pure C++17 dual-CPU, SysEx codec, standalone engine, and analog hardware core (zero JUCE dependency)
set(JX8P_HW_SOURCES
    src/hw/HD6303R.cpp
    src/hw/Intel8031.cpp
    src/hw/FipVfd.cpp
    src/hw/JX8PAnalog.cpp
    src/hw/JX8PBoard.cpp
    src/hw/JX8PSysex.cpp
    src/hw/JX8PStandaloneEngine.cpp
)
add_library(jx8p_core STATIC ${JX8P_HW_SOURCES})
set_target_properties(jx8p_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(jx8p_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
if(MSVC)
    target_compile_options(jx8p_core PRIVATE /O2 /fp:precise /W3)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(jx8p_core PRIVATE /clang:-O3)
    endif()
else()
    target_compile_options(jx8p_core PRIVATE
        -iquote "${CMAKE_CURRENT_SOURCE_DIR}"
        -ffp-contract=off -Wall -Wextra)
    set_source_files_properties(
        src/hw/JX8PAnalog.cpp
        src/hw/JX8PBoard.cpp
        src/hw/JX8PSysex.cpp
        src/hw/JX8PStandaloneEngine.cpp
        PROPERTIES COMPILE_OPTIONS "-Wshadow;-Wunreachable-code"
    )
endif()

option(OPENJX8P_BUILD_TESTS "Build pure C++17 hardware, SysEx, parameter, and standalone tests" ON)
if(OPENJX8P_BUILD_TESTS)
    add_executable(jx8p_tests tests/jx8p_tests.cpp)
    target_link_libraries(jx8p_tests PRIVATE jx8p_core)

    foreach(t IN ITEMS test_jx8p_sysex test_jx8p_params test_jx8p_standalone)
        add_executable(${t} "tests/${t}.cpp")
        target_link_libraries(${t} PRIVATE jx8p_core)
        target_compile_definitions(${t} PRIVATE JX8P_PRESETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/presets")
        if(NOT MSVC)
            target_compile_options(${t} PRIVATE
                -iquote "${CMAKE_CURRENT_SOURCE_DIR}"
                -Wall -Wextra -Wshadow -Wunreachable-code)
        endif()
        add_test(NAME ${t} COMMAND ${t})
    endforeach()
endif()

option(OPENJX8P_BUILD_PLUGIN "Build JUCE VST3 / AU / LV2 / CLAP / Standalone plugin" ON)
if(OPENJX8P_BUILD_PLUGIN)
    set(OPENJX8P_JUCE_DIR "" CACHE PATH "Path to local JUCE 8 checkout (empty: FetchContent from GitHub)")
    if(OPENJX8P_JUCE_DIR)
        add_subdirectory(${OPENJX8P_JUCE_DIR} juce)
    else()
        include(FetchContent)
        FetchContent_Declare(juce
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 8.0.9
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(juce)
    endif()

    # Embedded SIL OFL static fonts (no system font reliance)
    juce_add_binary_data(Jx8pFontData
        HEADER_NAME "Jx8pFontData.h"
        NAMESPACE Jx8pFontData
        SOURCES
            fonts/ArchivoCondensed-Bold.ttf
            fonts/ArchivoSemiCondensed-Bold.ttf
            fonts/Jost-Bold.ttf
            fonts/Jost-SemiBold.ttf
            fonts/Jost-Medium.ttf
            fonts/JetBrainsMono-Medium.ttf
    )
    set_target_properties(Jx8pFontData PROPERTIES POSITION_INDEPENDENT_CODE ON)

    # Embedded JX-8P SysEx preset banks (664 tones: 632 open-web + 32 Alan M Bank A; strictly ZERO EPROM binaries)
    juce_add_binary_data(Jx8pPresetData
        HEADER_NAME "Jx8pPresetData.h"
        NAMESPACE Jx8pPresetData
        SOURCES
            presets/jx8p_factory_preset_a.syx
            presets/jx8p_factory_preset_b.syx
            presets/jx8p_factory_internal.syx
            presets/jx8p_mschreier_collection.syx
            presets/jx8p_rcl9_vintage_collection.syx
            presets/Alan_M_JX8P_Bank_A.syx
    )
    set_target_properties(Jx8pPresetData PROPERTIES POSITION_INDEPENDENT_CODE ON)

    set(OPENJX8P_FORMATS VST3 Standalone)
    if(APPLE)
        list(APPEND OPENJX8P_FORMATS AU)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        list(APPEND OPENJX8P_FORMATS LV2)
    endif()

    juce_add_plugin(OpenJX8P
        PRODUCT_NAME "OpenAM-JX8P"
        COMPANY_NAME "Alan Marcero"
        BUNDLE_ID "com.alanmarcero.openamjx8p"
        LV2URI "https://github.com/alanmarcero/OpenAM-JX8P"
        PLUGIN_MANUFACTURER_CODE Amrc
        PLUGIN_CODE Jx8p
        FORMATS ${OPENJX8P_FORMATS}
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT TRUE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Instrument Synth
        AU_MAIN_TYPE kAudioUnitType_MusicDevice
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png"
        MICROPHONE_PERMISSION_ENABLED FALSE)

    set(OPENJX8P_PLUGIN_SOURCES
        src/PluginProcessor.cpp
        src/PluginEditor.cpp
        src/ui/VfdDisplay.cpp
        src/ui/JX8PLook.cpp
        src/ui/BenderPaddle.cpp
        src/ui/Pg800Panel.cpp
        src/ui/TelemetryPanel.cpp
        src/ui/KeyboardView.cpp
    )

    target_sources(OpenJX8P PRIVATE ${OPENJX8P_PLUGIN_SOURCES})
    target_include_directories(OpenJX8P PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_definitions(OpenJX8P PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_REPORT_APP_USAGE=0
        $<$<BOOL:${JX8P_TRADEMARK_FREE}>:JX8P_TRADEMARK_FREE=1>)
    if(MSVC)
        target_compile_options(OpenJX8P PRIVATE /O2 /fp:precise)
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(OpenJX8P PRIVATE /clang:-O3)
        endif()
    endif()
    if(NOT MSVC)
        target_compile_options(OpenJX8P PRIVATE
            -iquote "${CMAKE_CURRENT_SOURCE_DIR}"
            -Wall -Wextra -Wshadow -Wunreachable-code)
    endif()
    target_link_libraries(OpenJX8P
        PRIVATE
            jx8p_core
            Jx8pFontData
            Jx8pPresetData
            juce::juce_audio_utils
            juce::juce_gui_extra
            $<$<PLATFORM_ID:Linux>:atomic>
        PUBLIC
            juce::juce_recommended_config_flags)

    openam_configure_audio_drivers(OpenJX8P)
    openam_attach_low_latency_standalone(OpenJX8P "${CMAKE_CURRENT_SOURCE_DIR}/src/suite/LowLatencyStandaloneApp.cpp")
    openam_add_clap_target(OpenJX8P "com.alanmarcero.openamjx8p" instrument synthesizer polyphonic stereo)
    openam_sign_macos_bundles(OpenJX8P)

    option(OPENJX8P_SNAPSHOT "Build OpenJX8PShot headless screenshot & host verification tool" ON)
    if(OPENJX8P_SNAPSHOT)
        juce_add_console_app(OpenJX8PShot PRODUCT_NAME "OpenJX8PShot")
        target_sources(OpenJX8PShot PRIVATE tools/snapshot.cpp ${OPENJX8P_PLUGIN_SOURCES})
        target_include_directories(OpenJX8PShot PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_compile_definitions(OpenJX8PShot PRIVATE
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_REPORT_APP_USAGE=0
            JUCE_STANDALONE_APPLICATION=1
            JucePlugin_Build_Standalone=0
            JucePlugin_VersionString="${PLUGIN_VERSION}"
            JUCE_MODAL_LOOPS_PERMITTED=1
            $<$<BOOL:${JX8P_TRADEMARK_FREE}>:JX8P_TRADEMARK_FREE=1>)
        if(NOT MSVC)
            target_compile_options(OpenJX8PShot PRIVATE
                -iquote "${CMAKE_CURRENT_SOURCE_DIR}"
                -Wall -Wextra -Wshadow -Wunreachable-code)
        endif()
        target_link_libraries(OpenJX8PShot PRIVATE
            jx8p_core
            Jx8pFontData
            Jx8pPresetData
            juce::juce_audio_utils
            juce::juce_gui_extra
            $<$<PLATFORM_ID:Linux>:atomic>
            juce::juce_recommended_config_flags)
        if(MSVC)
            target_link_options(OpenJX8PShot PRIVATE /STACK:33554432)
        endif()
        add_test(NAME jx8p_ui_suite_checks COMMAND OpenJX8PShot --demo --norom --test-ui)
    endif()
endif()
