cmake_minimum_required(VERSION 3.22)
project(NamLooper VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(CTest)
add_executable(engine-test tests/engine.cpp)
add_test(NAME engine-test COMMAND engine-test)
option(NAMLOOPER_PLUGIN "Build JUCE VST3" ON)
if(NAMLOOPER_PLUGIN)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/JUCE/CMakeLists.txt")
    add_subdirectory(vendor/JUCE)
  else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.12 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
  endif()
  juce_add_plugin(NamLooper
    COMPANY_NAME "NamChill235" PLUGIN_MANUFACTURER_CODE NmCh PLUGIN_CODE NmLp
    FORMATS VST3 PRODUCT_NAME "NamLooper"
    IS_SYNTH FALSE IS_MIDI_EFFECT FALSE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Tools)
  target_sources(NamLooper PRIVATE src/Plugin.cpp)
  target_compile_definitions(NamLooper PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=1)
  target_link_libraries(NamLooper PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
