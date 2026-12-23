# GRAIN PIANO - the plugin (VST3; AU on the Mac, LV2 on Linux) and the standalone app, with JUCE 8.
#   cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release
# JUCE comes from GitHub (or -DGP_JUCE_DIR=/path/to/JUCE).
cmake_minimum_required(VERSION 3.22)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    endif()
endif()
# Windows: build the MSVC runtime into the plugin (no MSVCP140.dll needed). Must be set before project().
if(WIN32)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

file(STRINGS VERSION GP_VERSION LIMIT_COUNT 1)
string(STRIP "${GP_VERSION}" GP_VERSION)
project(GrainPiano VERSION ${GP_VERSION} LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(GP_JUCE_DIR "" CACHE PATH "a JUCE checkout (empty: from GitHub)")
set(GP_FORMATS "" CACHE STRING "the formats (empty: VST3 and Standalone; AU on the Mac, LV2 on Linux)")
option(GP_TOOLS "the panel's picture and the tests (tools/)" OFF)
if(GP_JUCE_DIR)
    add_subdirectory(${GP_JUCE_DIR} juce)
else()
    include(FetchContent)
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.15
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
endif()

if(GP_FORMATS)
    set(FORMATS ${GP_FORMATS})
else()
    set(FORMATS VST3 Standalone)
    if(APPLE)
        list(APPEND FORMATS AU)
    elseif(UNIX)
        list(APPEND FORMATS LV2)
    endif()
endif()

juce_add_plugin(GrainPiano
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/res/icon.png"
    PRODUCT_NAME "GRAIN PIANO"
    COMPANY_NAME "swtdr34mz"
    BUNDLE_ID "com.swtdr34mz.grainpiano"
    PLUGIN_MANUFACTURER_CODE Swtd
    PLUGIN_CODE Grpn
    FORMATS ${FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    LV2URI "https://github.com/swtdr34mz-afk/GRAIN-PIANO-VST"
    MICROPHONE_PERMISSION_ENABLED FALSE
    BLUETOOTH_PERMISSION_ENABLED TRUE
    BLUETOOTH_PERMISSION_TEXT "GRAIN PIANO uses Bluetooth to connect Bluetooth MIDI keyboards and controllers.")

set(GP_DATA res/piano.idx res/piano.flac fonts/ChakraPetch-Bold.ttf fonts/ChakraPetch-SemiBold.ttf fonts/ChakraPetch-Medium.ttf
    res/swtdr34mz-tag.png res/gui/panel.jpg res/gui/strings_rest.jpg res/gui/strings_lit.jpg res/gui/tube.png)
juce_add_binary_data(GPData SOURCES ${GP_DATA})
set(GP_SOURCES src/PluginProcessor.cpp src/PluginEditor.cpp src/Params.cpp)
set(GP_INCLUDES dsp src common)

target_sources(GrainPiano PRIVATE ${GP_SOURCES})
target_include_directories(GrainPiano PRIVATE ${GP_INCLUDES})
target_compile_definitions(GrainPiano PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0)
target_link_libraries(GrainPiano
    PRIVATE
        GPData
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# the panel as a picture and the plugin's tests, without a DAW
if(GP_TOOLS)
    set(GP_TOOL_DEFS
        JucePlugin_Name="GRAIN PIANO" JucePlugin_IsSynth=1 JucePlugin_WantsMidiInput=1 JucePlugin_ProducesMidiOutput=0
        JucePlugin_IsMidiEffect=0 JucePlugin_EditorRequiresKeyboardFocus=0
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_ALSA=0 JUCE_JACK=0 JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_REPORT_APP_USAGE=0
        JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XSHM=0 JUCE_USE_XRENDER=0 JUCE_USE_XCURSOR=0
        JUCE_MODAL_LOOPS_PERMITTED=0)
    juce_add_binary_data(GPToolData SOURCES ${GP_DATA})
    foreach(t gp_render gp_ui_test)
        juce_add_console_app(${t} PRODUCT_NAME "${t}")
        target_sources(${t} PRIVATE tools/${t}.cpp ${GP_SOURCES})
        target_include_directories(${t} PRIVATE ${GP_INCLUDES})
        target_compile_definitions(${t} PRIVATE ${GP_TOOL_DEFS})
        target_link_libraries(${t} PRIVATE GPToolData juce::juce_audio_utils juce::juce_recommended_config_flags)
    endforeach()
endif()
