cmake_minimum_required(VERSION 3.22)

project(Unibro VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")
if(APPLE)
    enable_language(OBJC OBJCXX)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary")
endif()

# The name everyone sees: DAW plugin lists, the window, the installers. Change it here.
# (Not the codes in juce_add_plugin below: DAWs know the plugin by those, so once people use it they
# have to stay the same, whatever it's called.)
set(UNI_PRODUCT_NAME "Unibro" CACHE STRING "Product name")

option(UNI_BUILD_TESTS "Build the engine test and the command line tool" ON)
option(UNI_BUILD_SCREENSHOT "Build the plugin test, which also makes screenshots" OFF)

# JUCE is downloaded automatically. Point UNI_JUCE_PATH at a local checkout to skip the download.
set(UNI_JUCE_PATH "" CACHE PATH "Optional local JUCE checkout")
if(UNI_JUCE_PATH)
    add_subdirectory(${UNI_JUCE_PATH} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

find_package(Threads REQUIRED)

# The engine: plain C++, without JUCE.
set(UNI_CORE
    Source/core/Listener.cpp
    Source/core/Caster.cpp
    Source/core/UnisonMaker.cpp
    Source/core/VoiceCard.cpp)

set(UNI_PLUGIN
    ${UNI_CORE}
    Source/media/MediaReader.cpp
    Source/engine/Player.cpp
    Source/ui/Look.cpp
    Source/ui/Stage.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

# Fonts and the FortyVolts logo, built into the plugin.
juce_add_binary_data(UniAssets SOURCES
    Resources/fonts/Michroma-Regular.ttf
    Resources/fonts/Geist-Light.ttf
    Resources/fonts/Geist-Medium.ttf
    Resources/fonts/GeistMono-Regular.ttf
    Resources/logo/fortyvolts-lockup.svg)

# Where fractions are compared with ==, it's meant exactly. (Linked last: the last word counts.)
add_library(UniWarnings INTERFACE)
if(NOT MSVC)
    target_compile_options(UniWarnings INTERFACE -Wno-float-equal)
endif()

function(uni_setup target)
    target_include_directories(${target} PRIVATE Source)
    target_compile_definitions(${target} PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_USE_WINDOWS_MEDIA_FORMAT=1
        JUCE_VST3_CAN_REPLACE_VST2=0
        UNI_PRODUCT_NAME="${UNI_PRODUCT_NAME}")
    target_link_libraries(${target}
        PRIVATE UniAssets juce::juce_audio_utils juce::juce_audio_formats Threads::Threads
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags UniWarnings)
endfunction()

set(UNI_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND UNI_FORMATS AU)
endif()

juce_add_plugin(Unibro
    COMPANY_NAME "FortyVolts"
    BUNDLE_ID "com.fortyvolts.unibro"
    PLUGIN_MANUFACTURER_CODE Frtv
    PLUGIN_CODE Unb1
    FORMATS ${UNI_FORMATS}
    PRODUCT_NAME "${UNI_PRODUCT_NAME}"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    MICROPHONE_PERMISSION_ENABLED FALSE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice)
target_sources(Unibro PRIVATE ${UNI_PLUGIN})
uni_setup(Unibro)
target_link_libraries(Unibro PUBLIC juce::juce_recommended_lto_flags)

if(UNI_BUILD_TESTS)
    add_executable(UniEngineTest tests/EngineTest.cpp ${UNI_CORE})
    target_include_directories(UniEngineTest PRIVATE Source)
    target_link_libraries(UniEngineTest PRIVATE Threads::Threads)

    juce_add_console_app(UniTool PRODUCT_NAME "UniTool")
    target_sources(UniTool PRIVATE tools/UniTool.cpp Source/media/MediaReader.cpp ${UNI_CORE})
    uni_setup(UniTool)
endif()

if(UNI_BUILD_SCREENSHOT)
    juce_add_console_app(UniPluginTest PRODUCT_NAME "UniPluginTest")
    target_sources(UniPluginTest PRIVATE tests/PluginTest.cpp ${UNI_PLUGIN})
    uni_setup(UniPluginTest)
    target_compile_definitions(UniPluginTest PRIVATE JucePlugin_Name="${UNI_PRODUCT_NAME}" JUCE_MODAL_LOOPS_PERMITTED=1)
endif()
