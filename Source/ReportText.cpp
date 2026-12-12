#include "ReportText.h"
#include "FreqResponse.h"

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
            s << "    " << p.name << " = " << p.valueText << "  (default " << p.defaultText << ")" << (p.isBypass && ! p.name.containsIgnoreCase ("bypass") ? "  [bypass]" : "") << (p.automatable ? "" : "  [not automatable]") << "\n";
    if (shown - changed > 0)
        s << "    " << (shown - changed) << (changed > 0 ? " other" : "") << " parameter" << (shown - changed == 1 ? "" : "s") << " at default\n";
    return s;
}

String settingsCsv (const TestReport& r)
{
    const auto q = [] (const String& t) { return "\"" + t.replace ("\"", "\"\"") + "\""; };
    String s ("index,name,value_text,normalised,default_normalised,changed,automatable\n");
    for (auto& p : r.pluginSettings.params)
        s << p.index << "," << q (p.name) << "," << q (p.valueText) << "," << String (p.value, 6) << ","
          << String (p.defaultValue, 6) << "," << (p.changed ? 1 : 0) << "," << (p.automatable ? 1 : 0) << "\n";
    return s;
}

String make (const TestReport& r)
{
    String s;
    s << "TestRig report: " << r.plugin.name << " " << r.plugin.version << " (" << r.plugin.manufacturerName << ", "
      << r.plugin.pluginFormatName << (r.isEffect ? " effect" : " instrument") << ")\n"
      << r.plugin.fileOrIdentifier << "\n"
      << r.started.toString (true, true) << ", took " << String (r.secondsTaken, 1) << " s"
      << (r.cancelled ? "  ** STOPPED before the end **" : "") << "\n";

    String rates;
    for (double sr : r.settings.sampleRates) rates << (rates.isEmpty() ? "" : ", ") << sr;
    s << "Sample rates " << rates << "; block " << r.settings.blockSize << (r.isEffect ? "; tones at notes " : "; notes ")
      << MidiMessage::getMidiNoteName (r.settings.lowNote, true, true, 4) << "-"
      << MidiMessage::getMidiNoteName (r.settings.highNote, true, true, 4) << " every " << r.settings.noteStep
      << (r.isEffect ? "; test tones at " + String (roundToInt (r.settings.fxInputDb)) + " dBFS peak" : String()) << "\n\n";

    if (r.error.isNotEmpty())
        return s + "ERROR: " + r.error + "\n";

    s << "OVERALL: " << verdictName (r.overall()) << "\n\n";

    if (r.stateNotRestored.size() > 0)
        s << "NOTE (saved state): " << r.stateNote() << "\n\n";

    s << settingsText (r.pluginSettings) << "\n";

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

}
