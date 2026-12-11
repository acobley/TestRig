cmake_minimum_required(VERSION 3.22)

#-----------------------------------------------------------------------------
# TestRig - tests a VST3 instrument for aliasing, denormals and NaN/Inf, and
# draws the results. Same layout as SimpleDaw: JUCE 8.0.10, fetched once.
#-----------------------------------------------------------------------------
set(APP_NAME        "TestRig")
set(APP_VERSION     "0.1.0")
set(COMPANY_NAME    "AE Cobley")
set(BUNDLE_ID       "com.aecobley.testrig")

# Universal (arm64 + x86_64) for macOS 11+, set BEFORE project() (see SimpleDaw
# for why), so it runs on an Intel Mac too.
if(CMAKE_HOST_APPLE)
    if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS" FORCE)
    endif()
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary" FORCE)
    endif()
endif()

project(TestRig VERSION ${APP_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(TESTRIG_FIXTURE "Build FaultySynth and FaultyFX, the deliberately broken plug-ins the tests are checked against" ON)

#-----------------------------------------------------------------------------
# JUCE: -DJUCE_DIR=/path/to/JUCE for a local checkout, else fetched.
# (SimpleDaw's copy works: JUCE_DIR=../SimpleDaw/build/_deps/juce-src ./build.sh)
#-----------------------------------------------------------------------------
set(JUCE_DIR "" CACHE PATH "Path to a local JUCE checkout (optional)")

#-----------------------------------------------------------------------------
# Keep this machine's paths out of the binaries (assert messages and
# __FILE__ otherwise carry /Users/<you>/...): source, JUCE and build folders
# become short relative names. Set before JUCE is added so its code gets it too.
#-----------------------------------------------------------------------------
include(CheckCXXCompilerFlag)
check_cxx_compiler_flag("-ffile-prefix-map=a=b" TESTRIG_HAS_PREFIX_MAP)
if(TESTRIG_HAS_PREFIX_MAP)
    set(_prefix_maps "${CMAKE_BINARY_DIR}=build" "${CMAKE_SOURCE_DIR}=testrig")
    if(JUCE_DIR)
        get_filename_component(_juce_real "${JUCE_DIR}" REALPATH BASE_DIR "${CMAKE_SOURCE_DIR}")
        get_filename_component(_juce_abs "${JUCE_DIR}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")
        list(PREPEND _prefix_maps "${_juce_real}=juce" "${_juce_abs}=juce")
    endif()
    # most specific first: the build folder is inside the source folder
    foreach(_m IN LISTS _prefix_maps)
        add_compile_options("-ffile-prefix-map=${_m}")
    endforeach()
endif()
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE)
    set(_juce_src "${JUCE_DIR}")
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.10
        GIT_SHALLOW    ON)
    FetchContent_MakeAvailable(JUCE)
    set(_juce_src "${juce_SOURCE_DIR}")
endif()

