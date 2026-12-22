cmake_minimum_required(VERSION 3.28)

project(Prisme VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static C++ runtime: the .vst3 must load on a PC without any redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# JUCE is downloaded on the first configure, unless a local checkout is given.
set(PRISME_JUCE_DIR "" CACHE PATH "Existing JUCE 9 checkout (optional)")
if(PRISME_JUCE_DIR)
    add_subdirectory("${PRISME_JUCE_DIR}" "${CMAKE_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.7
        GIT_SHALLOW TRUE
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(JUCE)
endif()

set(PRISME_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

set(PRISME_DSP
    Source/dsp/Analyzer.cpp
    Source/dsp/AnalysisService.cpp)

file(GLOB PRISME_GFX CONFIGURE_DEPENDS Source/gfx/*.cpp Source/gfx/modes/*.cpp)
file(GLOB PRISME_UI CONFIGURE_DEPENDS Source/ui/*.cpp)

# The analyser is the only hot loop on the CPU, and has no NaN/Inf semantics to keep.
if(MSVC)
    set_source_files_properties(Source/dsp/Analyzer.cpp PROPERTIES COMPILE_OPTIONS "/fp:fast;/O2")
    add_compile_options(/utf-8 /MP)
endif()

# --- plugin -----------------------------------------------------------------
juce_add_plugin(Prisme
    PRODUCT_NAME "Prisme"
    COMPANY_NAME "Prisme Audio"
    BUNDLE_ID "com.prismeaudio.prisme"
    PLUGIN_MANUFACTURER_CODE Prsm
    PLUGIN_CODE Prs1
    FORMATS VST3 Standalone
    VST3_CATEGORIES Fx Analyzer
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Prisme PRIVATE
    ${PRISME_DSP} ${PRISME_GFX} ${PRISME_UI}
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)
target_include_directories(Prisme PRIVATE Source)
target_compile_definitions(Prisme PUBLIC ${PRISME_DEFS})
target_link_libraries(Prisme
    PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_opengl
    PUBLIC juce::juce_recommended_config_flags)

# Whole-program optimisation for the delivered binary; off while developing, it triples link time.
option(PRISME_LTO "Link-time optimisation" OFF)
if(PRISME_LTO)
    target_link_libraries(Prisme PUBLIC juce::juce_recommended_lto_flags)
endif()

# --- DSP ground-truth tests -------------------------------------------------
juce_add_console_app(PrismeDspTests PRODUCT_NAME "PrismeDspTests")
target_sources(PrismeDspTests PRIVATE ${PRISME_DSP} Tests/DspTests.cpp)
target_include_directories(PrismeDspTests PRIVATE Source)
target_compile_definitions(PrismeDspTests PRIVATE ${PRISME_DEFS})
target_link_libraries(PrismeDspTests PRIVATE juce::juce_dsp juce::juce_recommended_config_flags)

# --- offscreen renderer: feeds audio, saves PNGs, measures cost -------------
juce_add_console_app(PrismeRender PRODUCT_NAME "PrismeRender")
target_sources(PrismeRender PRIVATE ${PRISME_DSP} ${PRISME_GFX} Tests/RenderHarness.cpp)
target_include_directories(PrismeRender PRIVATE Source)
target_compile_definitions(PrismeRender PRIVATE ${PRISME_DEFS})
target_link_libraries(PrismeRender PRIVATE juce::juce_dsp juce::juce_opengl juce::juce_recommended_config_flags)

# --- minimal VST3 host: loads the built plugin the way a DAW does ------------
juce_add_gui_app(PrismeHost PRODUCT_NAME "PrismeHost")
target_sources(PrismeHost PRIVATE Tests/HostHarness.cpp)
target_compile_definitions(PrismeHost PRIVATE ${PRISME_DEFS} JUCE_PLUGINHOST_VST3=1)
target_link_libraries(PrismeHost PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
