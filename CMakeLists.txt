cmake_minimum_required(VERSION 3.22)

#-----------------------------------------------------------------------------
# TestRig - tests a VST3 instrument for aliasing, denormals and NaN/Inf, and
# draws the results. Same layout as SimpleDaw: JUCE 8.0.10, fetched once.
#-----------------------------------------------------------------------------
set(APP_NAME        "TestRig")
set(APP_VERSION     "0.1.6")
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

# Windows: link the C++ runtime statically, so TestRig.exe runs on a PC without
# the Visual C++ Redistributable. Set before JUCE is added, so all of it agrees.
# No /arch flag: MSVC's default x64 baseline (SSE2) runs on old PCs too.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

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

# The same script gives TestRig a hosted VST3's edit controller, for its
# parameters' read-only flag: used only if the patch is in. The VST3 SDK's
# interface headers (JUCE's copy) declare ParameterInfo.
file(READ "${_juce_src}/modules/juce_audio_processors/utilities/juce_ExtensionsVisitor.h" _ev_text)
string(FIND "${_ev_text}" "getIEditControllerPtr" _ev_at)
if(_ev_at GREATER -1)
    set(_vst3_edit_controller TESTRIG_VST3_EDIT_CONTROLLER=1)
else()
    set(_vst3_edit_controller TESTRIG_VST3_EDIT_CONTROLLER=0)
endif()
set(VST3_SDK_INCLUDE "${_juce_src}/modules/juce_audio_processors/format_types/VST3_SDK")

if(NOT MSVC)
    foreach(ext cpp mm)
        set_source_files_properties(
            "${_juce_src}/modules/juce_audio_processors/juce_audio_processors.${ext}"
            PROPERTIES COMPILE_OPTIONS "-Wno-deprecated-declarations")
    endforeach()
endif()

# The engine: hosting, the tests and the analysis. No GUI.
set(ENGINE_SOURCES
    Source/TestRunner.cpp
    Source/CrashNote.cpp
    Source/ExtInput.cpp
    Source/ParamFlags.cpp
    Source/HarmonicAnalysis.cpp
    Source/DistortionAnalysis.cpp
    Source/FreqResponse.cpp
    Source/ParamNoise.cpp
    Source/ReportText.cpp
    Source/PluginScan.cpp
    Source/BuildInfo.cpp
    Source/MachineInfo.cpp)

# Audio Units are macOS-only: Windows hosts VST3 only
if(APPLE)
    set(_host_au JUCE_PLUGINHOST_AU=1)
else()
    set(_host_au JUCE_PLUGINHOST_AU=0)
endif()
set(HOST_DEFINITIONS
    TESTRIG_VERSION="${APP_VERSION}"
    JUCE_PLUGINHOST_VST3=1
    ${_vst3_edit_controller}
    ${_host_au}
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)

#-----------------------------------------------------------------------------
# The git commit, for the About box and TestRigCli --version: stamped on every
# build (so it is the commit built, not the one configured at), rewritten only
# when it changes. Also run once now, so the header exists. (As WornVinyl.)
#-----------------------------------------------------------------------------
find_package(Git QUIET)
set(TESTRIG_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(TESTRIG_GIT_HEADER "${TESTRIG_GENERATED_DIR}/TestRigGitVersion.h")
set(_testrig_git_cmd "${CMAKE_COMMAND}" "-DSRC=${CMAKE_CURRENT_SOURCE_DIR}" "-DOUT=${TESTRIG_GIT_HEADER}"
    "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/git-version.cmake")
file(MAKE_DIRECTORY "${TESTRIG_GENERATED_DIR}")
execute_process(COMMAND ${_testrig_git_cmd})
add_custom_target(TestRigGitVersion
    COMMAND ${_testrig_git_cmd}
    BYPRODUCTS "${TESTRIG_GIT_HEADER}"
    COMMENT "TestRig: stamping the git commit for About and --version"
    VERBATIM)

# The icon, for the About box
juce_add_binary_data(TestRigResources SOURCES Resources/TestRigIcon.svg)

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
    Source/SelectableText.cpp
    Source/SummaryView.cpp
    Source/AliasView.cpp
    Source/DenormalView.cpp
    Source/NaNView.cpp
    Source/ResponseView.cpp
    Source/DistortionView.cpp
    Source/ParamNoiseView.cpp
    Source/SettingsView.cpp
    Source/PdfWriter.cpp
    Source/ReportPdf.cpp
    Source/AboutBox.cpp)