# JUCE's VST3 MIDI CC mapping bug (cmake/patch-juce.cmake, as in SimpleDaw)
execute_process(COMMAND "${CMAKE_COMMAND}" -DJUCE_SRC=${_juce_src} -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patch-juce.cmake")

foreach(ext cpp mm)
    set_source_files_properties(
        "${_juce_src}/modules/juce_audio_processors/juce_audio_processors.${ext}"
        PROPERTIES COMPILE_OPTIONS "-Wno-deprecated-declarations")
endforeach()

# The engine: hosting, the tests and the analysis. No GUI.
set(ENGINE_SOURCES
    Source/TestRunner.cpp
    Source/HarmonicAnalysis.cpp
    Source/FreqResponse.cpp
    Source/ReportText.cpp)

set(HOST_DEFINITIONS
    JUCE_PLUGINHOST_VST3=1
    $<$<PLATFORM_ID:Darwin>:JUCE_PLUGINHOST_AU=1>
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)

#-----------------------------------------------------------------------------
# The app
#-----------------------------------------------------------------------------
juce_add_gui_app(TestRig
    PRODUCT_NAME    "${APP_NAME}"
    VERSION         ${APP_VERSION}
    COMPANY_NAME    "${COMPANY_NAME}"
    BUNDLE_ID       ${BUNDLE_ID}
    # made by tools/make-icon.py; juceaide renders the SVG into the .icns
    ICON_BIG        "${CMAKE_CURRENT_SOURCE_DIR}/Resources/TestRigIcon.svg"
    ICON_SMALL      "${CMAKE_CURRENT_SOURCE_DIR}/Resources/TestRigIcon.svg")

target_sources(TestRig PRIVATE
    ${ENGINE_SOURCES}
    Source/Main.cpp
    Source/MainComponent.cpp
    Source/PluginPicker.cpp
    Source/Theme.cpp
    Source/SummaryView.cpp
    Source/AliasView.cpp
    Source/DenormalView.cpp
    Source/NaNView.cpp
    Source/ResponseView.cpp
    Source/SettingsView.cpp
    Source/PdfWriter.cpp
    Source/ReportPdf.cpp)

target_compile_definitions(TestRig PRIVATE
    ${HOST_DEFINITIONS}
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:TestRig,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:TestRig,JUCE_VERSION>")

target_link_libraries(TestRig PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_gui_extra
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

#-----------------------------------------------------------------------------
# TestRigCli: the same tests, from a terminal or a script
#-----------------------------------------------------------------------------
juce_add_console_app(TestRigCli PRODUCT_NAME "TestRigCli")
target_sources(TestRigCli PRIVATE ${ENGINE_SOURCES} tools/TestRigCli.cpp)
target_compile_definitions(TestRigCli PRIVATE ${HOST_DEFINITIONS}
    JUCE_MODAL_LOOPS_PERMITTED=1)   # pumps the message loop while a plug-in loads
target_link_libraries(TestRigCli PRIVATE
    juce::juce_audio_processors
    juce::juce_dsp
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
if(APPLE)
    # AU hosting refers to AUGenericView; the GUI app gets CoreAudioKit via
    # juce_audio_utils, a console app does not
    target_link_libraries(TestRigCli PRIVATE "-framework CoreAudioKit")
endif()

#-----------------------------------------------------------------------------
# Unit tests of the analysis, on synthetic signals
#-----------------------------------------------------------------------------
juce_add_console_app(TestRigAnalysisTests PRODUCT_NAME "TestRigAnalysisTests")
target_sources(TestRigAnalysisTests PRIVATE Source/HarmonicAnalysis.cpp Source/FreqResponse.cpp tests/AnalysisTests.cpp)
target_compile_definitions(TestRigAnalysisTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(TestRigAnalysisTests PRIVATE
    juce::juce_audio_processors
    juce::juce_dsp
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

#-----------------------------------------------------------------------------
# FaultySynth: a VST3 instrument with switchable faults (tests/FaultySynth)
#-----------------------------------------------------------------------------
if(TESTRIG_FIXTURE)
    juce_add_plugin(FaultySynth
        COMPANY_NAME        "${COMPANY_NAME}"
        PLUGIN_MANUFACTURER_CODE Aeco
        PLUGIN_CODE         Ftsy
        IS_SYNTH            TRUE
        NEEDS_MIDI_INPUT    TRUE
        FORMATS             VST3
        PRODUCT_NAME        "FaultySynth"
        BUNDLE_ID           com.aecobley.faultysynth
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(FaultySynth PRIVATE tests/FaultySynth/FaultySynth.cpp)
    target_compile_definitions(FaultySynth PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(FaultySynth PRIVATE
        juce::juce_audio_utils
        PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

    # FaultyFX: the effect counterpart (tests/FaultyFX)
    juce_add_plugin(FaultyFX
        COMPANY_NAME        "${COMPANY_NAME}"
        PLUGIN_MANUFACTURER_CODE Aeco
        PLUGIN_CODE         Ftfx
        IS_SYNTH            FALSE
        NEEDS_MIDI_INPUT    FALSE
        FORMATS             VST3
        PRODUCT_NAME        "FaultyFX"
        BUNDLE_ID           com.aecobley.faultyfx
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(FaultyFX PRIVATE tests/FaultyFX/FaultyFX.cpp)
    target_compile_definitions(FaultyFX PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(FaultyFX PRIVATE
        juce::juce_audio_utils
        PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
endif()
