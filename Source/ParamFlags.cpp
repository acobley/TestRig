#include "ParamFlags.h"

#include <map>

#if TESTRIG_VST3_EDIT_CONTROLLER
 #include <pluginterfaces/vst/ivsteditcontroller.h>
#endif

#if JUCE_MAC
 #include <AudioToolbox/AudioToolbox.h>
#endif

using namespace juce;

namespace
{
    /** A parameter's ID as a number: both JUCE's VST3 and AU hosting give
        String (the format's own unsigned 32-bit ID). */
    bool numericId (const HostedAudioProcessorParameter* p, uint32& id)
    {
        if (p == nullptr) return false;
        const auto s = p->getParameterID().trim();
        if (s.isEmpty() || ! s.containsOnly ("0123456789")) return false;
        const auto v = s.getLargeIntValue();
        if (v < 0 || v > (int64) 0xffffffffu) return false;
        id = (uint32) v;
        return true;
    }

    struct Visitor final : public ExtensionsVisitor
    {
        // read-only IDs, filled by whichever format the plug-in is
        std::map<uint32, bool> readOnlyById;

       #if TESTRIG_VST3_EDIT_CONTROLLER
        void visitVST3Client (const VST3Client& client) override
        {
            auto* controller = client.getIEditControllerPtr();
            if (controller == nullptr) return;
            const auto n = controller->getParameterCount();
            for (Steinberg::int32 i = 0; i < n; ++i)
            {
                Steinberg::Vst::ParameterInfo info {};
                if (controller->getParameterInfo (i, info) == Steinberg::kResultOk)
                    readOnlyById[(uint32) info.id] = (info.flags & Steinberg::Vst::ParameterInfo::kIsReadOnly) != 0;
            }
        }
       #endif

       #if JUCE_MAC
        void visitAudioUnitClient (const AudioUnitClient& client) override
        {
            auto au = client.getAudioUnitHandle();
            if (au == nullptr) return;

            UInt32 size = 0;
            Boolean writable = false;
            if (AudioUnitGetPropertyInfo (au, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, &size, &writable) != noErr || size == 0)
                return;
            std::vector<AudioUnitParameterID> ids (size / sizeof (AudioUnitParameterID));
            if (AudioUnitGetProperty (au, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, ids.data(), &size) != noErr)
                return;

            for (auto id : ids)
            {
                AudioUnitParameterInfo info {};
                UInt32 infoSize = sizeof (info);
                if (AudioUnitGetProperty (au, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global, id, &info, &infoSize) != noErr)
                    continue;
                readOnlyById[(uint32) id] = (info.flags & kAudioUnitParameterFlag_IsReadable) != 0
                                         && (info.flags & kAudioUnitParameterFlag_IsWritable) == 0;
                if ((info.flags & kAudioUnitParameterFlag_CFNameRelease) != 0)
                {
                    if (info.cfNameString != nullptr) CFRelease (info.cfNameString);
                    if (info.unit == kAudioUnitParameterUnit_CustomUnit && info.unitName != nullptr) CFRelease (info.unitName);
                }
            }
        }
       #endif
    };
}

std::vector<bool> ParamFlags::readOnly (AudioPluginInstance& plugin)
{
    auto& params = plugin.getParameters();
    std::vector<bool> out ((size_t) params.size(), false);

    Visitor v;
    plugin.getExtensions (v);
    if (v.readOnlyById.empty())
        return out;

    for (int i = 0; i < params.size(); ++i)
    {
        uint32 id = 0;
        if (! numericId (plugin.getHostedParameter (i), id)) continue;
        const auto it = v.readOnlyById.find (id);
        out[(size_t) i] = it != v.readOnlyById.end() && it->second;
    }
    return out;
}
