#include "PluginScan.h"

using namespace juce;

namespace PluginScan
{
    FileSearchPath vst3Folders (AudioPluginFormat& vst3, const StringArray& extra, bool defaults)
    {
        FileSearchPath path;
        if (defaults)
            path = vst3.getDefaultLocationsToSearch();
        for (auto& e : extra)
            if (e.isNotEmpty() && File::isAbsolutePath (e) && File (e).isDirectory())
                path.addIfNotAlreadyThere (File (e));
        return path;
    }

    Result scan (AudioPluginFormatManager& formats, KnownPluginList& known,
                 const StringArray& extraFolders, bool defaults, const File& deadMansPedal,
                 std::function<bool()> shouldStop, Progress progress)
    {
        Result result;
        Array<AudioPluginFormat*> wanted;
        for (auto* f : formats.getFormats())
            if (defaults || f->getName() == "VST3")
                wanted.add (f);

        const int n = jmax (1, wanted.size());
        for (int i = 0; i < wanted.size(); ++i)
        {
            if (shouldStop && shouldStop()) { result.cancelled = true; break; }

            auto* f = wanted[i];
            const bool isVst3 = f->getName() == "VST3";
            const auto where = isVst3 ? vst3Folders (*f, extraFolders, defaults) : f->getDefaultLocationsToSearch();
            if (isVst3)
                for (int p = 0; p < where.getNumPaths(); ++p)
                    result.folders.add (where.getRawString (p));

            // recursive: plug-ins are often in vendor subfolders
            PluginDirectoryScanner scanner (known, *f, where, true, deadMansPedal, true);
            const auto tag = f->getName() == "AudioUnit" ? String ("AU") : f->getName();
            String name;
            for (;;)
            {
                if (shouldStop && shouldStop()) { result.cancelled = true; break; }
                if (progress)
                    progress (tag, scanner.getNextPluginFileThatWillBeScanned(),
                              ((double) i + jlimit (0.0f, 1.0f, scanner.getProgress())) / n);
                if (! scanner.scanNextFile (true, name))
                    break;
            }
            result.failed.addArray (scanner.getFailedFiles());
            ++result.formatsScanned;
        }

        result.skipped = known.getBlacklistedFiles();
        result.failed.removeDuplicates (false);
        return result;
    }

    static bool testable (const PluginDescription& d)
    {
        return (d.pluginFormatName == "VST3" || d.pluginFormatName == "AudioUnit")
            && ! (d.pluginFormatName == "AudioUnit" && d.fileOrIdentifier.contains ("/aumi,"));
    }

    String countText (const KnownPluginList& known)
    {
        int inst = 0, fx = 0;
        for (auto& d : known.getTypes())
            if (testable (d))
                ++(d.isInstrument ? inst : fx);
        return String (inst) + (inst == 1 ? " instrument, " : " instruments, ")
             + String (fx) + (fx == 1 ? " effect" : " effects");
    }

    std::optional<ExtInput::CacheEntry> probeExtInput (AudioPluginFormatManager& formats, const PluginDescription& d, String* error)
    {
        const auto known = ExtInput::fromDescription (d);
        if (known == ExtInput::Known::no)
            return ExtInput::CacheEntry {};

        String e;
        auto instance = formats.createPluginInstance (d, 44100.0, 512, e);
        if (instance == nullptr)
        {
            if (error != nullptr) *error = e;
            return std::nullopt;
        }

        const auto buses = ExtInput::inputBuses (*instance);
        const int bus = ExtInput::chooseBus (buses);
        ExtInput::CacheEntry entry;
        if (bus >= 0)
        {
            entry.hasInput = true;
            entry.busName = buses[(size_t) bus].name;
            entry.channels = buses[(size_t) bus].channels;
        }
        return entry;
    }

    String detailText (const Result& r)
    {
        String s;
        s << "VST3 folders searched (and their subfolders):\n";
        for (auto& f : r.folders)
            s << "  " << f << (File (f).isDirectory() ? "" : "   (not there)") << "\n";
        if (r.failed.isEmpty())
            s << "Nothing failed to scan.\n";
        else
        {
            s << "Couldn't scan " << r.failed.size() << ":\n";
            for (auto& f : r.failed) s << "  " << f << "\n";
        }
        if (! r.skipped.isEmpty())
        {
            s << "Skipped " << r.skipped.size() << " (crashed or failed an earlier scan):\n";
            for (auto& f : r.skipped) s << "  " << f << "\n";
        }
        return s.trimEnd();
    }
}
