cmake_minimum_required(VERSION 3.22)
project(DubSiren VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Use a local JUCE checkout with -DJUCE_DIR=..., otherwise download JUCE 8.
set(JUCE_DIR "" CACHE PATH "Path to a JUCE checkout")
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} juce)
else()
    include(FetchContent)
    FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.12 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
    set(JUCE_DIR ${juce_SOURCE_DIR})
endif()

option(DUBSIREN_STANDALONE "Also build standalone apps (for testing)" OFF)
set(DUBSIREN_FORMATS VST3)
if(DUBSIREN_STANDALONE)
    list(APPEND DUBSIREN_FORMATS Standalone)
endif()

set(JS_DIR ${JUCE_DIR}/modules/juce_gui_extra/native/javascript)
juce_add_binary_data(DubSirenUi SOURCES
    ui/index.html
    ui/mandala.webp
    ui/octo.webp
    ui/fonts/barlow-500.woff2
    ui/fonts/barlow-700.woff2
    ui/fonts/berkshire-swash.woff2
    ${JS_DIR}/index.js
    ${JS_DIR}/check_native_interop.js)
set_target_properties(DubSirenUi PROPERTIES POSITION_INDEPENDENT_CODE ON)

function(dubsiren_plugin target name code fx)
    if(fx)
        set(synth FALSE)
        set(midi FALSE)
        set(category Fx Delay)
    else()
        set(synth TRUE)
        set(midi TRUE)
        set(category Instrument Synth)
    endif()

    juce_add_plugin(${target}
        PRODUCT_NAME "${name}"
        COMPANY_NAME "Johannes Geuder"
        BUNDLE_ID "de.johannesgeuder.${target}"
        PLUGIN_MANUFACTURER_CODE Jgdr
        PLUGIN_CODE ${code}
        FORMATS ${DUBSIREN_FORMATS}
        IS_SYNTH ${synth}
        NEEDS_MIDI_INPUT ${midi}
        NEEDS_MIDI_OUTPUT FALSE
        VST3_CATEGORIES ${category}
        NEEDS_WEB_BROWSER TRUE
        NEEDS_WEBVIEW2 TRUE
        COPY_PLUGIN_AFTER_BUILD FALSE)

    target_sources(${target} PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_compile_definitions(${target} PUBLIC
        DUBSIREN_FX=${fx}
        JUCE_WEB_BROWSER=1
        JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_link_libraries(${target} PRIVATE
        DubSirenUi
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_gui_extra
        PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
endfunction()

dubsiren_plugin(DubSiren "Dub Siren" Dsrn 0)
dubsiren_plugin(DubSirenFX "Dub Siren FX" Dsfx 1)

# Offline test: renders the engine to WAV files and checks levels.
option(DUBSIREN_TESTS "Build the engine test" OFF)
if(DUBSIREN_TESTS)
    juce_add_console_app(EngineTest)
    target_sources(EngineTest PRIVATE tests/EngineTest.cpp)
    target_compile_definitions(EngineTest PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(EngineTest PRIVATE juce::juce_dsp juce::juce_audio_formats juce::juce_recommended_config_flags)
endif()

# Host test: loads the built VST3s like a DAW (needs a display for the window check).
if(DUBSIREN_TESTS)
    juce_add_console_app(HostTest)
    target_sources(HostTest PRIVATE tests/HostTest.cpp)
    target_compile_definitions(HostTest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(HostTest PRIVATE juce::juce_audio_processors juce::juce_gui_extra juce::juce_recommended_config_flags)
endif()
