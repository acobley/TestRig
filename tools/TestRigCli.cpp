// TestRigCli: the same tests without the window, for scripts and CI.
//
//   TestRigCli <plugin> [options]
//     <plugin> is a .vst3 or .component bundle, or an Audio Unit identifier
//     such as "AudioUnit:Synths/aumu,NTWS,KORG" (as the app's list shows)
//     --rates 44100,96000     sample rates for the aliasing sweep (the first is used for the others)
//     --block 512             block size
//     --notes 36-108          note range for the aliasing sweep
//     --step 1                semitones between swept notes
//     --tail 20               seconds of silent tail in the denormal test
//     --only aliasing,denormals,nan,response,distortion   (response: effects only)
//     --sweep 3               seconds of the frequency-response sweep
//     --params 256            most parameters to try at their extremes
//     --level -6              an effect's test-tone level, dBFS peak
//     --thd-hz 1000           the distortion test's tone (moved to an odd FFT bin); an
//                             instrument holds the note nearest it (B5, 988 Hz, for 1 kHz)
//     --thd-level -6          the distortion tone's level, dBFS peak (default: --level)
//     --program "Name"        choose one of the plug-in's factory programs (presets) by name
//                             (or number, from 0) before any --set; --program list prints them
//     --set "Name=0.5"        set a parameter (normalised 0-1) before testing; repeatable. A value
//                             that isn't a number is the parameter's text: --set "Patch Filter In 1=EXT IN"
//     --as-effect             (or --sidechain) an instrument with an audio input (an Ext In or side-chain
//                             bus): run the effect tests with the test audio fed into that input, a note
//                             held through every test signal. Checks first that the input reaches the output.
//     --input-bus 1           which input bus (from 0) to feed; default: the one named like a side-chain,
//                             else the only one, else bus 1
//     --gate-note 69          the note held (MIDI number, default 69 = A4); --no-gate holds none
//     --no-profile            don't apply a known instrument's settings for its input (Minisonic: TestRig
//                             patches EXT IN into the filter for the run unless EXT IN is patched already)
//     --param-sweep ["cut,res"]  the parameter noise test, on its own (not part of the standard run):
//                             hold C2, C4 and C6 (an effect: tones at their pitches) while each
//                             parameter in turn is swept slowly, swept fast and jumped, and flag
//                             clicks and zipper noise against the same notes held with nothing moving.
//                             The optional list keeps only parameters whose names contain one of
//                             the comma-separated parts, to rerun the ones that failed. With --csv,
//                             also writes param-noise.csv and a WAV per flagged parameter (the half
//                             second round its worst moment) in param-noise-clips/
//     --csv <folder>          also write aliasing.csv, nan-cases.csv, distortion.csv,
//                             distortion-spectrum.csv (and response.csv) there
//     --settle 2              seconds to run the message loop after loading, before testing
//                             (plug-ins that check a licence or load content asynchronously)
//
//   TestRigCli --list [--path <folder>]... [--no-probe]
//     Instruments with an audio input are tagged [ext in: "<bus>"]: testable with --as-effect. A VST3
//     instrument whose input is off by default is loaded once to find out (--no-probe skips that).
//
// Exit code: 0 pass or warn, 1 fail, 2 couldn't run.

#include "../Source/TestRunner.h"
#include "../Source/CrashNote.h"
#include "../Source/ReportText.h"
#include "../Source/PluginScan.h"
#include "../Source/BuildInfo.h"
#include <iostream>

using namespace juce;

namespace
{
    constexpr double defaultSettleSeconds = 1.0;

    /** An Audio Unit MIDI processor ('aumi'): MIDI in, MIDI out, no audio. */
    bool isMidiEffect (const PluginDescription& d)
    {
        return d.pluginFormatName == "AudioUnit" && d.fileOrIdentifier.contains ("/aumi,");
    }