target_compile_definitions(TestRig PRIVATE
    ${HOST_DEFINITIONS}
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:TestRig,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:TestRig,JUCE_VERSION>")

add_dependencies(TestRig TestRigGitVersion)
target_include_directories(TestRig PRIVATE "${TESTRIG_GENERATED_DIR}")
target_include_directories(TestRig SYSTEM PRIVATE "${VST3_SDK_INCLUDE}")

target_link_libraries(TestRig PRIVATE
    TestRigResources
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_gui_extra
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

# Sign the whole app, ad hoc. The linker signs only the executable, which
# leaves the bundle unsealed, and to macOS's checks that's an app that isn't
# signed at all. Some plug-ins check their host's signature as part of their
# licensing: KORG's M1 and MS-20 came up in demo mode in a local build of
# TestRig, and registered once it was signed like this (SimpleDaw does the
# same). The installer re-signs with the Developer ID.
if(APPLE)
    add_custom_command(TARGET TestRig POST_BUILD
        # Finder info or other extended attributes in the bundle stop codesign
        COMMAND xattr -cr "$<TARGET_BUNDLE_DIR:TestRig>"
        COMMAND codesign --force --sign - --identifier "${BUNDLE_ID}" "$<TARGET_BUNDLE_DIR:TestRig>"
        COMMENT "Signing TestRig.app (ad hoc)"
        VERBATIM)
endif()

#-----------------------------------------------------------------------------
# TestRigCli: the same tests, from a terminal or a script
#-----------------------------------------------------------------------------
juce_add_console_app(TestRigCli PRODUCT_NAME "TestRigCli")
target_sources(TestRigCli PRIVATE ${ENGINE_SOURCES} tools/TestRigCli.cpp)
add_dependencies(TestRigCli TestRigGitVersion)
if(APPLE)
    # as the app above, for the same plug-ins
    add_custom_command(TARGET TestRigCli POST_BUILD
        COMMAND codesign --force --sign - --identifier "com.aecobley.testrigcli" "$<TARGET_FILE:TestRigCli>"
        COMMENT "Signing TestRigCli (ad hoc)"
        VERBATIM)
endif()
target_include_directories(TestRigCli PRIVATE "${TESTRIG_GENERATED_DIR}")
target_include_directories(TestRigCli SYSTEM PRIVATE "${VST3_SDK_INCLUDE}")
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
target_sources(TestRigAnalysisTests PRIVATE Source/ExtInput.cpp Source/HarmonicAnalysis.cpp Source/DistortionAnalysis.cpp Source/FreqResponse.cpp Source/ParamNoise.cpp Source/BuildInfo.cpp Source/MachineInfo.cpp tests/AnalysisTests.cpp)
add_dependencies(TestRigAnalysisTests TestRigGitVersion)
target_include_directories(TestRigAnalysisTests PRIVATE "${TESTRIG_GENERATED_DIR}")
target_compile_definitions(TestRigAnalysisTests PRIVATE TESTRIG_VERSION="${APP_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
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

    # SidechainSynth: an instrument with a side-chain input, off by default,
    # through a low-pass and a note-gated amp (tests/SidechainSynth): the
    # --as-effect tests are checked against it
    juce_add_plugin(SidechainSynth
        COMPANY_NAME        "${COMPANY_NAME}"
        PLUGIN_MANUFACTURER_CODE Aeco
        PLUGIN_CODE         Scsy
        IS_SYNTH            TRUE
        NEEDS_MIDI_INPUT    TRUE
        FORMATS             VST3
        PRODUCT_NAME        "SidechainSynth"
        BUNDLE_ID           com.aecobley.sidechainsynth
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(SidechainSynth PRIVATE tests/SidechainSynth/SidechainSynth.cpp)
    target_compile_definitions(SidechainSynth PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(SidechainSynth PRIVATE
        juce::juce_audio_utils
        PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
endif()

#-----------------------------------------------------------------------------
# CTest: ctest --test-dir build -C Release  (the same checks as build.sh --test)
#-----------------------------------------------------------------------------
enable_testing()
add_test(NAME analysis COMMAND TestRigAnalysisTests)

if(TESTRIG_FIXTURE)
    # One TestRigCli run against a fixture: ARGS and EXPECT are @@-separated,
    # EXPECT is regexes that must each match a line (cmake/run-cli-test.cmake)
    function(testrig_cli_test name plugin expect_exit args expect)
        add_test(NAME ${name}
                 COMMAND "${CMAKE_COMMAND}"
                         "-DCLI=$<TARGET_FILE:TestRigCli>"
                         "-DPLUGIN=$<TARGET_FILE_DIR:${plugin}>/VST3/${plugin}.vst3"
                         "-DARGS=${args}"
                         "-DEXPECT_EXIT=${expect_exit}"
                         "-DEXPECT=${expect}"
                         -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/run-cli-test.cmake")
        set_tests_properties(${name} PROPERTIES TIMEOUT 600)
    endfunction()

    testrig_cli_test(faultysynth-fails FaultySynth 1
        "--step@@6@@--tail@@8" "^OVERALL: FAIL")
    testrig_cli_test(faultysynth-honest-denormals-pass FaultySynth 0
        "--only@@denormals@@--tail@@8@@--set@@Denormal trap=0"
        "^Denormals \\[PASS\\]@@^Tested on (macOS|Windows) [^;]*[0-9][^;]*; .*[0-9]+ cores?; [0-9]+ GB memory; TestRig running as ")
    testrig_cli_test(faultysynth-state-restored FaultySynth 0
        "--only@@denormals@@--tail@@8@@--set@@Denormal trap=0@@--set@@Not saved=1"
        "^OVERALL: PASS@@didn't bring back: Not saved \\(High -> Low\\)\\. TestRig set it back@@^    1 read-only \\(live\\).*: Meter@@^After the run: Denormal trap = Off@@^After the run: Not saved = High@@^    Not saved = High  \\(default Low\\)")
    # Parameter noise (--param-sweep, a run of its own): Level is applied
    # unsmoothed (clicks), Cutoff is a one-pole's coefficient (no step in
    # the output), Resonance at 1 blows up. A dark patch, as the README says
    testrig_cli_test(faultysynth-param-noise FaultySynth 1
        "--param-sweep@@Level,Cutoff,Resonance@@--set@@Oscillator=PolyBLEP saw@@--set@@Cutoff=0.1@@--set@@Denormal trap=0"
        "^Param noise  \\[FAIL\\]  3 parameters moved: 2 clicks, 1 clean@@^    FAIL  Level: A click@@^    FAIL  Resonance: [0-9]+ NaN/Inf samples@@^    PASS  Cutoff: Nothing stands out@@^After the run: Cutoff = 0\\.10? ")
    testrig_cli_test(faultysynth-param-noise-bright-saw FaultySynth 1
        "--param-sweep@@Level@@--set@@Denormal trap=0" "^    FAIL  Level: A click")
    testrig_cli_test(param-noise-filter-matches-nothing FaultySynth 0
        "--param-sweep@@nosuchparameter" "^Param noise  \\[WARN\\]  No parameter's name contains nosuchparameter")
    testrig_cli_test(faultyfx-fails FaultyFX 1
        "--step@@6@@--tail@@8" "^OVERALL: FAIL")
    testrig_cli_test(faultyfx-honest-passes FaultyFX 0
        "--only@@aliasing,denormals@@--step@@6@@--tail@@8@@--set@@Drive=0@@--set@@Denormal trap=0" "^OVERALL: PASS")
    testrig_cli_test(faultyfx-latency-lie-warns FaultyFX 0
        "--only@@response@@--set@@Drive=0@@--set@@Denormal trap=0" "^Response  \\[WARN\\]")
    # --list finds both fixtures in their build folders (any order, any platform)
    add_test(NAME list-finds-fixtures
             COMMAND "${CMAKE_COMMAND}"
                     "-DCLI=$<TARGET_FILE:TestRigCli>"
                     "-DPLUGIN=--list"
                     "-DARGS=--path@@$<TARGET_FILE_DIR:FaultySynth>/VST3@@--path@@$<TARGET_FILE_DIR:FaultyFX>/VST3"
                     "-DEXPECT_EXIT=0"
                     "-DEXPECT=^VST3 instrument  FaultySynth @@^VST3 effect      FaultyFX @@^2 plug-ins: 1 instrument, 1 effect"
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/run-cli-test.cmake")
    set_tests_properties(list-finds-fixtures PROPERTIES TIMEOUT 300)

    add_test(NAME cli-version
             COMMAND "${CMAKE_COMMAND}" "-DCLI=$<TARGET_FILE:TestRigCli>" "-DPLUGIN=--version" "-DARGS="
                     "-DEXPECT_EXIT=0" "-DEXPECT=^TestRig ${APP_VERSION} \\("
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/run-cli-test.cmake")

    # An instrument with a side-chain input, tested as an effect through it
    testrig_cli_test(sidechain-as-effect-lowpass SidechainSynth 0
        "--as-effect@@--only@@response@@--rates@@44100"
        "^Ext input \\[PASS\\]  Instrument tested as an effect through its \"Sidechain\" input@@^Response  \\[PASS\\].*a high cut at@@^OVERALL: PASS")
    testrig_cli_test(sidechain-input-cut-off-is-reported SidechainSynth 2
        "--as-effect@@--only@@response@@--rates@@44100@@--set@@Input level=0"
        "^Ext input \\[FAIL\\]@@^ERROR: The external input isn't reaching the output")
    testrig_cli_test(sidechain-needs-the-held-note SidechainSynth 2
        "--as-effect@@--no-gate@@--only@@response@@--rates@@44100"
        "^ERROR: The external input isn't reaching the output.*No note was held")
    testrig_cli_test(sidechain-own-sound-warns SidechainSynth 0
        "--as-effect@@--only@@response@@--rates@@44100@@--set@@Osc level=0.5"
        "^Ext input \\[WARN\\]@@sound of its own")
    testrig_cli_test(sidechain-all-tests-pass SidechainSynth 0
        "--as-effect@@--step@@6@@--tail@@8" "^OVERALL: PASS@@^Distortion \\[INFO\\]")
    add_test(NAME list-tags-ext-in
             COMMAND "${CMAKE_COMMAND}"
                     "-DCLI=$<TARGET_FILE:TestRigCli>"
                     "-DPLUGIN=--list"
                     "-DARGS=--path@@$<TARGET_FILE_DIR:SidechainSynth>/VST3@@--path@@$<TARGET_FILE_DIR:FaultySynth>/VST3"
                     "-DEXPECT_EXIT=0"
                     "-DEXPECT=^VST3 instrument  SidechainSynth .*\\[ext in: \"Sidechain\"\\]@@^1 instrument has an audio input"
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/run-cli-test.cmake")
    set_tests_properties(list-tags-ext-in PROPERTIES TIMEOUT 300)

    testrig_cli_test(faultyfx-lowpass-passes FaultyFX 0
        "--only@@response@@--set@@Drive=0@@--set@@Denormal trap=0@@--set@@Latency lie=0@@--set@@Tone=0.5" "^Response  \\[PASS\\]")
endif()
