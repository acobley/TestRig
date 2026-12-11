// TestRigCli: the same tests without the window, for scripts and CI.
//
//   TestRigCli <plugin.vst3> [options]
//     --rates 44100,96000     sample rates for the aliasing sweep (the first is used for the others)
//     --block 512             block size
//     --notes 36-108          note range for the aliasing sweep
//     --step 1                semitones between swept notes
//     --tail 20               seconds of silent tail in the denormal test
//     --only aliasing,denormals,nan,response   (response: effects only)
//     --sweep 3               seconds of the frequency-response sweep
//     --params 256            most parameters to try at their extremes
//     --level -6              an effect's test-tone level, dBFS peak
//     --set "Name=0.5"        set a parameter (normalised 0-1) before testing; repeatable
//     --csv <folder>          also write aliasing.csv, nan-cases.csv (and response.csv) there
//
// Exit code: 0 pass or warn, 1 fail, 2 couldn't run.

#include "../Source/TestRunner.h"
#include "../Source/ReportText.h"
#include <iostream>

using namespace juce;

int main (int argc, char* argv[])
{
    ScopedJuceInitialiser_GUI juce;

    StringArray args;
    for (int i = 1; i < argc; ++i) args.add (argv[i]);

    if (args.isEmpty() || args[0].startsWith ("-"))
    {
        std::cerr << "usage: TestRigCli <plugin.vst3> [--rates 44100,96000] [--block 512] [--notes 36-108] [--step 1]\n"
                     "                   [--tail 20] [--only aliasing,denormals,nan,response] [--sweep 3] [--params 256] [--level -6] [--set Name=0.5] [--csv folder]\n";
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
    if (auto v = value ("--level"); v.isNotEmpty())  s.fxInputDb = v.getFloatValue();
    if (auto v = value ("--only"); v.isNotEmpty())
    {
        s.runAliasing = v.contains ("alias");
        s.runDenormals = v.contains ("denormal");
        s.runNaN = v.containsIgnoreCase ("nan");
        s.runResponse = v.contains ("response");
    }
    if (auto v = value ("--sweep"); v.isNotEmpty())  s.sweepSeconds = jlimit (0.5, 30.0, v.getDoubleValue());

    AudioPluginFormatManager formats;
    formats.addDefaultFormats();

    const auto path = File::getCurrentWorkingDirectory().getChildFile (args[0]).getFullPathName();
    OwnedArray<PluginDescription> found;
    for (auto* f : formats.getFormats())
        if (f->fileMightContainThisPluginType (path))
            f->findAllTypesForFile (found, path);

    if (found.isEmpty())
    {
        std::cerr << "No plug-in found in " << path << "\n";
        return 2;
    }

    // an instrument if the file holds one, otherwise the (first) effect
    const PluginDescription* desc = found[0];
    for (auto* d : found) if (d->isInstrument) { desc = d; break; }

    String error;
    auto instance = formats.createPluginInstance (*desc, s.sampleRates.empty() ? 44100.0 : s.sampleRates.front(), s.blockSize, error);
    if (instance == nullptr)
    {
        std::cerr << "Couldn't load " << desc->name << ": " << error << "\n";
        return 2;
    }

    for (int i = 0; i < args.size() - 1; ++i)
    {
        if (args[i] != "--set") continue;
        const auto name = args[i + 1].upToFirstOccurrenceOf ("=", false, false).trim();
        const auto val = args[i + 1].fromFirstOccurrenceOf ("=", false, false).getFloatValue();
        bool matched = false;
        for (auto* p : instance->getParameters())
            if (p->getName (256).equalsIgnoreCase (name)) { p->setValue (jlimit (0.0f, 1.0f, val)); matched = true; }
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

    std::cout << ReportText::make (report) << std::endl;

    if (auto v = value ("--csv"); v.isNotEmpty())
    {
        auto dir = File::getCurrentWorkingDirectory().getChildFile (v);
        dir.createDirectory();
        dir.getChildFile ("aliasing.csv").replaceWithText (ReportText::aliasCsv (report));
        dir.getChildFile ("nan-cases.csv").replaceWithText (ReportText::nanCsv (report));
        if (report.isEffect)
            dir.getChildFile ("response.csv").replaceWithText (ReportText::responseCsv (report));
        std::cerr << "CSV written to " << dir.getFullPathName() << "\n";
    }

    instance.reset();

    if (report.error.isNotEmpty()) return 2;
    return report.overall() == Verdict::fail ? 1 : 0;
}
