#include "ExtInput.h"
#include <cmath>

using namespace juce;

namespace ExtInput
{
    bool looksLikeSidechain (const String& busName)
    {
        const auto n = busName.toLowerCase().removeCharacters (" -_.");
        if (n.contains ("sidechain") || n.contains ("side") || n.contains ("extin") || n.contains ("external")
            || n.contains ("aux") || n.contains ("key"))
            return true;
        // "SC", "SC In", "Sc 1" as a word, not inside another one ("Scale")
        for (auto& w : StringArray::fromTokens (busName.toLowerCase(), " -_.", ""))
            if (w == "sc" || w == "ext")
                return true;
        return false;
    }

    int chooseBus (const std::vector<BusDesc>& buses)
    {
        for (size_t i = 0; i < buses.size(); ++i)
            if (buses[i].channels > 0 && looksLikeSidechain (buses[i].name))
                return (int) i;

        int withChannels = 0, only = -1;
        for (size_t i = 0; i < buses.size(); ++i)
            if (buses[i].channels > 0) { ++withChannels; if (only < 0) only = (int) i; }

        if (withChannels == 0) return -1;
        if (withChannels == 1) return only;
        return buses.size() > 1 && buses[1].channels > 0 ? 1 : only;
    }

    std::vector<BusDesc> inputBuses (AudioProcessor& p)
    {
        std::vector<BusDesc> out;
        for (int i = 0; i < p.getBusCount (true); ++i)
            if (auto* b = p.getBus (true, i))
            {
                BusDesc d;
                d.name = b->getName();
                d.enabled = b->isEnabled();
                d.channels = b->isEnabled() ? b->getNumberOfChannels()
                                            : jmax (b->getLastEnabledLayout().size(), b->getDefaultLayout().size());
                // a VST3 bus that is off still says how many channels it has
                if (d.channels <= 0) d.channels = 2;
                out.push_back (d);
            }
        return out;
    }

    //==========================================================================
    Known fromDescription (const PluginDescription& d)
    {
        if (! d.isInstrument)
            return Known::no;                           // an effect is on the Effects tab already
        if (d.numInputChannels > 0)
            return Known::yes;                          // an input that's on by default (AU: any input element)
        if (d.pluginFormatName == "AudioUnit")
            return Known::no;                           // the AU scan made an instance: it would have counted it
        return Known::unknown;                          // VST3: off-by-default buses aren't counted
    }

    String cacheKey (const PluginDescription& d)
    {
        return d.pluginFormatName + ":" + d.fileOrIdentifier + "#" + String (d.uniqueId) + "@"
             + String (File (d.fileOrIdentifier).getLastModificationTime().toMilliseconds());
    }

    String encode (const CacheEntry& e)
    {
        if (! e.hasInput) return "0";
        return "1|" + e.busName.removeCharacters ("|") + "|" + String (e.channels);
    }

    std::optional<CacheEntry> decode (const String& s)
    {
        const auto t = s.trim();
        if (t == "0") return CacheEntry {};
        if (! t.startsWith ("1|")) return std::nullopt;
        auto parts = StringArray::fromTokens (t, "|", "");
        CacheEntry e;
        e.hasInput = true;
        e.busName = parts.size() > 1 ? parts[1] : String();
        e.channels = parts.size() > 2 ? parts[2].getIntValue() : 2;
        return e;
    }

    //==========================================================================
    std::vector<double> probeHz()
    {
        // 311 Hz (0.71 x 440), 1370 Hz (3.11 x), 4700 Hz (10.68 x)
        return { 311.0, 1370.0, 4700.0 };
    }

    Judgement judge (const std::vector<ProbeTone>& tones, float minRiseDb, float minLevelDb)
    {
        Judgement j;
        for (size_t i = 0; i < tones.size(); ++i)
        {
            const auto& t = tones[i];
            if (t.riseDb() > j.bestRiseDb) { j.bestRiseDb = t.riseDb(); j.bestHz = t.hz; j.bestIndex = (int) i; }
            if (t.riseDb() >= minRiseDb && t.toneDb >= minLevelDb)
                j.reaches = true;
        }
        return j;
    }

    float toneLevelDb (const float* x, int n, double hz, double sampleRate)
    {
        if (n <= 1 || x == nullptr) return -200.0f;
        double re = 0, im = 0, wsum = 0;
        const double w = MathConstants<double>::twoPi * hz / sampleRate;
        for (int i = 0; i < n; ++i)
        {
            const double win = 0.5 - 0.5 * std::cos (MathConstants<double>::twoPi * i / (n - 1));
            const double v = (double) x[i] * win;
            re += v * std::cos (w * i);
            im -= v * std::sin (w * i);
            wsum += win;
        }
        const double amp = 2.0 * std::sqrt (re * re + im * im) / wsum;   // a sine's peak
        return amp > 1.0e-10 ? (float) (20.0 * std::log10 (amp)) : -200.0f;
    }

    //==========================================================================
    float valueForText (AudioProcessorParameter& p, const String& text)
    {
        const int steps = p.getNumSteps();
        const int n = (steps > 1 && steps <= 4096) ? steps : 0;
        for (int i = 0; i < n; ++i)
        {
            const float v = (float) i / (float) (n - 1);
            if (p.getText (v, 256).trim().equalsIgnoreCase (text.trim()))
                return v;
        }
        const float v = p.getValueForText (text);
        return p.getText (v, 256).trim().equalsIgnoreCase (text.trim()) ? v : -1.0f;
    }

    static AudioProcessorParameter* findParam (AudioProcessor& p, const String& name)
    {
        for (auto* q : p.getParameters())
            if (q->getName (256).trim().equalsIgnoreCase (name))
                return q;
        return nullptr;
    }

    std::optional<Profile> profileFor (AudioProcessor& p)
    {
        // Minisonic (DXi-DEv/Minisonic): a patch-panel synth whose "Ext In"
        // side-chain bus feeds the EXT IN jack and nothing else. The default
        // patch leaves EXT IN unplugged (OSC1 -> FILTER IN1), so on its own
        // the input never reaches the output. Patched here: EXT IN -> FILTER
        // IN1, and the two things that would colour a filter measurement
        // unplugged - OSC2's own path to ES2 (its saw, an octave down) and
        // the envelope sweep into the filter's CV2. Key tracking (KBD CV3 ->
        // CV1) stays: the held A4 is 0 V, so the cutoff is FREQ as set.
        if (! p.getName().containsIgnoreCase ("Minisonic"))
            return std::nullopt;

        auto* filterIn = findParam (p, "Patch Filter In 1");
        if (filterIn == nullptr)
            return std::nullopt;

        // already patched from EXT IN somewhere: the user's patch decides
        for (auto* q : p.getParameters())
            if (q->getName (256).startsWithIgnoreCase ("Patch ") && q->getCurrentValueAsText().trim().equalsIgnoreCase ("EXT IN"))
                return std::nullopt;

        Profile prof;
        prof.label = "Minisonic: EXT IN patched into the filter";
        prof.why = "Minisonic's default patch leaves EXT IN unplugged, so its side-chain input would never reach the output. "
                   "For the run TestRig patches EXT IN into FILTER IN1 and unplugs OSC2's path to ES2 and the envelope sweep "
                   "into the filter's CV2, so only the external signal, through the filter and ES/VCA1, is heard. "
                   "Patch EXT IN yourself (in the editor) and TestRig leaves your patch alone.";
        prof.changes = { { "Patch Filter In 1", "EXT IN" },
                         { "Patch Filter In 2", {} },
                         { "Patch Filter CV2", {} },
                         { "Patch ES2 In", {} } };
        return prof;
    }
}
