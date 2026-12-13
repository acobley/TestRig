# Fixes a bug in JUCE's VST3 hosting (present in 8.0.10 and still in 9.0.3):
#
# StoredMidiMapping fills its CC -> parameter table with 0 rather than
# kNoParamId. For a VST3 that has no IMidiMapping of its own, the table is
# never filled in, so EVERY MIDI CC on every channel - mod wheel, sustain,
# All Notes Off - is sent to the plug-in as a change to parameter ID 0.
# (Same patch as SimpleDaw and LoopCreator.) TestRig sends CCs in its
# NaN/Inf edge cases, so without this they would move parameter 0 instead.
#
# Usage: cmake -DJUCE_SRC=<juce checkout> -P patch-juce.cmake
# Safe to run any number of times.

set(old "channel.resize (Steinberg::Vst::kCountCtrlNumber);")
set(new "channel.resize (Steinberg::Vst::kCountCtrlNumber, Steinberg::Vst::kNoParamId);")

file(GLOB_RECURSE candidates "${JUCE_SRC}/modules/*/format_types/juce_VST3Common.h")
set(found FALSE)

foreach(f IN LISTS candidates)
    file(READ "${f}" text)
    string(FIND "${text}" "${new}" already)
    string(FIND "${text}" "${old}" at)
    if(already GREATER -1)
        set(found TRUE)
    elseif(at GREATER -1)
        string(REPLACE "${old}" "${new}" text "${text}")
        file(WRITE "${f}" "${text}")
        message(STATUS "Patched JUCE's VST3 MIDI CC mapping in ${f}")
        set(found TRUE)
    endif()
endforeach()

if(NOT found)
    message(WARNING "TestRig: couldn't find JUCE's StoredMidiMapping to patch. If this JUCE "
                    "version hasn't fixed it, VST3 instruments without a MIDI mapping will see "
                    "every MIDI CC as a change to their first parameter.")
endif()

#-----------------------------------------------------------------------------
# Lets TestRig reach a hosted VST3's edit controller (present in 8.0.10).
#
# ExtensionsVisitor::VST3Client gives the IComponent only, and the
# controller's ParameterInfo flags (kIsReadOnly in particular) are behind it:
# JUCE's hosted parameter keeps only kCanAutomate (isAutomatable()). A
# read-only parameter - a meter, a "live" readout - is written by the
# plug-in itself and isn't part of its saved state, so TestRig must leave it
# out of its state round-trip check (TestRunner::findReadOnly). This adds
# getIEditControllerPtr(), with a default that returns nullptr so any other
# VST3Client still compiles. Additive: nothing else in JUCE changes.
#-----------------------------------------------------------------------------
set(ec_marker "getIEditControllerPtr")
set(ec_found_header FALSE)
set(ec_found_impl FALSE)

file(GLOB_RECURSE candidates "${JUCE_SRC}/modules/*/utilities/juce_ExtensionsVisitor.h")
foreach(f IN LISTS candidates)
    file(READ "${f}" text)
    string(FIND "${text}" "${ec_marker}" already)
    set(old_decl "    class IComponent;")
    set(old_fn "        virtual Steinberg::Vst::IComponent* getIComponentPtr() const noexcept = 0;")
    string(FIND "${text}" "${old_decl}" at_decl)
    string(FIND "${text}" "${old_fn}" at_fn)
    if(already GREATER -1)
        set(ec_found_header TRUE)
    elseif(at_decl GREATER -1 AND at_fn GREATER -1)
        string(REPLACE "${old_decl}" "${old_decl}\n    class IEditController;" text "${text}")
        string(REPLACE "${old_fn}" "${old_fn}\n        // added by TestRig (cmake/patch-juce.cmake)\n        virtual Steinberg::Vst::IEditController* getIEditControllerPtr() const noexcept { return nullptr; }" text "${text}")
        file(WRITE "${f}" "${text}")
        message(STATUS "Patched JUCE's ExtensionsVisitor::VST3Client (getIEditControllerPtr) in ${f}")
        set(ec_found_header TRUE)
    endif()
endforeach()

file(GLOB_RECURSE candidates "${JUCE_SRC}/modules/*/format_types/juce_VST3PluginFormat.cpp")
foreach(f IN LISTS candidates)
    file(READ "${f}" text)
    string(FIND "${text}" "${ec_marker}" already)
    set(old "            Vst::IComponent* getIComponentPtr() const noexcept override   { return instance->holder->component.get(); }")
    string(FIND "${text}" "${old}" at)
    if(already GREATER -1)
        set(ec_found_impl TRUE)
    elseif(at GREATER -1)
        string(REPLACE "${old}" "${old}\n            Vst::IEditController* getIEditControllerPtr() const noexcept override { return instance->editController.get(); }" text "${text}")
        file(WRITE "${f}" "${text}")
        message(STATUS "Patched JUCE's VST3 hosting (getIEditControllerPtr) in ${f}")
        set(ec_found_impl TRUE)
    endif()
endforeach()

if(NOT (ec_found_header AND ec_found_impl))
    message(WARNING "TestRig: couldn't add getIEditControllerPtr to this JUCE's VST3 hosting. "
                    "TestRig will build, but can't tell a VST3's read-only parameters (meters, "
                    "live readouts) from its settings, and may report them as not restored by its state.")
endif()
