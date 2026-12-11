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