    /** --list [--path <folder>]...: scan and print every plug-in found. With no
        --path, the standard VST3 folders and (macOS) every Audio Unit; with
        --path, only VST3s in those folders. Always exits 0. */
    int listPlugins (const StringArray& args)
    {
        StringArray paths;
        for (int i = 0; i < args.size() - 1; ++i)
            if (args[i] == "--path")
                paths.add (File::getCurrentWorkingDirectory().getChildFile (args[i + 1]).getFullPathName());
        const bool defaults = paths.isEmpty();

        AudioPluginFormatManager formats;
        formats.addDefaultFormats();
        KnownPluginList known;
        const auto result = PluginScan::scan (formats, known, paths, defaults, File());

        auto types = known.getTypes();
        std::sort (types.begin(), types.end(), [] (auto& a, auto& b)
        {
            const int c = a.name.compareIgnoreCase (b.name);
            return c != 0 ? c < 0 : a.pluginFormatName.compare (b.pluginFormatName) > 0;
        });

        const bool probe = ! args.contains ("--no-probe");
        int shown = 0, withInput = 0, unprobed = 0;
        for (auto& d : types)
        {
            if (isMidiEffect (d)) continue;
            const auto format = d.pluginFormatName == "AudioUnit" ? String ("AU") : d.pluginFormatName;
            String tag;
            if (d.isInstrument)
            {
                std::optional<ExtInput::CacheEntry> e;
                if (probe || ExtInput::fromDescription (d) != ExtInput::Known::unknown)
                    e = PluginScan::probeExtInput (formats, d);
                if (! e.has_value()) ++unprobed;
                else if (e->hasInput) { tag = "  [ext in: \"" + e->busName + "\"]"; ++withInput; }
            }
            std::cout << format.paddedRight (' ', 5) << (d.isInstrument ? "instrument  " : "effect      ")
                      << d.name << "  (" << (d.manufacturerName.isEmpty() ? String ("unknown maker") : d.manufacturerName) << ")  "
                      << d.fileOrIdentifier << tag << "\n";
            ++shown;
        }

        std::cout << "\n" << shown << " plug-ins: " << PluginScan::countText (known)
                  << (defaults ? "" : " (only the --path folders, VST3 only)") << "\n"
                  << withInput << (withInput == 1 ? " instrument has" : " instruments have") << " an audio input (ext in), testable as an effect with --as-effect"
                  << (unprobed > 0 ? "; " + String (unprobed) + " not checked" + (probe ? " (couldn't be loaded)" : " (--no-probe)") : String()) << "\n"
                  << PluginScan::detailText (result) << "\n";
        return 0;
    }
}

