cmake_minimum_required(VERSION 3.22)
project(AetherMix VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(AETHERMIX_BUILD_TESTS "Build unit, regression and benchmark programs" ON)

include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.10 GIT_SHALLOW TRUE)
# SQLite is public domain. The hash is the SHA3-256 published on sqlite.org/download.html.
FetchContent_Declare(sqlite
    URL https://sqlite.org/2026/sqlite-amalgamation-3550000.zip
    URL_HASH SHA3_256=d1ae05ff834bde94ce8d795034d3727ea12fae09711b96703539ba580b824214)
FetchContent_MakeAvailable(JUCE sqlite)
add_library(aethermix_sqlite STATIC ${sqlite_SOURCE_DIR}/sqlite3.c)
target_include_directories(aethermix_sqlite SYSTEM PUBLIC ${sqlite_SOURCE_DIR})
target_compile_definitions(aethermix_sqlite PRIVATE SQLITE_OMIT_LOAD_EXTENSION SQLITE_DQS=0)
set_target_properties(aethermix_sqlite PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(AETHERMIX_SOURCES
    Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/dsp/ChannelStrip.cpp
    Source/analysis/MaskingDetector.cpp Source/analysis/SpectrumAnalyser.cpp Source/data/PresetStore.cpp)
list(TRANSFORM AETHERMIX_SOURCES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/)
set(AETHERMIX_JUCE juce::juce_audio_utils juce::juce_dsp juce::juce_gui_extra juce::juce_recommended_config_flags)

juce_add_plugin(AetherMix COMPANY_NAME "Aether Audio" BUNDLE_ID "com.aetheraudio.aethermix"
    PLUGIN_MANUFACTURER_CODE Aeth PLUGIN_CODE Aem1 FORMATS VST3 PRODUCT_NAME "AetherMix"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE COPY_PLUGIN_AFTER_BUILD FALSE)
juce_generate_juce_header(AetherMix)
target_sources(AetherMix PRIVATE ${AETHERMIX_SOURCES})
target_include_directories(AetherMix PRIVATE Source)
target_compile_definitions(AetherMix PUBLIC JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(AetherMix PRIVATE aethermix_sqlite ${AETHERMIX_JUCE} juce::juce_recommended_warning_flags)

if(AETHERMIX_BUILD_TESTS)
    enable_testing()
    # Console programs that compile the plugin sources directly, so no DAW is needed.
    function(aethermix_test_program name)
        juce_add_console_app(${name} PRODUCT_NAME ${name})
        juce_generate_juce_header(${name})
        target_sources(${name} PRIVATE ${ARGN})
        target_compile_definitions(${name} PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
        target_link_libraries(${name} PRIVATE aethermix_sqlite ${AETHERMIX_JUCE})
    endfunction()

    aethermix_test_program(UnitTests Tests/UnitTests.cpp ${AETHERMIX_SOURCES})
    target_include_directories(UnitTests PRIVATE Source)
    # The same harness is built twice: against the untouched v0.2 baseline and the enhanced plugin.
    aethermix_test_program(HarnessEnhanced Tests/Harness.cpp ${AETHERMIX_SOURCES})
    target_include_directories(HarnessEnhanced PRIVATE Source)
    aethermix_test_program(HarnessOriginal Tests/Harness.cpp
        Tests/baseline_v0_2/PluginProcessor.cpp Tests/baseline_v0_2/PluginEditor.cpp)
    target_include_directories(HarnessOriginal PRIVATE Tests/baseline_v0_2)

    aethermix_test_program(HostTest Tests/HostTest.cpp)
    target_compile_definitions(HostTest PRIVATE JUCE_PLUGINHOST_VST3=1)
    add_dependencies(HostTest AetherMix_VST3)

    add_test(NAME unit COMMAND UnitTests)
    add_test(NAME vst3_host COMMAND HostTest "$<TARGET_FILE:AetherMix_VST3>")
    foreach(rate 44100 48000 96000)
        add_test(NAME render_original_${rate} COMMAND HarnessOriginal render original_${rate}.raw ${rate} 512)
        add_test(NAME render_enhanced_${rate} COMMAND HarnessEnhanced render enhanced_${rate}.raw ${rate} 512)
        add_test(NAME audio_unchanged_${rate} COMMAND HarnessEnhanced compare original_${rate}.raw enhanced_${rate}.raw)
        set_tests_properties(render_original_${rate} render_enhanced_${rate} PROPERTIES FIXTURES_SETUP audio_${rate})
        set_tests_properties(audio_unchanged_${rate} PROPERTIES FIXTURES_REQUIRED audio_${rate})
    endforeach()
    # Needs the MSVC debug runtime; reported as skipped in other builds.
    add_test(NAME no_audio_thread_allocations COMMAND HarnessEnhanced allocs 0)
    set_tests_properties(no_audio_thread_allocations PROPERTIES SKIP_RETURN_CODE 77)
endif()
