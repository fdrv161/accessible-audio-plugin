cmake_minimum_required(VERSION 3.22)
project(AccessibleAudioPluginTemplatesTest VERSION 1.0.0 LANGUAGES C CXX)

set(JUCE_TAG "9.0.7" CACHE STRING "JUCE git tag to compile templates against")

enable_testing()

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG ${JUCE_TAG}
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_console_app(templates_compile_test
    PRODUCT_NAME "TemplatesCompileTest")

target_sources(templates_compile_test PRIVATE
    test_templates.cpp
    ../../assets/templates/ScreenReaderAnnouncer.cpp)

target_include_directories(templates_compile_test PRIVATE
    ../../assets/templates)

target_compile_features(templates_compile_test PRIVATE cxx_std_20)
target_compile_options(templates_compile_test PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

add_test(NAME templates_runtime_tests COMMAND templates_compile_test)

target_compile_definitions(templates_compile_test PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)

target_link_libraries(templates_compile_test PRIVATE
    juce::juce_audio_processors
    juce::juce_gui_basics
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
