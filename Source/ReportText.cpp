#include "ReportText.h"
#include "FreqResponse.h"
#include "DistortionAnalysis.h"
#include "ParamNoise.h"
#include <juce_audio_formats/juce_audio_formats.h>

using namespace juce;

namespace ReportText
{

String settingsText (const PluginSettings& ps)
{
    const int changed = ps.numChanged(), shown = (int) ps.params.size();
    String s;
    s << "Settings  " << (ps.program.isNotEmpty() ? "program \"" + ps.program + "\", " : String())
      << changed << " of " << shown << " parameters changed from default"
      << (ps.totalParameters > shown ? " (" + String (ps.totalParameters - shown) + " MIDI controller stand-ins not listed)" : String())
      << "\n";
    for (auto& p : ps.params)
        if (p.changed)
            s << "    " << p.name << " = " << p.valueText << "  (default " << p.defaultText << ")" << (p.isBypass && ! p.name.containsIgnoreCase ("bypass") ? "  [bypass]" : "") << (p.automatable ? "" : "  [not automatable]") << (p.setForTest ? "  [set by TestRig for the external input]" : "") << "\n";
    StringArray live;
    for (auto& p : ps.params)
        if (p.readOnly) live.add (p.name);
    const int atDefault = shown - changed - live.size();
    if (atDefault > 0)
        s << "    " << atDefault << (changed > 0 ? " other" : "") << " parameter" << (atDefault == 1 ? "" : "s") << " at default\n";
    if (! live.isEmpty())
        s << "    " << live.size() << " read-only (live), set by the plug-in as it plays and not part of its state: " << live.joinIntoString (", ") << "\n";
    return s;
}

String settingsCsv (const TestReport& r)
{
    const auto q = [] (const String& t) { return "\"" + t.replace ("\"", "\"\"") + "\""; };
    String s ("index,name,value_text,normalised,default_normalised,changed,automatable,set_by_testrig,read_only\n");
    for (auto& p : r.pluginSettings.params)
        s << p.index << "," << q (p.name) << "," << q (p.valueText) << "," << String (p.value, 6) << ","
          << String (p.defaultValue, 6) << "," << (p.changed ? 1 : 0) << "," << (p.automatable ? 1 : 0) << "," << (p.setForTest ? 1 : 0) << "," << (p.readOnly ? 1 : 0) << "\n";
    return s;
}

String extInputText (const TestReport& r)
{
    const auto& e = r.extInput;
    if (! e.used) return {};
    String s;
    s << "Ext input [" << verdictName (e.verdict) << "]  Instrument tested as an effect through " << e.describe() << ".";
    if (e.inputBuses > 1) s << " Its other input" << (e.inputBuses > 2 ? "s get" : " gets") << " silence.";
    s << "\n";
    if (e.summary.isNotEmpty() && r.error.isEmpty()) s << "    " << e.summary << "\n";
    for (auto& f : e.findings) s << "    " << f << "\n";
    if (e.profileLabel.isNotEmpty())
    {
        s << "    " << e.profileLabel << " (for the run only; put back afterwards): " << e.profileChanges.joinIntoString ("; ") << "\n"
          << "    " << e.profileWhy << "\n";
    }
    return s;
}

String make (const TestReport& r)
{
    String s;
    s << "TestRig report: " << r.plugin.name << " " << r.plugin.version << " (" << r.plugin.manufacturerName << ", "
      << r.plugin.pluginFormatName << (r.extInput.used ? " instrument, tested as an effect through its audio input" : r.isEffect ? " effect" : " instrument") << ")\n"
      << r.plugin.fileOrIdentifier << "\n"
      << r.started.toString (true, true) << ", took " << String (r.secondsTaken, 1) << " s"
      << (r.cancelled ? "  ** STOPPED before the end **" : "") << "\n";
    if (! r.machine.isEmpty())
        s << "Tested on " << r.machine.describe() << "\n";

    String rates;
    for (double sr : r.settings.sampleRates) rates << (rates.isEmpty() ? "" : ", ") << sr;
    s << "Sample rates " << rates << "; block " << r.settings.blockSize << (r.isEffect ? "; tones at notes " : "; notes ")
      << MidiMessage::getMidiNoteName (r.settings.lowNote, true, true, 4) << "-"
      << MidiMessage::getMidiNoteName (r.settings.highNote, true, true, 4) << " every " << r.settings.noteStep
      << (r.isEffect ? "; test tones at " + String (roundToInt (r.settings.fxInputDb)) + " dBFS peak" : String()) << "\n\n";

    if (r.error.isNotEmpty())
        return s + extInputText (r) + (r.extInput.used ? "\n" : "") + "ERROR: " + r.error + "\n";

    s << "OVERALL: " << verdictName (r.overall()) << "\n\n";

    if (r.stateNotRestored.size() > 0)
        s << "NOTE (saved state): " << r.stateNote() << "\n\n";

    s << settingsText (r.pluginSettings) << "\n";

    if (r.extInput.used)
        s << extInputText (r) << "\n";

    if (r.settings.runParamNoise)
    {
        // a run of its own, not the standard tests
        s << paramNoiseText (r);
        return s;
    }

    s << "Aliasing  [" << verdictName (r.aliasing.verdict) << "]  " << r.aliasing.summary << "\n";
    for (auto& rate : r.aliasing.rates)
    {
        const AliasNote* worst = nullptr;
        for (auto& n : rate.notes) if (! n.silent && (worst == nullptr || n.worstSpurDbc > worst->worstSpurDbc)) worst = &n;
        if (worst == nullptr) { s << "    " << rate.sampleRate << " Hz: silent\n"; continue; }
        s << "    " << rate.sampleRate << " Hz: worst spur " << worst->spurText()
          << (worst->belowFloor() ? String() : " (" + MidiMessage::getMidiNoteName (worst->note, true, true, 4) + ")") << "\n";
    }

    s << "\nDenormals [" << verdictName (r.denormals.verdict) << "]  " << r.denormals.summary << "\n";
    for (auto& f : r.denormals.findings)
        s << "    " << f << "\n";

    s << "\nNaN/Inf   [" << verdictName (r.nan.verdict) << "]  " << r.nan.summary << "\n";
    for (auto& c : r.nan.cases)
        if (c.verdict == Verdict::fail || c.verdict == Verdict::warn)
            s << "    " << verdictName (c.verdict) << "  " << c.group << " / " << c.name << ": " << c.detail << "\n";

    if (r.isEffect && r.response.verdict != Verdict::notRun)
    {
        s << "\nResponse  [" << verdictName (r.response.verdict) << "]  " << r.response.summary << "\n";
        for (auto& f : r.response.findings)
            s << "    " << f << "\n";
    }

    if (r.distortion.verdict != Verdict::notRun)
    {
        s << "\nDistortion [" << verdictName (r.distortion.verdict) << "]  " << r.distortion.summary << "\n";
        for (auto& f : r.distortion.findings)
            s << "    " << f << "\n";
    }

    return s;
}

String distortionCsv (const TestReport& r)
{
    String s ("sample_rate,fft_size,note,input_hz,input_dbfs,f0_hz,fundamental_dbfs,thd_percent,thd_db,harmonics_counted,thd_h2_h10_percent,thd_h2_h10_db,"
              "thdn_percent,thdn_db,even_db,odd_db,noise_floor_median_db");
    for (int h = 2; h <= 10; ++h) s << ",h" << h << "_db";
    for (int h = 2; h <= 10; ++h) s << ",h" << h << "_at_floor";
    s << ",silent\n";

    for (auto& d : r.distortion.rates)
    {
        s << d.sampleRate << "," << d.fftSize << "," << (d.note >= 0 ? MidiMessage::getMidiNoteName (d.note, true, true, 4) : String()) << ","
          << (d.inputHz > 0 ? String (d.inputHz, 4) : String()) << "," << (d.inputHz > 0 ? String (d.inputDbfs, 2) : String()) << ","
          << String (d.f0, 4) << "," << String (d.fundamentalDbfs, 3) << "," << String (d.thdPercent, 5) << "," << String (d.thdDb, 3) << ","
          << d.harmonicsCounted << "," << String (d.thd10Percent, 5) << "," << String (d.thd10Db, 3) << ","
          << String (d.thdnPercent, 5) << "," << String (d.thdnDb, 3) << "," << String (d.evenDb, 2) << "," << String (d.oddDb, 2) << ","
          << String (d.noiseFloorDbc, 2);
        for (int h = 2; h <= 10; ++h)
        {
            const DistortionHarmonic* x = nullptr;
            for (auto& dh : d.harmonics) if (dh.h == h) x = &dh;
            s << "," << (x != nullptr && ! x->aboveNyquist ? String (x->dbc, 3) : String());
        }
        for (int h = 2; h <= 10; ++h)
        {
            const DistortionHarmonic* x = nullptr;
            for (auto& dh : d.harmonics) if (dh.h == h) x = &dh;
            s << "," << (x != nullptr && x->atFloor ? "1" : "0");
        }
        s << "," << (d.silent ? "1" : "0") << "\n";
    }
    return s;
}

String distortionSpectrumCsv (const TestReport& r)
{
    String s ("sample_rate,hz,db_re_fundamental\n");
    for (auto& d : r.distortion.rates)
    {
        const double bin = d.binHz();
        if (bin <= 0) continue;
        const int lo = (int) std::ceil (20.0 / bin), hi = jmin ((int) d.spectrumDb.size() - 1, (int) (jmin (20000.0, d.sampleRate / 2) / bin));
        for (int k = lo; k <= hi; ++k)
            s << d.sampleRate << "," << String (k * bin, 3) << "," << String (d.spectrumDb[(size_t) k], 2) << "\n";
    }
    return s;
}

String aliasCsv (const TestReport& r)
{
    String s ("sample_rate,note,note_name,expected_f0_hz,measured_f0_hz,peak_dbfs,worst_spur_dbc,worst_spur_hz,inharmonic_dbc,silent,measurement_floor_dbc,below_floor\n");
    for (auto& rate : r.aliasing.rates)
        for (auto& n : rate.notes)
            s << rate.sampleRate << "," << n.note << "," << MidiMessage::getMidiNoteName (n.note, true, true, 4) << ","
              << String (n.expectedF0, 3) << "," << String (n.measuredF0, 3) << "," << String (n.peakDbfs, 2) << ","
              << String (n.worstSpurDbc, 2) << "," << String (n.worstSpurHz, 1) << "," << String (n.inharmonicDbc, 2) << ","
              << (n.silent ? "1" : "0") << "," << String (n.floorDbc, 1) << "," << (! n.silent && n.belowFloor() ? "1" : "0") << "\n";
    return s;
}

String responseCsv (const TestReport& r)
{
    String s ("sample_rate,hz,left_db,left_phase_deg,right_db,right_phase_deg\n");
    for (auto& rate : r.response.rates)
        for (size_t i = 0; i < rate.hz.size() && ! rate.h.empty(); ++i)
        {
            s << rate.sampleRate << "," << String (rate.hz[i], 2);
            for (size_t ch = 0; ch < 2; ++ch)
            {
                if (ch < rate.h.size())
                    s << "," << String (FreqResponse::db (rate.h[ch][i]), 3) << "," << String (FreqResponse::degrees (rate.h[ch][i]), 2);
                else
                    s << ",,";
            }
            s << "\n";
        }
    return s;
}

String nanCsv (const TestReport& r)
{
    String s ("group,case,verdict,peak_dbfs,detail\n");
    const auto q = [] (const String& t) { return "\"" + t.replace ("\"", "\"\"") + "\""; };
    for (auto& c : r.nan.cases)
        s << q (c.group) << "," << q (c.name) << "," << verdictName (c.verdict) << ","
          << String (c.peak > 0 ? 20.0 * std::log10 (c.peak) : -1000.0, 2) << "," << q (c.detail) << "\n";
    return s;
}

//==============================================================================
namespace
{
    String heading (const String& name, Verdict v, const String& summary)
    {
        return name + "  [" + verdictName (v) + "]  " + summary + "\n";
    }

