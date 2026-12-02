cmake_minimum_required(VERSION 3.22)
project(Duotone VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

set(FORMATS VST3 Standalone)
if(APPLE)
  list(APPEND FORMATS AU)
endif()

juce_add_plugin(Duotone
  PRODUCT_NAME "Duotone"
  COMPANY_NAME "MyAudio"
  PLUGIN_MANUFACTURER_CODE Myau
  PLUGIN_CODE Duot
  FORMATS ${FORMATS}
  VST3_CATEGORIES Fx Distortion)

target_sources(Duotone PRIVATE Source/Plugin.cpp)
target_compile_definitions(Duotone PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Duotone
  PRIVATE juce::juce_audio_utils juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
