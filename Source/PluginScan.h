#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "ExtInput.h"
#include <functional>

//==============================================================================
/** Finding plug-ins, shared by the app's Scan and TestRigCli --list.

    VST3s are looked for in the format's standard folders - on Windows
    C:\Program Files\Common Files\VST3 and %LOCALAPPDATA%\Programs\Common\VST3,
    on macOS /Library/Audio/Plug-Ins/VST3 and ~/Library/Audio/Plug-Ins/VST3 -
    plus any extra folders the user added (Cubase keeps its own plug-ins in
    C:\Program Files\Steinberg\Cubase <n>\VST3, for example). Audio Units
    (macOS) ignore folders: every registered component is listed.
*/
namespace PluginScan
{
    struct Result
    {
        juce::StringArray folders;      // the VST3 folders searched, in order
        juce::StringArray failed;       // files that couldn't be scanned
        juce::StringArray skipped;      // files skipped: they crashed an earlier scan
        int formatsScanned = 0;
        bool cancelled = false;
    };

    /** The VST3 folders: the standard ones (unless defaults is false), then
        the extra ones that exist. */
    juce::FileSearchPath vst3Folders (juce::AudioPluginFormat& vst3, const juce::StringArray& extra, bool defaults = true);

    using Progress = std::function<void (const juce::String& format, const juce::String& file, double fraction)>;

    /** Scans every format into the list. With defaults false, only VST3s in
        the extra folders are scanned (no standard folders, no Audio Units).
        Already-known files aren't rescanned unless they changed. */
    Result scan (juce::AudioPluginFormatManager&, juce::KnownPluginList&,
                 const juce::StringArray& extraFolders, bool defaults,
                 const juce::File& deadMansPedal,
                 std::function<bool()> shouldStop = {},
                 Progress progress = {});

    /** "3 instruments, 12 effects": the testable ones (VST3 and AU, not AU MIDI effects). */
    juce::String countText (const juce::KnownPluginList&);

    /** Does this instrument have an audio input (an Ext In or side-chain)?
        From the description where that can tell (an AU, a VST3 whose input is
        on by default), else by loading it once (synchronously, on the
        message thread) and looking at its input buses. nullopt if it
        couldn't be loaded. */
    std::optional<ExtInput::CacheEntry> probeExtInput (juce::AudioPluginFormatManager&, const juce::PluginDescription&,
                                                       juce::String* error = nullptr);

    /** The folders searched, the failures and the skipped files, one per line,
        for a tooltip or a terminal. */
    juce::String detailText (const Result&);
}