    String indented (const StringArray& lines)
    {
        String s;
        for (auto& l : lines) s << "    " << l.trimEnd() << "\n";
        return s;
    }
}

String aliasingText (const TestReport& r)
{
    const auto& a = r.aliasing;
    if (a.verdict == Verdict::notRun) return "Aliasing  [" + verdictName (a.verdict) + "]  The aliasing test wasn't run.\n";
    String s = heading ("Aliasing", a.verdict, a.summary);
    for (auto& rate : a.rates)
    {
        s << "\n" << String (rate.sampleRate / 1000.0, 1) << " kHz\n"
          << "    Note\tExpected f0 Hz\tMeasured f0 Hz\tPeak dBFS\tWorst spur\tSpur Hz\tInharmonic dBc\n";
        for (auto& n : rate.notes)
        {
            s << "    " << MidiMessage::getMidiNoteName (n.note, true, true, 4) << "\t" << String (n.expectedF0, 2) << "\t";
            if (n.silent) { s << "silent\n"; continue; }
            s << String (n.measuredF0, 2) << "\t" << String (n.peakDbfs, 1) << "\t" << n.spurText() << "\t"
              << (n.belowFloor() ? String() : String (n.worstSpurHz, 1)) << "\t" << String (n.inharmonicDbc, 1) << "\n";
        }
    }
    return s;
}

String denormalText (const TestReport& r)
{
    const auto& d = r.denormals;
    if (d.verdict == Verdict::notRun) return "Denormals  [" + verdictName (d.verdict) + "]  The denormal test wasn't run.\n";
    String s = heading ("Denormals", d.verdict, d.summary);
    s << indented (d.findings) << "\n"
      << "    " << String (d.sampleRate / 1000.0, 1) << " kHz, " << d.blockSize << "-sample blocks"
      << (d.cpu.isNotEmpty() ? ", on " + d.cpu : String()) << "\n"
      << "    Block time before any note:  " << roundToInt (d.silentMicros) << " us\n"
      << "    Tail block, FTZ off/on:  " << roundToInt (d.tailMicros) << " / " << roundToInt (d.tailMicrosFTZ) << " us\n"
      << "    Denormal samples in output:  " << String (d.subnormalOutputSamples) << "\n"
      << "    " << (d.silentAfterSeconds >= 0 ? "Silent " + String (d.silentAfterSeconds - d.noteOffSeconds, 2) + " s after note-off"
                                              : String ("Never reaches exact silence")) << "\n";
    return s;
}

String nanText (const TestReport& r)
{
    const auto& n = r.nan;
    if (n.verdict == Verdict::notRun) return "NaN/Inf  [" + verdictName (n.verdict) + "]  The NaN/Inf test wasn't run.\n";
    String s = heading ("NaN/Inf", n.verdict, n.summary);
    s << "    " << String ((double) n.samplesChecked / 1.0e6, 1) << " million samples checked\n";
    String group;
    for (auto& c : n.cases)
    {
        if (c.group != group) { group = c.group; s << "\n" << group << "\n"; }
        s << "    " << verdictName (c.verdict) << "\t" << c.name << "\t" << c.detail << "\n";
    }
    return s;
}

String responseText (const TestReport& r)
{
    const auto& rs = r.response;
    if (! r.isEffect || rs.verdict == Verdict::notRun) return "Response  [" + verdictName (rs.verdict) + "]  The response test wasn't run.\n";
    String s = heading ("Response", rs.verdict, rs.summary);
    s << indented (rs.findings);
    for (auto& rr : rs.rates)
    {
        s << "    " << String (rr.sampleRate / 1000.0, 1) << " kHz:  reported latency " << rr.reportedLatency << " samples";
        for (size_t ch = 0; ch < rr.peakOffset.size(); ++ch)
            s << (ch == 0 ? ", impulse peak " : ", ") << (ch == 0 ? "L " : "R ") << (rr.peakOffset[ch] > 0 ? "+" : "") << rr.peakOffset[ch];
        s << (rr.silent ? ", silent" : "") << "\n";
    }
    return s;
}

String distortionText (const TestReport& r)
{
    const auto& dt = r.distortion;
    if (dt.verdict == Verdict::notRun) return "Distortion  [" + verdictName (dt.verdict) + "]  The distortion test wasn't run.\n";
    String s = heading ("Distortion", dt.verdict, dt.summary);
    s << indented (dt.findings);   // per rate: THD, THD+N, H2..H10, even/odd
    return s;
}

String paramNoiseText (const TestReport& r)
{
    const auto& pn = r.paramNoise;
    if (pn.verdict == Verdict::notRun) return "Param noise  [" + verdictName (pn.verdict) + "]  The parameter noise test wasn't run.\n";

    StringArray notes;
    for (int n : pn.notes) notes.add (MidiMessage::getMidiNoteName (n, true, true, 4));
    String s = heading ("Param noise", pn.verdict, pn.summary);
    s << "    " << (r.isEffect ? "Tones at " : "Holding ") << notes.joinIntoString (", ") << " at " << pn.sampleRate << " Hz, blocks of " << pn.blockSize
      << "; " << String (pn.secondsPerParameter, 1) << " s per parameter: settle, slow sweep 0 -> 1, fast sweeps 1 -> 0 -> 1, "
      << "jumps 1 -> 0 -> 1 and to " << ParamNoise::randomJumps << " random values, back to its setting.\n"
      << "    A click is scored against the loudest the held sound (nothing moving) ever reaches: WARN from +" << String (pn.warnDb, 0)
      << " dB, FAIL from +" << String (pn.failDb, 0) << " dB (switches: WARN at worst).\n";
    if (pn.filter.isNotEmpty()) s << "    Only parameters whose names contain: " << pn.filter << "\n";
    if (pn.skipped > 0) s << "    " << pn.skipped << " parameter" << (pn.skipped == 1 ? "" : "s") << " left out (read-only, MIDI controller stand-ins"
                          << (pn.filter.isNotEmpty() ? ", not matching" : "") << " or over the limit)\n";
    s << "\n";
    for (auto& c : pn.cases)
        s << "    " << verdictName (c.verdict).paddedRight (' ', 5) << " " << c.name << ": " << c.detail << "\n";
    return s;
}

String paramNoiseCsv (const TestReport& r)
{
    const auto q = [] (const String& t) { return "\"" + t.replace ("\"", "\"\"") + "\""; };
    String s ("index,name,verdict,excess_db,worst_score_db,baseline_db,worst_seconds,worst_step,stepped,steps,nan_inf_samples,peak_dbfs\n");
    for (auto& c : r.paramNoise.cases)
        s << c.index << "," << q (c.name) << "," << verdictName (c.verdict) << "," << String (c.excessDb, 2) << "," << String (c.worstDb, 2) << ","
          << String (c.baselineDb, 2) << "," << String (c.worstSeconds, 4) << "," << q (c.worstStep) << "," << (c.stepped ? 1 : 0) << ","
          << (c.stepped ? c.numSteps : 0) << "," << c.badSamples << "," << String (c.peakDbfs, 1) << "\n";
    return s;
}

bool writeClip (const ParamNoiseCase& c, double sampleRate, const File& file)
{
    if (c.clip.empty() || c.clip[0].empty()) return false;
    file.deleteFile();
    std::unique_ptr<OutputStream> out (file.createOutputStream());
    if (out == nullptr) return false;

    WavAudioFormat wav;
    auto w = wav.createWriterFor (out, AudioFormatWriterOptions{}.withSampleRate (sampleRate)
                                                                  .withNumChannels ((int) c.clip.size())
                                                                  .withBitsPerSample (24));
    if (w == nullptr) return false;

    std::vector<const float*> chans;
    for (auto& ch : c.clip) chans.push_back (ch.data());
    return w->writeFromFloatArrays (chans.data(), (int) chans.size(), (int) c.clip[0].size());
}

int writeParamNoiseClips (const TestReport& r, const File& folder, bool all, const String& prefix)
{
    int n = 0;
    for (auto& c : r.paramNoise.cases)
    {
        if (! all && c.verdict != Verdict::fail && c.verdict != Verdict::warn) continue;
        if (n == 0) folder.createDirectory();
        const auto name = File::createLegalFileName (prefix + verdictName (c.verdict) + " " + c.name) + ".wav";
        if (writeClip (c, r.paramNoise.sampleRate, folder.getChildFile (name))) ++n;
    }
    return n;
}

String paramTable (const std::vector<const ParamSetting*>& params)
{
    String s ("Parameter\tValue\tDefault\tChanged\n");
    for (auto* p : params)
        s << p->name << (p->isBypass && ! p->name.containsIgnoreCase ("bypass") ? "  (bypass)" : "")
          << (p->readOnly ? "  (read-only, live)" : p->automatable ? "" : "  (not automatable)") << (p->setForTest ? "  (set by TestRig for the external input)" : "")
          << "\t" << p->valueText << "\t" << p->defaultText << "\t" << (p->changed ? "yes" : "") << "\n";
    return s;
}

String full (const TestReport& r)
{
    String s = make (r);
    if (r.error.isNotEmpty()) return s;
    if (! r.settings.runParamNoise)   // (make() has the whole parameter noise list already)
    {
        s << "\n---- Details ----\n\n" << aliasingText (r) << "\n" << denormalText (r) << "\n" << nanText (r) << "\n";
        if (r.isEffect) s << responseText (r) << "\n";
        s << distortionText (r);
    }
    if (! r.pluginSettings.params.empty())
    {
        std::vector<const ParamSetting*> all;
        for (auto& p : r.pluginSettings.params) all.push_back (&p);
        s << "\nEvery parameter as tested\n" << paramTable (all);
    }
    return s;
}

}
