cmake_minimum_required(VERSION 3.22)
project(RoomGuard VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")   # universal binary
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # no VC++ redist needed
endif()

option(ROOMGUARD_BUILD_PLUGIN "Build the VST3/AU/Standalone plugin" ON)
option(ROOMGUARD_BUILD_TESTS  "Build the offline DSP tests" ON)
set(ROOMGUARD_JUCE_PATH "" CACHE PATH "Path to a local JUCE checkout (otherwise downloaded)")

if(ROOMGUARD_JUCE_PATH)
    add_subdirectory(${ROOMGUARD_JUCE_PATH} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ------------------------------------------------------------------ plugin
if(ROOMGUARD_BUILD_PLUGIN)
    set(RG_FORMATS VST3 Standalone)
    if(APPLE)
        list(APPEND RG_FORMATS AU)
    endif()

    juce_add_plugin(RoomGuard
        COMPANY_NAME "RoomGuard Audio"
        BUNDLE_ID com.roomguard.roomguard
        PLUGIN_MANUFACTURER_CODE Rgau
        PLUGIN_CODE Rgd1
        FORMATS ${RG_FORMATS}
        PRODUCT_NAME "RoomGuard"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        MICROPHONE_PERMISSION_ENABLED TRUE
        MICROPHONE_PERMISSION_TEXT "RoomGuard processes live audio from your input."
        VST3_CATEGORIES Fx Restoration
        AU_MAIN_TYPE kAudioUnitType_Effect
        COPY_PLUGIN_AFTER_BUILD FALSE)

    target_sources(RoomGuard PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp)

    target_compile_definitions(RoomGuard PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)

    target_link_libraries(RoomGuard
        PRIVATE juce::juce_audio_utils juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
endif()

# ------------------------------------------------------------------ tests
if(ROOMGUARD_BUILD_TESTS)
    juce_add_console_app(RoomGuardTests PRODUCT_NAME "RoomGuardTests")
    target_sources(RoomGuardTests PRIVATE Tests/EngineTests.cpp)
    target_compile_definitions(RoomGuardTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(RoomGuardTests PRIVATE juce::juce_dsp juce::juce_recommended_config_flags)
endif()

# ------------------------------------------------------------------ dev tool (UI snapshot)
option(ROOMGUARD_BUILD_SNAPSHOT "Build the headless UI snapshot tool (development only)" OFF)
if(ROOMGUARD_BUILD_SNAPSHOT)
    juce_add_gui_app(RoomGuardSnapshot PRODUCT_NAME "RoomGuardSnapshot")
    target_sources(RoomGuardSnapshot PRIVATE Tools/Snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_compile_definitions(RoomGuardSnapshot PRIVATE JucePlugin_Name="RoomGuard" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(RoomGuardSnapshot PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
endif()
