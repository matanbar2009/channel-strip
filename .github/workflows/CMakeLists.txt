cmake_minimum_required(VERSION 3.22)
project(ChannelStrip VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)

include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(ChannelStrip
    PRODUCT_NAME "Channel Strip"
    COMPANY_NAME "MyStudio"
    PLUGIN_MANUFACTURER_CODE Msto
    PLUGIN_CODE Chst
    FORMATS AU)

target_sources(ChannelStrip PRIVATE Plugin.cpp)
target_compile_definitions(ChannelStrip PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(ChannelStrip PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
