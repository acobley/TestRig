#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

/** What the plug-in itself says about each of its parameters, beyond what
    JUCE's hosted AudioProcessorParameter passes on. */
namespace ParamFlags
{
    /** One entry per plug-in parameter (plugin.getParameters() order): true
        for a parameter the plug-in declares read-only - a meter or a "live"
        readout that its processor writes as it plays. A host can't set one,
        and it isn't part of the saved state (a DAW never stores or restores
        it), so TestRig neither sets it nor expects the state to bring it back.

          VST3  Vst::ParameterInfo::kIsReadOnly, from the edit controller
                (reached through cmake/patch-juce.cmake's getIEditControllerPtr)
          AU    readable but not writable (kAudioUnitParameterFlag_IsReadable
                without kAudioUnitParameterFlag_IsWritable)

        All false where the format doesn't say (or can't be asked). */
    std::vector<bool> readOnly (juce::AudioPluginInstance&);
}
