cmake_minimum_required(VERSION 3.24)
project(GainPrep VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(CTest)
add_library(GainPrepDSP STATIC Source/dsp/GainAnalyzer.cpp)
target_include_directories(GainPrepDSP PUBLIC Source)
set_target_properties(GainPrepDSP PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(BUILD_TESTING)
    add_executable(GainPrepDspTests Tests/DspTests.cpp)
    target_link_libraries(GainPrepDspTests PRIVATE GainPrepDSP)
    add_test(NAME DSP COMMAND GainPrepDspTests)
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    URL https://codeload.github.com/juce-framework/JUCE/tar.gz/2cdfca8feb300fb424002ba2c2751569e5bacb64
    URL_HASH SHA256=814019716960a16f8f850a1593eeb56e2f21910aff2d673f7d3513b4ebaf251d)
FetchContent_Declare(clap_juce_extensions
    GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
    GIT_TAG cacbc07d54a86f35c2c4430ab37cdb57b6b746da)
FetchContent_MakeAvailable(JUCE clap_juce_extensions)

juce_add_plugin(GainPrep
    COMPANY_NAME "Warf"
    BUNDLE_ID com.warfarcana.GainPrep.Vst3
    PLUGIN_MANUFACTURER_CODE Warf
    PLUGIN_CODE GnPr
    FORMATS VST3
    VST3_CATEGORIES Fx Tools
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(GainPrep PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(GainPrep PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(GainPrep PRIVATE GainPrepDSP juce::juce_audio_processors
    PUBLIC juce::juce_recommended_config_flags)

clap_juce_extensions_plugin(TARGET GainPrep
    CLAP_ID com.warfarcana.GainPrep
    CLAP_USE_JUCE_PARAMETER_RANGES ALL
    CLAP_FEATURES audio-effect utility mono stereo)

# The pinned wrapper reports only the default bus and omits stepped choices.
# Adapt a private build copy, including when using a shared local checkout.
find_package(Git REQUIRED)
set(wrapper "${CMAKE_CURRENT_BINARY_DIR}/gainprep-clap")
set(original "${clap_juce_extensions_SOURCE_DIR}/src/wrapper")
file(MAKE_DIRECTORY "${wrapper}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/clap.patch" "${original}/clap-juce-wrapper.cpp")
execute_process(COMMAND "${CMAKE_COMMAND}" -E copy
    "${original}/clap-juce-wrapper.cpp" "${wrapper}/clap-juce-wrapper.cpp"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${GIT_EXECUTABLE}" --git-dir=. apply
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/clap.patch"
    WORKING_DIRECTORY "${wrapper}" COMMAND_ERROR_IS_FATAL ANY)
if(APPLE)
    configure_file("${original}/clap-juce-mac.mm" "${wrapper}/clap-juce-mac.mm" COPYONLY)
    set_property(TARGET clap_juce_sources PROPERTY INTERFACE_SOURCES "${wrapper}/clap-juce-mac.mm")
else()
    set_property(TARGET clap_juce_sources PROPERTY INTERFACE_SOURCES "${wrapper}/clap-juce-wrapper.cpp")
endif()

if(BUILD_TESTING AND APPLE)
    add_executable(GainPrepClapTests Tests/ClapTests.cpp)
    target_link_libraries(GainPrepClapTests PRIVATE clap-core "-framework CoreFoundation")
    add_dependencies(GainPrepClapTests GainPrep_CLAP)
    add_test(NAME CLAP COMMAND GainPrepClapTests $<TARGET_FILE:GainPrep_CLAP>)
endif()

if(APPLE)
    # The CLAP wrapper defaults the bundle identifier to the CLAP ID.
    set_property(TARGET GainPrep_CLAP PROPERTY MACOSX_BUNDLE_GUI_IDENTIFIER
        "com.warfarcana.GainPrep.Clap")

    # Seal the complete bundles after JUCE has generated moduleinfo.json.
    foreach(plugin IN ITEMS GainPrep_VST3 GainPrep_CLAP)
        add_custom_command(TARGET ${plugin} POST_BUILD
            COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:${plugin}>"
            VERBATIM)
    endforeach()
endif()

if(BUILD_TESTING)
    add_executable(GainPrepVstTests Tests/VstTests.cpp)
    target_compile_definitions(GainPrepVstTests PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_USE_CURL=0)
    target_link_libraries(GainPrepVstTests PRIVATE juce::juce_audio_processors_headless)
    add_dependencies(GainPrepVstTests GainPrep_VST3)
    add_test(NAME VST3 COMMAND GainPrepVstTests
        "$<GENEX_EVAL:$<TARGET_PROPERTY:GainPrep_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
endif()
