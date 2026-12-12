#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>
#include <vector>

//==============================================================================
/** Instruments with an audio input: an "Ext In" or side-chain bus that feeds
    the synth's own signal path (a filter, a ring modulator, a vocoder), such
    as Minisonic's EXT IN jack. TestRig lists them on the Effects tab too and,
    tested from there, feeds the effect tests into that input instead of
    playing notes, holding one note throughout so the envelope / VCA is open.

    The logic here is plain (bus choice, the "does the input reach the
    output?" judgement, the cache's text form) so the unit tests can check it
    without a plug-in.
*/
namespace ExtInput
{
    //==========================================================================
    /** One input bus as the plug-in declares it. */
    struct BusDesc
    {
        juce::String name;
        int channels = 0;       // its default (or last enabled) layout's size
        bool enabled = false;   // enabled as the plug-in comes (VST3: kDefaultActive)
    };

    /** True for a name that says "side-chain" or "external": Sidechain, SC,
        Side Chain In, Ext In, External, Aux In, Key. */
    bool looksLikeSidechain (const juce::String& busName);

    /** The input bus that carries the external signal, or -1 if there's none.
        A bus whose name looks like a side-chain first; otherwise the only one;
        otherwise bus 1 (JUCE's and most hosts' side-chain slot: bus 0 is the
        main input). Buses with no channels at all are never chosen. */
    int chooseBus (const std::vector<BusDesc>&);

    /** The input buses of a loaded plug-in. */
    std::vector<BusDesc> inputBuses (juce::AudioProcessor&);

    //==========================================================================
    /** What the plug-in list knows without loading the plug-in. VST3 scans
        only count default-active buses (and moduleinfo.json has none at all),
        so a VST3 instrument whose side-chain is off until a host routes one,
        as Minisonic's is, is `unknown` until it has been loaded once. */
    enum class Known { yes, no, unknown };
    Known fromDescription (const juce::PluginDescription&);

    /** The key the cache stores a probe result under: identifier + file time. */
    juce::String cacheKey (const juce::PluginDescription&);

    /** Cache entries as text: "1|Ext In|2" (has one: bus name, channels) or "0". */
    struct CacheEntry
    {
        bool hasInput = false;
        juce::String busName;
        int channels = 0;
    };
    juce::String encode (const CacheEntry&);
    std::optional<CacheEntry> decode (const juce::String&);

    //==========================================================================
    /** "Does the external input reach the output?": three probe tones, fed
        one run apart from a run with the input silent (the note held in both).
        Each is measured at its own frequency in the output. */
    struct ProbeTone
    {
        double hz = 0;
        float silentDb = -200.0f;   // the output at that frequency, input silent
        float toneDb = -200.0f;     // the same with the tones fed in
        float riseDb() const { return toneDb - silentDb; }
    };

    struct Judgement
    {
        bool reaches = false;
        float bestRiseDb = -200.0f;
        double bestHz = 0;
        int bestIndex = -1;
    };

    /** The tones, chosen to fall between the harmonics of a held A4 (440 Hz)
        and each in a different part of the band, so a low-pass, a band-pass
        or a high-pass filter still lets at least one through. */
    std::vector<double> probeHz();

    /** It reaches if any tone comes out at least minRiseDb above what is
        there with the input silent, and above minLevelDb absolute. */
    Judgement judge (const std::vector<ProbeTone>&, float minRiseDb = 20.0f, float minLevelDb = -110.0f);

    /** A Hann-windowed single-frequency DFT: the level of a sine at `hz` in
        x, in dBFS of its peak (a full-scale sine reads 0 dB). */
    float toneLevelDb (const float* x, int n, double hz, double sampleRate);

    //==========================================================================
    /** Parameter changes a known instrument needs before its external input
        is heard at all, applied only for the run, labelled in the report and
        the Settings tab, and put back afterwards. Generic instruments get
        none: the note is held and the user's own patch decides the mix. */
    struct ParamChange
    {
        juce::String name;      // the parameter's name, as the host sees it
        juce::String text;      // the value as text ("EXT IN"); empty: normalised 0 (unplugged)
    };

    struct Profile
    {
        juce::String label;     // "Minisonic: EXT IN patched into the filter"
        juce::String why;
        std::vector<ParamChange> changes;
    };

    /** The profile for this plug-in, if it has one and needs it now (for
        Minisonic: only if nothing is patched from EXT IN already). */
    std::optional<Profile> profileFor (juce::AudioProcessor&);

    /** The normalised value whose text is `text`, by stepping through the
        parameter's values (getValueForText isn't reliable for a hosted list
        parameter). -1 if no value matches. */
    float valueForText (juce::AudioProcessorParameter&, const juce::String& text);
}
