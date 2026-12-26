cmake_minimum_required(VERSION 3.22)
if(NOT VER)
  set(VER 0.6.0)
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
cmake_policy(SET CMP0091 NEW)
project(OpenLab VERSION ${VER})
set(CMAKE_CXX_STANDARD 17)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
juce_add_gui_app(OpenLab PRODUCT_NAME "OpenLab"
  ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/icon.png"
  MICROPHONE_PERMISSION_ENABLED TRUE
  MICROPHONE_PERMISSION_TEXT "OpenLab needs the microphone to record.")
juce_generate_juce_header(OpenLab)
target_sources(OpenLab PRIVATE Source/Main.cpp)
target_compile_definitions(OpenLab PRIVATE JUCE_USE_CURL=1 JUCE_LOAD_CURL_SYMBOLS_LAZILY=1 JUCE_WEB_BROWSER=0 JUCE_USE_MP3AUDIOFORMAT=1)
target_link_libraries(OpenLab PRIVATE juce::juce_audio_utils juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags)
if(WIN32)
  target_sources(OpenLab PRIVATE Source/Audio/M4aWindows.cpp)
  target_link_libraries(OpenLab PRIVATE mfplat mfreadwrite mfuuid)
endif()
