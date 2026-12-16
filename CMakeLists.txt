# OpenAM-JX8P: Hardware-Level Roland JX-8P Dual-CPU Synthesizer Emulator (VST3 / AU / LV2 / Standalone)
cmake_minimum_required(VERSION 3.22)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" PLUGIN_VERSION LIMIT_COUNT 1)
string(STRIP "${PLUGIN_VERSION}" PLUGIN_VERSION)
project(OpenJX8P VERSION ${PLUGIN_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(OpenAMSuite)
include(CTest)

# Pure C++17 dual-CPU + analog hardware emulator core (zero JUCE dependency)
set(JX8P_HW_SOURCES
    src/hw/HD6303R.cpp
    src/hw/Intel8031.cpp
    src/hw/FipVfd.cpp
    src/hw/JX8PAnalog.cpp
    src/hw/JX8PBoard.cpp
)
add_library(jx8p_core STATIC ${JX8P_HW_SOURCES})
set_target_properties(jx8p_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(jx8p_core PUBLIC src)
if(MSVC)
    target_compile_options(jx8p_core PRIVATE /O2 /fp:precise /W3)
else()
    target_compile_options(jx8p_core PRIVATE -O3 -ffp-contract=off -Wall -Wextra)
endif()

option(OPENJX8P_BUILD_TESTS "Build standalone hardware & audio unit tests" ON)
if(OPENJX8P_BUILD_TESTS)
    add_executable(jx8p_tests tests/jx8p_tests.cpp)
    target_link_libraries(jx8p_tests PRIVATE jx8p_core)
endif()

option(OPENJX8P_BUILD_PLUGIN "Build JUCE VST3 / Standalone plugin" ON)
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
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Instrument Synth
        AU_MAIN_TYPE kAudioUnitType_MusicDevice
        MICROPHONE_PERMISSION_ENABLED FALSE)

    set(OPENJX8P_PLUGIN_SOURCES
        src/PluginProcessor.cpp
        src/PluginEditor.cpp
        src/ui/VfdDisplay.cpp
        src/ui/JX8PLook.cpp
        src/ui/BenderPaddle.cpp
        src/ui/Pg800Panel.cpp
        src/ui/KeyboardView.cpp
    )

    target_sources(OpenJX8P PRIVATE ${OPENJX8P_PLUGIN_SOURCES})
    target_include_directories(OpenJX8P PRIVATE src)
    target_compile_definitions(OpenJX8P PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_REPORT_APP_USAGE=0)
    target_link_libraries(OpenJX8P
        PRIVATE
            jx8p_core
            juce::juce_audio_utils
            juce::juce_gui_extra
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
        target_include_directories(OpenJX8PShot PRIVATE src)
        target_compile_definitions(OpenJX8PShot PRIVATE
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_DISPLAY_SPLASH_SCREEN=0
            JUCE_REPORT_APP_USAGE=0
            JUCE_STANDALONE_APPLICATION=1
            JucePlugin_Build_Standalone=0
            JUCE_MODAL_LOOPS_PERMITTED=1)
        target_link_libraries(OpenJX8PShot PRIVATE
            jx8p_core
            juce::juce_audio_utils
            juce::juce_gui_extra
            juce::juce_recommended_config_flags)
        add_test(NAME jx8p_ui_suite_checks COMMAND OpenJX8PShot --verify-ui)
    endif()
endif()