int main (int argc, char* argv[])
{
    ScopedJuceInitialiser_GUI juce;
    CrashNote::install ("");   // a plug-in crash: which, and where, on stderr

    StringArray args;
    for (int i = 1; i < argc; ++i) args.add (argv[i]);

    if (args.contains ("--version"))
    {
        std::cout << BuildInfo::oneLine() << "\n";
        return 0;
    }

    if (args.contains ("--list"))
        return listPlugins (args);

    if (args.isEmpty() || args[0].startsWith ("-"))
    {
        std::cerr << "usage: TestRigCli <plugin.vst3|.component|AU id> [--rates 44100,96000] [--block 512] [--notes 36-108] [--step 1]\n"
                     "                   [--tail 20] [--only aliasing,denormals,nan,response,distortion] [--sweep 3] [--params 256] [--level -6]\n"
                     "                   [--thd-hz 1000] [--thd-level -6] [--program Name] [--set Name=0.5] [--csv folder] [--settle 2]\n"
                     "                   [--as-effect] [--input-bus 1] [--gate-note 69] [--no-gate] [--no-profile]\n"
                     "                   [--param-sweep [\"part,part\"]]   parameter noise only: clicks and zipper noise as each parameter moves\n"
                     "       TestRigCli --list [--path <folder>]... [--no-probe]   list the plug-ins found (with --path: VST3s in those folders only)\n"
                     "       TestRigCli --version\n";
        return 2;
    }

    TestSettings s;
    const auto value = [&] (const String& opt) { const int i = args.indexOf (opt); return i >= 0 ? args[i + 1] : String(); };

    if (auto v = value ("--rates"); v.isNotEmpty())
    {
        s.sampleRates.clear();
        for (auto& r : StringArray::fromTokens (v, ",", "")) s.sampleRates.push_back (r.getDoubleValue());
    }
    if (auto v = value ("--block"); v.isNotEmpty())  s.blockSize = v.getIntValue();
    if (auto v = value ("--notes"); v.isNotEmpty())  { s.lowNote = v.upToFirstOccurrenceOf ("-", false, false).getIntValue(); s.highNote = v.fromFirstOccurrenceOf ("-", false, false).getIntValue(); }
    if (auto v = value ("--step"); v.isNotEmpty())   s.noteStep = v.getIntValue();
    if (auto v = value ("--tail"); v.isNotEmpty())   s.denormalTailSeconds = v.getDoubleValue();
    if (auto v = value ("--params"); v.isNotEmpty()) s.maxParameters = v.getIntValue();
    if (auto v = value ("--level"); v.isNotEmpty())  s.fxInputDb = s.distortionDb = v.getFloatValue();
    if (auto v = value ("--thd-hz"); v.isNotEmpty()) s.distortionHz = jlimit (20.0, 20000.0, v.getDoubleValue());
    if (auto v = value ("--thd-level"); v.isNotEmpty()) s.distortionDb = jmin (0.0f, v.getFloatValue());
    if (auto v = value ("--only"); v.isNotEmpty())
    {
        s.runAliasing = v.contains ("alias");
        s.runDenormals = v.contains ("denormal");
        s.runNaN = v.containsIgnoreCase ("nan");
        s.runResponse = v.contains ("response");
        s.runDistortion = v.contains ("distortion") || v.containsIgnoreCase ("thd");
    }
    if (const int ps = args.indexOf ("--param-sweep"); ps >= 0)
    {
        // on its own: it's a separate, longer run, not one of the standard tests
        s.runAliasing = s.runDenormals = s.runNaN = s.runResponse = s.runDistortion = false;
        s.runParamNoise = true;
        if (ps + 1 < args.size() && ! args[ps + 1].startsWith ("--"))
            s.paramNoiseFilter = args[ps + 1];
    }
    if (auto v = value ("--sweep"); v.isNotEmpty())  s.sweepSeconds = jlimit (0.5, 30.0, v.getDoubleValue());
    s.instrumentAsEffect = args.contains ("--as-effect") || args.contains ("--sidechain");
    if (auto v = value ("--input-bus"); v.isNotEmpty()) s.extInputBus = jmax (0, v.getIntValue());
    if (auto v = value ("--gate-note"); v.isNotEmpty()) s.extInputGateNote = jlimit (0, 127, v.getIntValue());
    s.extInputGate = ! args.contains ("--no-gate");
    s.extInputProfile = ! args.contains ("--no-profile");

    AudioPluginFormatManager formats;
    formats.addDefaultFormats();

    // a path (relative to here) or an Audio Unit identifier, used as it is
    const auto path = args[0].startsWith ("AudioUnit:") ? args[0]
                                                        : File::getCurrentWorkingDirectory().getChildFile (args[0]).getFullPathName();
    OwnedArray<PluginDescription> found;
    for (auto* f : formats.getFormats())
        if (f->fileMightContainThisPluginType (path))
            f->findAllTypesForFile (found, path);

    // MIDI-only effects make no audio to test
    for (int i = found.size(); --i >= 0;)
        if (isMidiEffect (*found[i]))
            found.remove (i);

    if (found.isEmpty())
    {
        std::cerr << "No instrument or audio effect found in " << path << "\n";
        return 2;
    }

    // an instrument if the file holds one, otherwise the (first) effect
    const PluginDescription* desc = found[0];
    for (auto* d : found) if (d->isInstrument) { desc = d; break; }

    // Created asynchronously, with the message loop running, as a DAW does:
    // some plug-ins (AUv3, some AUs) can't be created any other way, and
    // some finish setting up (a licence check, content) on the message thread.
    String error;
    std::unique_ptr<AudioPluginInstance> instance;
    bool loaded = false;
    formats.createPluginInstanceAsync (*desc, s.sampleRates.empty() ? 44100.0 : s.sampleRates.front(), s.blockSize,
                                       [&] (std::unique_ptr<AudioPluginInstance> i, const String& e)
                                       {
                                           instance = std::move (i);
                                           error = e;
                                           loaded = true;
                                       });
    for (int waited = 0; ! loaded && waited < 120000; waited += 20)
        MessageManager::getInstance()->runDispatchLoopUntil (20);

    if (instance == nullptr)
    {
        std::cerr << "Couldn't load " << desc->name << ": " << (loaded ? error : String ("timed out")) << "\n";
        return 2;
    }

    if (s.instrumentAsEffect && ! desc->isInstrument)
    {
        std::cerr << desc->name << " is an effect already: --as-effect ignored\n";
        s.instrumentAsEffect = false;
    }

    if (const double settle = value ("--settle").isNotEmpty() ? value ("--settle").getDoubleValue() : defaultSettleSeconds; settle > 0)
        MessageManager::getInstance()->runDispatchLoopUntil ((int) (settle * 1000));

    if (auto v = value ("--program"); v.isNotEmpty())
    {
        const int n = instance->getNumPrograms();
        if (v == "list")
        {
            for (int i = 0; i < n; ++i) std::cout << i << "  " << instance->getProgramName (i) << "\n";
            return 0;
        }
        int pick = -1;
        for (int i = 0; i < n && pick < 0; ++i)
            if (instance->getProgramName (i).trim().equalsIgnoreCase (v.trim())) pick = i;
        if (pick < 0 && v.containsOnly ("0123456789") && v.getIntValue() < n) pick = v.getIntValue();
        if (pick < 0) { std::cerr << "No program called " << v << " (" << n << " programs; --program list shows them)\n"; return 2; }
        instance->setCurrentProgram (pick);
        MessageManager::getInstance()->runDispatchLoopUntil (200);
        std::cerr << "Program " << pick << ": " << instance->getProgramName (pick) << "\n";
    }

    for (int i = 0; i < args.size() - 1; ++i)
    {
        if (args[i] != "--set") continue;
        const auto name = args[i + 1].upToFirstOccurrenceOf ("=", false, false).trim();
        const auto text = args[i + 1].fromFirstOccurrenceOf ("=", false, false).trim();
        const bool numeric = text.isNotEmpty() && text.containsOnly ("0123456789.-+eE");
        bool matched = false;
        for (auto* p : instance->getParameters())
            if (p->getName (256).trim().equalsIgnoreCase (name))
            {
                const float v = numeric ? jlimit (0.0f, 1.0f, text.getFloatValue()) : ExtInput::valueForText (*p, text);
                if (v < 0) { std::cerr << "Parameter " << name << " has no value \"" << text << "\"\n"; return 2; }
                p->setValue (v);
                matched = true;
            }
        if (! matched) { std::cerr << "No parameter called " << name << "\n"; return 2; }
    }

    TestReport report;
    report.plugin = *desc;

    int lastPercent = -1;
    TestRunner runner (*instance, s,
                       [&] (double f, const String& status)
                       {
                           const int pc = (int) (f * 100);
                           if (pc != lastPercent) { lastPercent = pc; std::cerr << "\r" << pc << "%  " << status.substring (0, 70).paddedRight (' ', 70) << std::flush; }
                       },
                       [] (const String& line) { std::cerr << "\n" << line; });
    runner.run (report);
    std::cerr << "\n\n";

    std::cout << ReportText::make (report);

    // the run must leave the plug-in as it found it
    for (int i = 0; i < args.size() - 1; ++i)
        if (args[i] == "--set")
            for (auto* p : instance->getParameters())
                if (p->getName (256).trim().equalsIgnoreCase (args[i + 1].upToFirstOccurrenceOf ("=", false, false).trim()))
                    std::cout << "After the run: " << p->getName (256) << " = " << p->getCurrentValueAsText().trim()
                              << " (" << String (p->getValue(), 3) << ")\n";
    std::cout << std::endl;

    if (auto v = value ("--csv"); v.isNotEmpty())
    {
        auto dir = File::getCurrentWorkingDirectory().getChildFile (v);
        dir.createDirectory();
        dir.getChildFile ("summary.txt").replaceWithText (ReportText::make (report));   // says what the CSVs were measured on
        if (! s.runParamNoise)   // (a parameter noise run is a run of its own)
        {
            dir.getChildFile ("aliasing.csv").replaceWithText (ReportText::aliasCsv (report));
            dir.getChildFile ("nan-cases.csv").replaceWithText (ReportText::nanCsv (report));
        }
        dir.getChildFile ("settings.csv").replaceWithText (ReportText::settingsCsv (report));
        if (report.isEffect)
            dir.getChildFile ("response.csv").replaceWithText (ReportText::responseCsv (report));
        if (report.distortion.verdict != Verdict::notRun)
        {
            dir.getChildFile ("distortion.csv").replaceWithText (ReportText::distortionCsv (report));
            dir.getChildFile ("distortion-spectrum.csv").replaceWithText (ReportText::distortionSpectrumCsv (report));
        }
        if (report.paramNoise.verdict != Verdict::notRun)
        {
            dir.getChildFile ("param-noise.csv").replaceWithText (ReportText::paramNoiseCsv (report));
            const int clips = ReportText::writeParamNoiseClips (report, dir.getChildFile ("param-noise-clips"), false);
            if (clips > 0) std::cerr << clips << " clip" << (clips == 1 ? "" : "s") << " written to " << dir.getChildFile ("param-noise-clips").getFullPathName() << "\n";
        }
        std::cerr << "CSV written to " << dir.getFullPathName() << "\n";
    }

    instance.reset();

    if (report.error.isNotEmpty()) return 2;
    return report.overall() == Verdict::fail ? 1 : 0;
}
