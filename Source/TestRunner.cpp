#include "TestRunner.h"
#include "CrashNote.h"
#include "HarmonicAnalysis.h"
#include "FreqResponse.h"
#include "DistortionAnalysis.h"
#include "ExtInput.h"
#include "ParamFlags.h"
#include <algorithm>
#include <random>

using namespace juce;

namespace
{
    float median (std::vector<float> v)
    {
        if (v.empty()) return 0.0f;
        auto mid = v.begin() + (std::ptrdiff_t) (v.size() / 2);
        std::nth_element (v.begin(), mid, v.end());
        return *mid;
    }

    float toDb (double linear) { return linear > 0 ? (float) (20.0 * std::log10 (linear)) : -1000.0f; }

    String dbString (double linear)
    {
        if (linear <= 0) return "silence (exact 0)";
        return String (toDb (linear), 1) + " dBFS";
    }

    String rateName (double sr) { return String (sr / 1000.0, ((int64) sr) % 1000 == 0 ? 0 : 1) + " kHz"; }

    String noteName (int n) { return MidiMessage::getMidiNoteName (n, true, true, 4); }

    String hzName (double hz) { return hz >= 1000 ? String (hz / 1000.0, 2) + " kHz" : String (hz, 1) + " Hz"; }

    /** A tone's pitch for status text: "440 Hz", "1.05 kHz". */
    String toneHz (double hz) { return hz >= 1000 ? String (hz / 1000.0, 2) + " kHz" : String (roundToInt (hz)) + " Hz"; }

    /** Restores the thread's FTZ state when it goes out of scope. */
    struct FtzState
    {
        explicit FtzState (bool on) : was (FloatVectorOperations::areDenormalsDisabled())
        {
            FloatVectorOperations::disableDenormalisedNumberSupport (on);
        }
        ~FtzState() { FloatVectorOperations::disableDenormalisedNumberSupport (was); }
        const bool was;
    };

    void addChord (std::vector<std::pair<int64, MidiMessage>>& ev, int64 on, int64 off, std::initializer_list<int> notes, int velocity)
    {
        for (int n : notes)
        {
            ev.push_back ({ on,  MidiMessage::noteOn (1, n, (uint8) velocity) });
            ev.push_back ({ off, MidiMessage::noteOff (1, n) });
        }
    }

    /** The "MIDI CC c|n" stand-ins JUCE-built VST3s add: not the plug-in's own parameters */
    bool isMidiStandIn (const String& name)
    {
        return name.startsWith ("MIDI CC ") && name.containsChar ('|')
            && name.substring (8).removeCharacters ("|").containsOnly ("0123456789");
    }

    String describeProblem (const SampleCheck::Tally& t, double rate)
    {
        String s;
        if (t.nans > 0) s << t.nans << " NaN";
        if (t.infs > 0) s << (s.isEmpty() ? "" : ", ") << t.infs << " Inf";
        s << " samples, first at " << String ((double) t.firstBadSample / rate, 4) << " s (channel " << (t.firstBadChannel + 1) << ")";
        return s;
    }
}

//==============================================================================
TestRunner::TestRunner (AudioPluginInstance& p, TestSettings s, ProgressFn pf, LogFn lf)
    : plugin (p), settings (std::move (s)), progress (std::move (pf)), log (std::move (lf))
{
    if (! progress) progress = [] (double, const String&) {};
    if (! log) log = [] (const String&) {};
}

static constexpr float paramTolerance = 1.0e-4f;

bool TestRunner::setUpBuses (String& error, TestReport& report)
{
    isEffect = ! plugin.getPluginDescription().isInstrument;
    if (! isEffect && settings.instrumentAsEffect)
    {
        isEffect = extIn = true;
        return setUpExtInput (error, report.extInput);
    }

    // An instrument gets no audio in: main output stereo, every input bus off.
    // An effect: main input and output stereo, side-chains off. If the
    // plug-in won't have that, try just the side-chains off; if not even
    // that, leave it as it comes.
    //
    // Extra output buses stay as the plug-in has them. A disabled bus reaches
    // a VST3 plug-in as null channel pointers, and some write every output
    // regardless: Korg's VST2-to-3 bridge (M1, 8 stereo outs) did, and
    // crashed. Only the main output is tested; the rest are left unread.
    auto layout = plugin.getBusesLayout();
    for (int i = 0; i < layout.inputBuses.size(); ++i)
        if (! isEffect || i > 0)
            layout.inputBuses.getReference (i) = AudioChannelSet::disabled();

    auto stereo = layout;
    if (! stereo.outputBuses.isEmpty())
        stereo.outputBuses.getReference (0) = AudioChannelSet::stereo();
    if (isEffect && ! stereo.inputBuses.isEmpty())
        stereo.inputBuses.getReference (0) = AudioChannelSet::stereo();

    if (! plugin.setBusesLayout (stereo))
        plugin.setBusesLayout (layout);

    numOutputs = plugin.getMainBusNumOutputChannels();
    if (numOutputs <= 0)
        numOutputs = plugin.getTotalNumOutputChannels();

    numInputs = isEffect ? plugin.getMainBusNumInputChannels() : 0;
    numChannels = jmax (plugin.getTotalNumInputChannels(), plugin.getTotalNumOutputChannels());

    if (numOutputs <= 0)
    {
        error = "The plug-in has no audio outputs.";
        return false;
    }

    if (isEffect && numInputs <= 0)
    {
        error = "The effect has no audio input to feed.";
        return false;
    }

    log (String (isEffect ? "Effect" : "Instrument") + ". Buses: " + String (plugin.getTotalNumInputChannels()) + " in, "
         + String (plugin.getTotalNumOutputChannels()) + " out; testing the main output's "
         + String (numOutputs) + " channel(s)"
         + (isEffect ? ", feeding test audio into the main input's " + String (numInputs) + " at "
                       + String (roundToInt (settings.fxInputDb)) + " dBFS peak" : String()));
    return true;
}

/** An instrument as an effect: its external input on (stereo, or mono if
    it won't take stereo), any other input left as it comes (it gets silence)
    or, failing that, off; the main output stereo, the other outputs off. */
bool TestRunner::setUpExtInput (String& error, ExtInputResult& r)
{
    const auto buses = ExtInput::inputBuses (plugin);
    r.used = true;
    r.inputBuses = (int) buses.size();
    r.gate = settings.extInputGate;
    r.gateNote = settings.extInputGateNote;
    r.velocity = settings.velocity;

    const int bus = settings.extInputBus >= 0 ? settings.extInputBus : ExtInput::chooseBus (buses);
    if (bus < 0 || bus >= (int) buses.size())
    {
        error = buses.empty() ? String ("This instrument has no audio input, so it can't be tested as an effect.")
                              : "It has no input bus " + String (bus) + " (it has " + String ((int) buses.size()) + ", numbered from 0).";
        return false;
    }
    r.bus = bus;
    r.busName = buses[(size_t) bus].name;

    // extra outputs left as they are: see setUpBuses
    auto base = plugin.getBusesLayout();
    if (! base.outputBuses.isEmpty())
        base.outputBuses.getReference (0) = AudioChannelSet::stereo();

    bool ok = false;
    for (auto set : { AudioChannelSet::stereo(), AudioChannelSet::mono() })
        for (bool keepOthers : { true, false })
        {
            if (ok) break;
            auto l = base;
            for (int i = 0; i < l.inputBuses.size(); ++i)
                if (i == bus) l.inputBuses.getReference (i) = set;
                else if (! keepOthers) l.inputBuses.getReference (i) = AudioChannelSet::disabled();
            ok = plugin.setBusesLayout (l);
        }

    numInputs = plugin.getChannelCountOfBus (true, bus);
    if (! ok || numInputs <= 0)
    {
        error = "Couldn't switch on its \"" + r.busName + "\" input (bus " + String (bus) + "): the plug-in refused every layout "
                "TestRig tried (that input stereo or mono, the main output stereo).";
        return false;
    }
    inputOffset = plugin.getChannelIndexInProcessBlockBuffer (true, bus, 0);
    r.channels = numInputs;
    gateNote = settings.extInputGate ? jlimit (0, 127, settings.extInputGateNote) : -1;

    numOutputs = plugin.getMainBusNumOutputChannels();
    if (numOutputs <= 0)
        numOutputs = plugin.getTotalNumOutputChannels();
    numChannels = jmax (plugin.getTotalNumInputChannels(), plugin.getTotalNumOutputChannels());
    if (numOutputs <= 0)
    {
        error = "The plug-in has no audio outputs.";
        return false;
    }

    log ("Instrument tested as an effect through " + r.describe() + ". Buses: " + String (plugin.getTotalNumInputChannels()) + " in ("
         + String ((int) buses.size()) + (buses.size() == 1 ? " bus" : " buses") + "), " + String (plugin.getTotalNumOutputChannels())
         + " out; feeding test audio at " + String (roundToInt (settings.fxInputDb)) + " dBFS peak into channels "
         + String (inputOffset + 1) + "-" + String (inputOffset + numInputs) + " of the process buffer"
         + (buses.size() > 1 ? ", silence into the other inputs" : String()));
    return true;
}

/** A known instrument whose external input is heard only once some of its
    settings change (Minisonic: EXT IN must be patched): change them for the
    run, after keeping the user's own state to put back at the very end. */
void TestRunner::applyProfile (ExtInputResult& r)
{
    if (! settings.extInputProfile)
        return;
    const auto prof = ExtInput::profileFor (plugin);
    if (! prof.has_value())
        return;

    flushParameters();
    plugin.getStateInformation (userState);
    userValues.clear();
    for (auto* p : plugin.getParameters())
        userValues.push_back (p->getValue());

    auto& params = plugin.getParameters();
    for (auto& c : prof->changes)
        for (int i = 0; i < params.size(); ++i)
        {
            auto* p = params[i];
            if (! p->getName (256).trim().equalsIgnoreCase (c.name)) continue;
            if (isReadOnly (i))
            {
                log ("  (" + prof->label + ": " + c.name + " is read-only; left as it is)");
                break;
            }
            const float v = c.text.isEmpty() ? 0.0f : ExtInput::valueForText (*p, c.text);
            if (v < 0)
            {
                log ("  (" + prof->label + ": " + c.name + " has no value \"" + c.text + "\"; left as it is)");
                break;
            }
            const auto before = p->getCurrentValueAsText().trim();
            if (std::abs (p->getValue() - v) > paramTolerance)
            {
                p->setValue (v);
                r.profileChanges.add (c.name + ": " + before + " -> " + p->getCurrentValueAsText().trim());
                profileParams.push_back (i);
            }
            break;
        }

    if (r.profileChanges.isEmpty())
        return;

    profileApplied = true;
    r.profileLabel = prof->label;
    r.profileWhy = prof->why;
    log (prof->label + " (for this run only; your settings are put back afterwards): " + r.profileChanges.joinIntoString ("; "));
}

void TestRunner::putBackUserState()
{
    if (! profileApplied)
        return;
    if (userState.getSize() > 0)
        plugin.setStateInformation (userState.getData(), (int) userState.getSize());
    auto& params = plugin.getParameters();
    for (int i = 0; i < params.size() && i < (int) userValues.size(); ++i)
        if (! isReadOnly (i) && std::abs (params[i]->getValue() - userValues[(size_t) i]) > paramTolerance)
            params[i]->setValue (userValues[(size_t) i]);
    flushParameters();
}

/** Two short renders with the note held, the input silent and then three
    probe tones in it: does anything of the tones come out? Without this an
    input that goes nowhere would "pass" every test on the synth's silence. */
bool TestRunner::checkExtInput (ExtInputResult& r)
{
    const double sr = settings.sampleRates.empty() ? 44100.0 : settings.sampleRates.front();
    const int bs = settings.blockSize;
    const auto hz = ExtInput::probeHz();

    const auto measure = [&] (const Script& script, std::vector<std::vector<float>>& keep, float& peak, const String& what)
    {
        restoreState();
        prepare (sr, bs);
        plugin.reset();
        const int64 settle = (int64) (0.3 * sr) + jmax (0, plugin.getLatencySamples());
        const int64 capture = (int64) (0.5 * sr);
        keep.assign ((size_t) jmin (2, numOutputs), {});
        peak = 0;
        auto tally = render (settle + capture, script, bs, [&] (int64 pos, const float* const* out, int, int n, double)
        {
            for (size_t ch = 0; ch < keep.size(); ++ch)
                for (int i = 0; i < n; ++i)
                    if (pos + i >= settle)
                    {
                        const float x = out[ch][i];
                        const float v = SampleCheck::classify (x) == SampleCheck::Kind::normal ? x : 0.0f;
                        keep[ch].push_back (v);
                        peak = jmax (peak, std::abs (v));
                    }
        });
        noteSighting ("External input check, " + what + " at " + rateName (sr), tally);
        render (bs, Events{}, bs);
        plugin.reset();
    };

    std::vector<std::vector<float>> silent, toned;
    float silentPeak = 0, tonePeak = 0;
    measure (Script{}, silent, silentPeak, "input silent");
    const int64 forever = (int64) (10.0 * sr);
    measure (Script { {}, tones (hz, Decibels::decibelsToGain (settings.fxInputDb), 0, forever) }, toned, tonePeak, "probe tones in");

    std::vector<ExtInput::ProbeTone> probes;
    for (double f : hz)
    {
        ExtInput::ProbeTone t;
        t.hz = f;
        for (size_t ch = 0; ch < silent.size(); ++ch)
        {
            t.silentDb = jmax (t.silentDb, ExtInput::toneLevelDb (silent[ch].data(), (int) silent[ch].size(), f, sr));
            t.toneDb = jmax (t.toneDb, ExtInput::toneLevelDb (toned[ch].data(), (int) toned[ch].size(), f, sr));
        }
        probes.push_back (t);
        r.probes.push_back ({ t.hz, t.silentDb, t.toneDb });
    }
    const auto j = ExtInput::judge (probes);
    r.reaches = j.reaches;
    r.bestRiseDb = j.bestRiseDb;
    r.bestHz = j.bestHz;
    r.ownSoundDbfs = toDb (silentPeak);
    r.toneOutDbfs = toDb (tonePeak);

    StringArray levels;
    for (auto& p : probes)
        levels.add (toneHz (p.hz) + " " + (p.toneDb <= -199.0f ? String ("nothing") : String (p.toneDb, 1) + " dBFS")
                    + " (" + (p.silentDb <= -199.0f ? String ("nothing") : String (p.silentDb, 1)) + " silent)");
    const auto levelText = "Probe tones out: " + levels.joinIntoString (", ") + ".";
    log ("External input check at " + rateName (sr) + ": " + levelText + " Output peak " + dbString (tonePeak)
         + " with the tones, " + dbString (silentPeak) + " with the input silent.");

    if (! r.reaches)
    {
        r.verdict = Verdict::fail;
        const String held = r.gate ? "TestRig held " + noteName (r.gateNote) + " throughout. " : String ("No note was held (--no-gate). ");
        String check;
        if (! r.gate)
            check = "An instrument's amp (its VCA or envelope) usually stays shut without a note: run again with the note held.";
        else if (profileApplied)
            check = "TestRig patched it for the run (" + r.profileChanges.joinIntoString ("; ") + ") and it still didn't come through: "
                    "check EXT IN LEVEL isn't at Off, and that FILTER and ES/VCA1 reach the output (Patch Pan 1, Output Level).";
        else if (ExtInput::profileFor (plugin).has_value() || plugin.getName().containsIgnoreCase ("Minisonic"))
            check = "Check the patch: EXT IN has to be patched into something that reaches the output (FILTER IN1, say), and EXT IN LEVEL not at Off.";
        else
            check = "Check the instrument's own settings: an input or Ext In level turned up in its mixer, the input routed into the filter "
                    "(some synths have a switch or a patch point for it), and a patch whose filter and amp are open. "
                    + String (r.gate ? "If it passes its input only with no note held, run again without the held note." : "If it needs a note to open its amp, run again with the held note.");
        r.summary = "The external input isn't reaching the output: three tones fed into its \"" + r.busName + "\" input made no difference to what came out (best " + String (r.bestRiseDb, 1) + " dB at " + toneHz (r.bestHz) + ", needs +20 dB). "
                  + held + check;
        r.findings.add ("[fail] " + levelText);
        return false;
    }

    r.findings.add ("[pass] " + levelText);
    if (r.ownSoundDbfs > -60.0f && r.ownSoundDbfs > r.toneOutDbfs - 30.0f)
    {
        r.verdict = Verdict::warn;
        r.summary = "The external input reaches the output (" + String (jmin (200.0f, r.bestRiseDb), 0) + " dB up at " + toneHz (r.bestHz) + "), but with the input silent "
                    "it still makes sound of its own (peak " + String (r.ownSoundDbfs, 1) + " dBFS, with the note held): an oscillator or noise "
                    "still in the mix. The tests will count that too, as aliasing, distortion or a bumpy response. Turn it down so only the external "
                    "input is heard.";
        r.findings.add ("[warn] Own sound with the input silent: peak " + String (r.ownSoundDbfs, 1) + " dBFS.");
    }
    else
    {
        r.verdict = Verdict::pass;
        const auto& best = probes[(size_t) jmax (0, j.bestIndex)];
        r.summary = "The external input reaches the output: the " + toneHz (r.bestHz) + " probe tone came out at " + String (best.toneDb, 1) + " dBFS"
                    + (best.silentDb <= -199.0f ? String (", with nothing there with the input silent")
                                                : ", " + String (r.bestRiseDb, 0) + " dB over the input-silent run")
                    + ", and with the input silent the output is " + (silentPeak > 0 ? "quiet (peak " + dbString (silentPeak) + ")." : String ("silent (exact 0)."));
    }
    return true;
}

void TestRunner::prepare (double sampleRate, int maxBlock)
{
    if (currentRate > 0)
        plugin.releaseResources();

    plugin.setNonRealtime (false);
    plugin.setRateAndBufferSizeDetails (sampleRate, maxBlock);
    plugin.prepareToPlay (sampleRate, maxBlock);
    buffer.setSize (numChannels, jmax (1, maxBlock), false, true, false);
    midi.ensureSize (4096);
    currentRate = sampleRate;
    currentMaxBlock = maxBlock;
}

//==============================================================================
//  The user's settings: every test starts from them, and they're put back at
//  the end, so a run never leaves the plug-in different from how it was found
//==============================================================================

/** A VST3 processor only hears about a parameter change (from the editor, or
    from setValue) inside its next process() call, and TestRig processes no
    audio while it's idle, so a change made just before a run hasn't reached
    the processor yet. Its saved state would still have the old value. One
    block of silence delivers everything queued. */
void TestRunner::flushParameters()
{
    const double sr = settings.sampleRates.empty() ? 44100.0 : settings.sampleRates.front();
    prepare (sr, settings.blockSize);
    // not render(): this also runs after a Stop, and must not throw
    MidiBuffer none;
    processOnce (settings.blockSize, none, 0, nullptr);
}

void TestRunner::captureState (TestReport& report)
{
    CrashNote::setStage ("Reading the plug-in's settings (its first block of audio)");
    flushParameters();

    auto& params = plugin.getParameters();
    originalValues.clear();
    for (auto* p : params)
        originalValues.push_back (p->getValue());

    plugin.getStateInformation (originalState);

    // Does the chunk bring back everything the user set? Move every parameter
    // that isn't at its default there, let that reach the processor, load the
    // chunk, and see which ones it left behind. Not the read-only ones: the
    // plug-in writes those as it plays (a meter, a live cutoff readout), so
    // they move between any two snapshots, and no host saves or sets them.
    std::vector<int> moved;
    for (int i = 0; i < params.size(); ++i)
        if (! isReadOnly (i) && std::abs (originalValues[(size_t) i] - params[i]->getDefaultValue()) > paramTolerance)
            moved.push_back (i);

    if (! moved.empty() && originalState.getSize() > 0)
    {
        for (int i : moved) params[i]->setValue (params[i]->getDefaultValue());
        flushParameters();
        plugin.setStateInformation (originalState.getData(), (int) originalState.getSize());

        for (int i : moved)
        {
            auto* p = params[i];
            const float want = originalValues[(size_t) i];
            if (std::abs (p->getValue() - want) > paramTolerance)
                report.stateNotRestored.add (p->getName (64) + " (" + p->getText (want, 64).trim() + " -> " + p->getCurrentValueAsText().trim() + ")");
        }
    }

    if (report.stateNotRestored.size() > 0)
        log ("Note: " + report.stateNote());

    restoreState();
    recordSettings (report.pluginSettings);
}

/** The settings every test runs with (restoreState() puts them back before
    each one), for the report. Every parameter is listed, automatable or not
    (a plug-in may keep real settings, such as a patch, out of automation),
    except the "MIDI CC c|n" stand-ins JUCE-built VST3s add. */
void TestRunner::recordSettings (PluginSettings& out)
{
    const auto withLabel = [] (AudioProcessorParameter& p, const String& text)
    {
        // the unit, for a number: "440.0 Hz", but "Off", not "Off ms"
        const auto label = p.getLabel().trim();
        auto t = text.trim();
        if (label.isNotEmpty() && t.containsAnyOf ("0123456789") && ! t.endsWithIgnoreCase (label)) t << " " << label;
        return t;
    };

    auto& params = plugin.getParameters();
    auto* bypass = plugin.getBypassParameter();
    out = {};
    out.totalParameters = params.size();
    out.stateBytes = originalState.getSize();
    if (plugin.getNumPrograms() > 1)
        out.program = plugin.getProgramName (plugin.getCurrentProgram()).trim();

    for (int i = 0; i < params.size(); ++i)
    {
        auto* p = params[i];
        const bool isBypass = p == bypass;
        if (isMidiStandIn (p->getName (256))) continue;

        ParamSetting s;
        s.index = i;
        s.name = p->getName (256).trim();
        s.value = p->getValue();
        s.defaultValue = p->getDefaultValue();
        s.valueText = withLabel (*p, p->getCurrentValueAsText());
        s.defaultText = withLabel (*p, p->getText (s.defaultValue, 256));
        s.readOnly = isReadOnly (i);
        // a read-only value is the plug-in's latest reading, not a setting
        s.changed = ! s.readOnly && std::abs (s.value - s.defaultValue) > paramTolerance;
        s.isBypass = isBypass;
        s.automatable = p->isAutomatable();
        s.setForTest = std::find (profileParams.begin(), profileParams.end(), i) != profileParams.end();
        out.params.push_back (std::move (s));
    }
}

/** The chunk first, as a DAW reopening a project would, then any parameter
    it didn't bring back is set directly. A setting that is neither a
    parameter nor in the chunk can't be preserved by any host. */
void TestRunner::restoreState()
{
    if (originalState.getSize() > 0)
        plugin.setStateInformation (originalState.getData(), (int) originalState.getSize());

    auto& params = plugin.getParameters();
    for (int i = 0; i < params.size() && i < (int) originalValues.size(); ++i)
        if (! isReadOnly (i) && std::abs (params[i]->getValue() - originalValues[(size_t) i]) > paramTolerance)
            params[i]->setValue (originalValues[(size_t) i]);
}

/** What the plug-in is set to as a test starts: the parameters that aren't at
    their defaults, or the first few if they all are. */
void TestRunner::logParameters()
{
    auto& params = plugin.getParameters();
    if (params.isEmpty()) { log ("  No parameters."); return; }

    StringArray changed;
    for (int i = 0; i < params.size(); ++i)
        if (auto* p = params[i]; ! isReadOnly (i) && std::abs (p->getValue() - p->getDefaultValue()) > paramTolerance)
            changed.add (p->getName (64) + " = " + p->getCurrentValueAsText().trim());

    constexpr int maxShown = 40;
    if (changed.isEmpty())
    {
        StringArray first;
        for (int i = 0; i < jmin (20, params.size()); ++i)
            first.add (params[i]->getName (64) + " = " + params[i]->getCurrentValueAsText().trim());
        log ("  All " + String (params.size()) + " parameters at their defaults: " + first.joinIntoString (", ")
             + (params.size() > 20 ? ", ..." : ""));
        return;
    }

    log ("  " + String (changed.size()) + " of " + String (params.size()) + " parameters changed from their defaults:");
    for (int i = 0; i < jmin (maxShown, changed.size()); i += 4)
    {
        StringArray row;
        for (int j = i; j < jmin (i + 4, maxShown, changed.size()); ++j) row.add (changed[j]);
        log ("    " + row.joinIntoString (",  "));
    }
    if (changed.size() > maxShown)
        log ("    ... and " + String (changed.size() - maxShown) + " more");
}

double TestRunner::processOnce (int n, const MidiBuffer& events, int64 position, const InputFn* input)
{
    jassert (n <= buffer.getNumSamples());

    // A view of the first n samples: the plug-in sees a buffer of exactly n
    AudioBuffer<float> view (buffer.getArrayOfWritePointers(), numChannels, n);
    view.clear();
    midi = events;

    if (input != nullptr && *input)
        for (int ch = 0; ch < numInputs; ++ch)
        {
            float* d = view.getWritePointer (inputOffset + ch);
            for (int i = 0; i < n; ++i)
                d[i] = (*input) (position + i, ch);
        }

    const auto t0 = Time::getHighResolutionTicks();
    plugin.processBlock (view, midi);
    const auto t1 = Time::getHighResolutionTicks();

    return Time::highResolutionTicksToSeconds (t1 - t0) * 1.0e6;
}

SampleCheck::Tally TestRunner::render (int64 total, const Script& script, int blockSize, const BlockFn& onBlock)
{
    SampleCheck::Tally tally;
    MidiBuffer blockMidi;
    size_t next = 0;

    // events must be in time order
    Events sorted = gated (script.events, total);

    for (int64 pos = 0; pos < total;)
    {
        checkStop();

        const int n = (int) jmin ((int64) blockSize, (int64) currentMaxBlock, total - pos);
        blockMidi.clear();
        while (next < sorted.size() && sorted[next].first < pos + n)
        {
            blockMidi.addEvent (sorted[next].second, (int) jmax ((int64) 0, sorted[next].first - pos));
            ++next;
        }

        const double us = processOnce (n, blockMidi, pos, &script.input);
        const float* const* out = buffer.getArrayOfReadPointers();
        tally.scan (out, numOutputs, n, pos);

        if (onBlock)
            onBlock (pos, out, numOutputs, n, us);

        pos += n;
    }

    return tally;
}

TestRunner::Events TestRunner::gated (Events events, int64 total) const
{
    std::stable_sort (events.begin(), events.end(), [] (auto& a, auto& b) { return a.first < b.first; });
    if (gateNote < 0 || total <= 0)
        return events;

    // the held note: on at the first sample (before anything else there),
    // off at the last (after anything else there)
    events.insert (events.begin(), { 0, MidiMessage::noteOn (1, gateNote, (uint8) jlimit (1, 127, settings.velocity)) });
    const auto at = std::upper_bound (events.begin(), events.end(), total - 1, [] (int64 t, auto& e) { return t < e.first; });
    events.insert (at, { total - 1, MidiMessage::noteOff (1, gateNote) });
    return events;
}

TestRunner::InputFn TestRunner::tones (std::vector<double> hz, float peak, int64 on, int64 off) const
{
    const double sr = currentRate;
    const float each = peak / (float) jmax ((size_t) 1, hz.size());
    return [hz, each, on, off, sr] (int64 pos, int) -> float
    {
        if (pos < on || pos >= off) return 0.0f;
        double v = 0;
        for (double f : hz)
            v += std::sin (MathConstants<double>::twoPi * std::fmod (f * (double) (pos - on) / sr, 1.0));
        return (float) (v * each);
    };
}

TestRunner::Script TestRunner::play (std::vector<int> notes, int64 on, int64 off, int velocity) const
{
    Script s;
    if (! isEffect)
    {
        for (int n : notes)
        {
            s.events.push_back ({ on,  MidiMessage::noteOn (1, n, (uint8) velocity) });
            s.events.push_back ({ off, MidiMessage::noteOff (1, n) });
        }
        return s;
    }

    std::vector<double> hz;
    for (int n : notes) hz.push_back (MidiMessage::getMidiNoteInHertz (n));
    s.input = tones (hz, Decibels::decibelsToGain (settings.fxInputDb), on, off);
    return s;
}

void TestRunner::setProgress (double withinPhase, const String& status)
{
    const String text = phase + ": " + status;
    CrashNote::setStage (text.toRawUTF8());
    progress (progressBase + progressSpan * jlimit (0.0, 1.0, withinPhase), text);
}

void TestRunner::noteSighting (const String& where, const SampleCheck::Tally& t)
{
    if (! t.bad())
        return;

    for (auto& s : sightings)
        if (s.where == where)
            return;

    sightings.push_back ({ where, t, currentRate });
    log ("!! " + where + ": " + describeProblem (t, currentRate));
}

//==============================================================================
void TestRunner::run (TestReport& report)
{
    report.settings = settings;
    report.started = Time::getCurrentTime();
    report.machine = MachineInfo::current();
    const auto startTicks = Time::getHighResolutionTicks();

    // if the plug-in takes TestRig down, the next launch says which and where
    CrashNote::setPlugin (plugin.getName().toRawUTF8());
    CrashNote::setStage ("Setting up the buses");

    // Off, as a host that leaves it alone would have it (see the header)
    FtzState ftzOff (false);

    String error;
    const bool ok = setUpBuses (error, report);
    report.isEffect = isEffect;
    if (! ok)
    {
        report.error = error;
        return;
    }

    // Meters and live readouts: the plug-in's to set, not TestRig's
    readOnly = ParamFlags::readOnly (plugin);
    {
        StringArray names;
        for (size_t i = 0; i < readOnly.size(); ++i)
            if (readOnly[i]) names.add (plugin.getParameters()[(int) i]->getName (64).trim());
        if (! names.isEmpty())
            log (String (names.size()) + " read-only parameter" + (names.size() == 1 ? "" : "s") + " (the plug-in sets "
                 + (names.size() == 1 ? "it" : "them") + " as it plays; not part of its state, and left alone): " + names.joinIntoString (", "));
    }

    if (extIn)
        applyProfile (report.extInput);

    captureState (report);

    if (extIn)
    {
        phase = "External input";
        progressBase = 0; progressSpan = 0.02;
        setProgress (0, "is the input heard at all?");
        bool reaches = false;
        try { reaches = checkExtInput (report.extInput); }
        catch (const Stopped&) { report.cancelled = true; }
        if (! reaches)
        {
            if (! report.cancelled)
            {
                report.error = report.extInput.summary;
                log (report.error);
            }
            restoreState();
            flushParameters();
            putBackUserState();
            plugin.releaseResources();
            report.secondsTaken = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - startTicks);
            progress (1.0, report.cancelled ? "Stopped" : "The external input isn't reaching the output");
            return;
        }
        log (report.extInput.summary);
    }

    const bool doResponse = settings.runResponse && isEffect;
    const double weightA = settings.runAliasing ? 0.5 : 0.0;
    const double weightD = settings.runDenormals ? 0.2 : 0.0;
    const double weightN = settings.runNaN ? 0.3 : 0.0;
    const double weightR = doResponse ? 0.1 : 0.0;
    const double weightT = settings.runDistortion ? 0.08 : 0.0;
    const double weightP = settings.runParamNoise ? 1.0 : 0.0;
    const double totalWeight = jmax (0.001, weightA + weightD + weightN + weightR + weightT + weightP);

    const auto startTest = [this]
    {
        restoreState();
        log (phase + ": parameters as the test starts");
        logParameters();
    };

    try
    {
        if (settings.runAliasing)
        {
            phase = "Aliasing";
            progressBase = 0; progressSpan = weightA / totalWeight;
            startTest();
            runAliasing (report.aliasing);
        }

        if (settings.runDenormals)
        {
            phase = "Denormals";
            progressBase = weightA / totalWeight; progressSpan = weightD / totalWeight;
            startTest();
            runDenormals (report.denormals);
        }

        if (settings.runNaN)
        {
            phase = "NaN/Inf";
            progressBase = (weightA + weightD) / totalWeight; progressSpan = weightN / totalWeight;
            startTest();
            runNaN (report.nan);
        }

        if (doResponse)
        {
            phase = "Frequency response";
            progressBase = (weightA + weightD + weightN) / totalWeight; progressSpan = weightR / totalWeight;
            startTest();
            runResponse (report.response);
        }

        if (settings.runDistortion)
        {
            phase = "Distortion";
            progressBase = (weightA + weightD + weightN + weightR) / totalWeight; progressSpan = weightT / totalWeight;
            startTest();
            runDistortion (report.distortion);
        }

        if (settings.runParamNoise)
        {
            phase = "Parameter noise";
            progressBase = (weightA + weightD + weightN + weightR + weightT) / totalWeight; progressSpan = weightP / totalWeight;
            startTest();
            runParamNoise (report.paramNoise);
        }
    }
    catch (const Stopped&)
    {
        report.cancelled = true;
        log ("Stopped.");
    }

    // the user's settings back, all the way to the processor
    CrashNote::setStage ("Putting the user's settings back");
    restoreState();
    flushParameters();
    putBackUserState();
    plugin.releaseResources();

    report.secondsTaken = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - startTicks);
    CrashNote::clear();
    progress (1.0, report.cancelled ? "Stopped" : "Done");
}

//==============================================================================
//  Aliasing: the instrument's own oscillators, note by note up the keyboard
//==============================================================================
void TestRunner::runAliasing (AliasResult& result)
{
    const int frames = 3;
    std::vector<int> notes;
    for (int n = settings.lowNote; n <= settings.highNote; n += jmax (1, settings.noteStep))
        notes.push_back (n);

    const auto numRates = settings.sampleRates.size();
    int done = 0;
    const int totalSteps = (int) (notes.size() * numRates);

    for (double sr : settings.sampleRates)
    {
        AliasRate rate;
        rate.sampleRate = sr;
        const int order = HarmonicAnalysis::fftOrderFor (sr);
        rate.fftSize = 1 << order;

        restoreState();
        prepare (sr, settings.blockSize);
        plugin.reset();
        log ("Aliasing sweep at " + rateName (sr) + ", FFT " + String (rate.fftSize)
             + " (" + String (sr / rate.fftSize, 2) + " Hz bins)");

        // settle anything the plug-in does on start-up
        noteSighting ("Aliasing sweep, start-up silence at " + rateName (sr), render ((int64) (0.2 * sr), Events{}, settings.blockSize));

        // past the attack (and any latency) before capturing
        const int64 preroll = (int64) (0.25 * sr) + jmax (0, plugin.getLatencySamples());
        const int capture = HarmonicAnalysis::samplesNeeded (order, frames);

        for (int note : notes)
        {
            // an effect gets no MIDI here, only a sine at the note's pitch: say so
            setProgress ((double) done / totalSteps,
                         rateName (sr) + ", " + (isEffect ? toneHz (HarmonicAnalysis::noteHz (note)) + " tone (" + noteName (note) + ") at "
                                                             + String (roundToInt (settings.fxInputDb)) + " dBFS"
                                                          : noteName (note)));

            std::vector<std::vector<float>> captured ((size_t) jmin (2, numOutputs));
            for (auto& c : captured) c.reserve ((size_t) capture);

            // an instrument plays the note; an effect is fed a sine at its pitch
            const auto on = play ({ note }, 0, preroll + capture, settings.velocity);
            auto tally = render (preroll + capture, on, settings.blockSize,
                                 [&] (int64 pos, const float* const* out, int, int n, double)
                                 {
                                     for (int i = 0; i < n; ++i)
                                         if (pos + i >= preroll)
                                             for (size_t ch = 0; ch < captured.size(); ++ch)
                                                 captured[ch].push_back (out[ch][i]);
                                 });
            const String what = isEffect ? toneHz (HarmonicAnalysis::noteHz (note)) + " tone (" + noteName (note) + ")" : noteName (note);
            noteSighting ("Aliasing sweep, " + what + " at " + rateName (sr), tally);

            double peak = 0;
            for (auto& c : captured)
                for (float x : c)
                    if (SampleCheck::classify (x) == SampleCheck::Kind::normal)
                        peak = jmax (peak, (double) std::abs (x));

            // Release, and wait (up to 3 s) for the tail to die, so it isn't
            // heard under the next note and taken for aliasing
            Events off { { 0, MidiMessage::noteOff (1, note) } };
            int quietBlocks = 0;
            const int64 maxTail = (int64) (3.0 * sr);
            for (int64 t = 0; t < maxTail && quietBlocks < 4; t += settings.blockSize)
            {
                double blockPeak = 0;
                auto tt = render (settings.blockSize, t == 0 && ! isEffect ? off : Events{}, settings.blockSize,
                                  [&] (int64, const float* const*, int, int, double) {});
                blockPeak = tt.peak;
                noteSighting ("Aliasing sweep, " + (isEffect ? "tail after the " + what : "release of " + what) + " at " + rateName (sr), tt);
                quietBlocks = blockPeak < 1.0e-5 ? quietBlocks + 1 : 0;
            }
            plugin.reset();

            const auto spectrum = HarmonicAnalysis::powerSpectrum (captured, sr, order);
            auto measured = HarmonicAnalysis::analyse (spectrum, note, HarmonicAnalysis::noteHz (note), toDb (peak));
            measured.floorDbc = HarmonicAnalysis::measurementFloorDbc (sr, order, frames);
            rate.notes.push_back (std::move (measured));
            ++done;
        }

        result.rates.push_back (std::move (rate));
    }

    // Verdict: the worst spur anywhere
    float worstDbc = -200.0f;
    const AliasNote* worstNote = nullptr;
    double worstRate = 0;
    int sounding = 0, overWarn = 0, overFail = 0;

    for (auto& r : result.rates)
        for (auto& n : r.notes)
        {
            if (n.silent) continue;
            ++sounding;
            if (n.worstSpurDbc > settings.aliasWarnDbc) ++overWarn;
            if (n.worstSpurDbc > settings.aliasFailDbc) ++overFail;
            if (n.worstSpurDbc > worstDbc)
            {
                worstDbc = n.worstSpurDbc;
                worstNote = &n;
                worstRate = r.sampleRate;
            }
        }

    if (sounding == 0)
    {
        result.verdict = Verdict::warn;
        result.summary = String (isEffect ? "No input tone came out" : "No note made a sound") + " (all quieter than -90 dBFS), so nothing could be measured.";
        return;
    }

    result.verdict = worstDbc > settings.aliasFailDbc ? Verdict::fail
                   : worstDbc > settings.aliasWarnDbc ? Verdict::warn
                                                      : Verdict::pass;

    if (worstNote->belowFloor())
    {
        result.summary = "Every non-harmonic spur is " + worstNote->spurText() + ", at every "
                       + String (isEffect ? "input tone" : "note") + " and sample rate: nothing measurable.";
        log ("Aliasing: " + result.summary);
        return;
    }

    result.summary = "Worst non-harmonic spur " + String (worstDbc, 1) + " dBc at "
                   + String (roundToInt (worstNote->worstSpurHz)) + " Hz, "
                   + (isEffect ? "from a " + hzName (worstNote->expectedF0) + " input tone (" + noteName (worstNote->note) + ")"
                               : "on " + noteName (worstNote->note))
                   + " at " + rateName (worstRate) + ". "
                   + String (overWarn) + " of " + String (sounding) + (isEffect ? " tone tests above " : " note tests above ")
                   + String (roundToInt (settings.aliasWarnDbc)) + " dBc, " + String (overFail) + " above "
                   + String (roundToInt (settings.aliasFailDbc)) + " dBc.";
    log ("Aliasing: " + result.summary);
}

//==============================================================================
//  Denormals: a note, its release, and a long silent tail
//==============================================================================
void TestRunner::denormalPass (DenormalRun& run, bool flushToZero, std::vector<float>* keep,
                               const std::vector<float>* compareWith, int64& firstDifference,
                               const Script& events, int64 total, int blockSize)
{
    run = {};
    run.hostFlushesToZero = flushToZero;
    firstDifference = -1;

    restoreState();
    prepare (currentRate, blockSize);
    plugin.reset();

    FtzState ftz (flushToZero);

    const int channels = jmin (2, numOutputs);
    if (keep != nullptr)
    {
        keep->clear();
        keep->reserve ((size_t) (total * channels));
    }

    auto tally = render (total, events, blockSize, [&] (int64 pos, const float* const* out, int, int n, double us)
    {
        run.blockMicros.push_back ((float) us);

        SampleCheck::Tally block;
        block.scan (out, channels, n);
        run.blockPeak.push_back ((float) block.peak);
        run.blockSubnormals.push_back ((int) block.subnormals);

        for (int i = 0; i < n; ++i)
            for (int ch = 0; ch < channels; ++ch)
            {
                const float x = out[ch][i];
                if (keep != nullptr)
                    keep->push_back (x);

                if (compareWith != nullptr && firstDifference < 0)
                {
                    const auto idx = (size_t) ((pos + i) * channels + ch);
                    if (idx < compareWith->size()
                        && std::memcmp (&x, &(*compareWith)[idx], sizeof (float)) != 0)
                        firstDifference = pos + i;
                }
            }
    });

    noteSighting (String ("Denormal test, host FTZ ") + (flushToZero ? "on" : "off"), tally);
}

void TestRunner::runDenormals (DenormalResult& r)
{
    const double sr = settings.sampleRates.empty() ? 44100.0 : settings.sampleRates.front();
    const int bs = settings.blockSize;

    r.sampleRate = sr;
    r.blockSize = bs;
    r.noteOnSeconds = 1.0;
    r.noteOffSeconds = 2.0;
   #if JUCE_ARM && JUCE_MAC
    r.appleSilicon = true;
   #endif
    r.cpu = SystemStats::getCpuModel().trim();
    if (r.cpu.isEmpty())
        r.cpu = SystemStats::getCpuVendor().trim();

    const int64 total = (int64) ((r.noteOffSeconds + settings.denormalTailSeconds) * sr);

    restoreState();
    prepare (sr, bs);

    // a chord (instrument) or the same pitches as sines (effect), then silence
    const auto events = play ({ 48, 55, 60, 64 }, (int64) (r.noteOnSeconds * sr), (int64) (r.noteOffSeconds * sr), settings.velocity);

    log ("Denormal test at " + rateName (sr) + ", " + String (bs) + "-sample blocks, "
         + String (roundToInt (settings.denormalTailSeconds)) + " s tail");

    // Warm-up, so the first timed run isn't paying for cold caches
    setProgress (0.0, "warming up");
    {
        render ((int64) (0.6 * sr), play ({ 60 }, 0, (int64) (0.3 * sr), settings.velocity), bs);
    }

    std::vector<float> reference;
    int64 diffRepeat = -1, diffFlushed = -1, unused = -1;

    setProgress (0.05, "host FTZ off");
    denormalPass (r.plain, false, &reference, nullptr, unused, events, total, bs);
    setProgress (0.4, "host FTZ off again (determinism check)");
    denormalPass (r.repeat, false, nullptr, &reference, diffRepeat, events, total, bs);
    setProgress (0.7, "host FTZ on");
    denormalPass (r.flushed, true, nullptr, &reference, diffFlushed, events, total, bs);
    setProgress (1.0, "analysing");

    // ---- numbers
    const auto blockAt = [&] (double seconds) { return (size_t) jmax (0.0, seconds * sr / bs); };
    const auto slice = [] (const std::vector<float>& v, size_t a, size_t b)
    {
        b = jmin (b, v.size());
        return a < b ? std::vector<float> (v.begin() + (std::ptrdiff_t) a, v.begin() + (std::ptrdiff_t) b) : std::vector<float>{};
    };

    const size_t nBlocks = r.plain.blockMicros.size();
    const size_t tailFrom = blockAt (r.noteOffSeconds + settings.denormalTailSeconds * 0.75);

    r.silentMicros  = median (slice (r.plain.blockMicros, blockAt (0.1), blockAt (r.noteOnSeconds)));
    r.tailMicros    = median (slice (r.plain.blockMicros, tailFrom, nBlocks));
    r.tailMicrosFTZ = median (slice (r.flushed.blockMicros, tailFrom, nBlocks));

    for (int s : r.plain.blockSubnormals)
        r.subnormalOutputSamples += s;

    r.finalPeak = r.plain.blockPeak.empty() ? 0.0f : r.plain.blockPeak.back();

    size_t lastNonZero = 0;
    bool anyNonZero = false;
    for (size_t i = 0; i < r.plain.blockPeak.size(); ++i)
        if (r.plain.blockPeak[i] > 0) { lastNonZero = i; anyNonZero = true; }

    if (! anyNonZero)                        r.silentAfterSeconds = 0;
    else if (lastNonZero + 1 < nBlocks)      r.silentAfterSeconds = (double) (lastNonZero + 1) * bs / sr;
    else                                     r.silentAfterSeconds = -1;

    r.deterministic = diffRepeat < 0;
    r.ftzDivergesAtSeconds = diffFlushed >= 0 ? (double) diffFlushed / sr : -1.0;

    // ---- verdict
    Verdict v = Verdict::pass;
    auto& f = r.findings;
    const double tailAfter = r.noteOffSeconds + settings.denormalTailSeconds;
    const float ratioFTZ = r.tailMicrosFTZ > 0 ? r.tailMicros / r.tailMicrosFTZ : 1.0f;
    const float ratioSilent = r.silentMicros > 0 ? r.tailMicros / r.silentMicros : 1.0f;
    const String stopped (isEffect ? "the input stops" : "the note-off"),
                 sounding (isEffect ? "the input plays" : "the note sounds"),
                 started (isEffect ? "any input" : "the first note");

    if (! r.deterministic)
    {
        f.add ("[info] Two identical runs gave different output (random noise, or something time-based), "
               "so the FTZ on/off comparison can't be used; judging by CPU time and output values only.");
    }
    else if (r.ftzDivergesAtSeconds >= 0)
    {
        const bool inTail = r.ftzDivergesAtSeconds >= r.noteOffSeconds;
        f.add (String ("[warn] Output changes when the host flushes denormals to zero, from ")
               + String (r.ftzDivergesAtSeconds, 3) + " s (" + (inTail ? "after " + stopped : "while " + sounding)
               + "). The plug-in computes with denormals and has no flush-to-zero guard of its own "
                 "(juce::ScopedNoDenormals or an FTZ/DAZ guard around process()).");
        v = worst (v, Verdict::warn);
    }
    else
    {
        f.add ("[pass] Output is bit-identical with the host's flush-to-zero on and off: the plug-in either "
               "guards itself or never meets a denormal.");
    }

    const bool outputClean = r.deterministic && r.ftzDivergesAtSeconds < 0
                             && r.silentAfterSeconds >= 0 && r.subnormalOutputSamples == 0;
    const auto tailCost = DenormalRules::classifyTailCost (ratioFTZ, r.tailMicros - r.tailMicrosFTZ, outputClean);

    if (tailCost == DenormalRules::TailCost::denormal)
    {
        f.add ("[fail] In the silent tail each block costs " + String (ratioFTZ, 1) + "x what it does with FTZ on ("
               + String (r.tailMicros, 1) + " vs " + String (r.tailMicrosFTZ, 1) + " us): denormal arithmetic.");
        v = Verdict::fail;
    }
    else if (tailCost == DenormalRules::TailCost::timingOnly)
    {
        f.add ("[info] Silent-tail CPU with FTZ off vs on: " + String (r.tailMicros, 1) + " vs "
               + String (r.tailMicrosFTZ, 1) + " us per block (" + String (ratioFTZ, 2) + "x), but the output is "
               "bit-identical either way and reaches exact zero, so no denormal reaches it: timing noise on this "
               "machine, not counted against the plug-in.");
    }
    else
    {
        f.add ("[pass] Silent-tail CPU with FTZ off vs on: " + String (r.tailMicros, 1) + " vs "
               + String (r.tailMicrosFTZ, 1) + " us per block (" + String (ratioFTZ, 2) + "x).");
    }

    if (ratioSilent > 2.0f && r.tailMicros - r.silentMicros > 2.0f)
    {
        f.add ("[warn] After " + stopped + ", blocks cost " + String (ratioSilent, 1) + "x what they did before " + started + " ("
               + String (r.tailMicros, 1) + " vs " + String (r.silentMicros, 1) + " us). Fine for a reverb or delay "
               "still running; otherwise something never goes idle.");
        v = worst (v, Verdict::warn);
    }

    if (r.subnormalOutputSamples > 0)
    {
        f.add ("[warn] " + String (r.subnormalOutputSamples) + " denormal samples in the output: they're passed on to "
               "whatever comes next in the chain.");
        v = worst (v, Verdict::warn);
    }

    if (r.silentAfterSeconds >= 0)
        f.add ("[pass] Output reaches exact zero " + String (r.silentAfterSeconds - r.noteOffSeconds, 2) + " s after " + stopped + " and stays there.");
    else
    {
        const String after = String (roundToInt (tailAfter - r.noteOffSeconds)) + " s after " + stopped;
        switch (DenormalRules::classifyTail (r.finalPeak))
        {
            case DenormalRules::Tail::denormal:
                f.add ("[warn] Output never settles: " + after + " it is still " + dbString (r.finalPeak)
                       + ", inside the denormal range (below " + dbString (std::numeric_limits<float>::min())
                       + "). A tiny value that never dies away is the classic denormal trap.");
                v = worst (v, Verdict::warn);
                break;

            case DenormalRules::Tail::audible:
                f.add ("[warn] Still sounding " + after + " (" + dbString (r.finalPeak) + ", above "
                       + String (roundToInt (DenormalRules::audibleDbfs)) + " dBFS): a long release or tail? "
                         "Lengthen the tail to see it end; otherwise something never decays.");
                v = worst (v, Verdict::warn);
                break;

            case DenormalRules::Tail::normalFloat:
                f.add ("[info] The tail decays to " + dbString (r.finalPeak) + " (" + after + ") without reaching exact zero. "
                       "That is a normal float, far below audibility and not a denormal (they start below "
                       + dbString (std::numeric_limits<float>::min()) + ").");
                break;

            case DenormalRules::Tail::silent:
                break;
        }
    }

    // what the CPU figures mean depends on the processor they were measured on
    const String on = r.cpu.isNotEmpty() ? " (" + r.cpu + ")" : String();
    if (r.appleSilicon)
        f.add ("[info] Measured on Apple Silicon" + on + ", where denormal arithmetic costs little in hardware: the CPU figures "
               "understate the cost on Intel Macs and Windows PCs. The FTZ on/off output comparison is unaffected.");
   #if JUCE_INTEL
    else
        f.add ("[info] Measured on an x86-64 processor" + on + ", where denormal arithmetic is slow in hardware: the CPU figures "
               "show the cost on this machine, and differ from one processor to another. The FTZ on/off output comparison is unaffected.");
   #elif JUCE_ARM
    else
        f.add ("[info] Measured on an ARM processor" + on + ": the CPU figures show the cost on this machine and "
               "understate it on x86-64 PCs and Intel Macs. The FTZ on/off output comparison is unaffected.");
   #endif

    r.verdict = v;
    r.summary = r.findings.isEmpty() ? String() : r.findings[0].fromFirstOccurrenceOf ("] ", false, false);
    for (auto& line : f)
        if (line.startsWith ("[fail]") || (v == Verdict::warn && line.startsWith ("[warn]")))
        {
            r.summary = line.fromFirstOccurrenceOf ("] ", false, false);
            break;
        }

    log ("Denormals: " + verdictName (v));
    for (auto& line : f)
        log ("  " + line);
}

//==============================================================================
//  NaN / Inf: every sample of every case, and the edge cases hosts produce
//==============================================================================
void TestRunner::runNaN (NaNResult& result)
{
    const double baseRate = settings.sampleRates.empty() ? 44100.0 : settings.sampleRates.front();
    const int bs = settings.blockSize;

    struct CaseSpec
    {
        String group, name;
        std::function<SampleCheck::Tally()> body;
        int param = -1, extreme = -1;
    };
    std::vector<CaseSpec> specs;

    // The usual: a chord (or, into an effect, its pitches as sines), held then released
    const auto chordScript = [this] (double sr, int block, double hold = 0.4, double total = 0.7)
    {
        return render ((int64) (total * sr), play ({ 48, 60, 64, 67 }, 0, (int64) (hold * sr), settings.velocity), block);
    };

    // Middle C held for a long time: the first half of a "something happens mid-note" case...
    const auto noteOn = [this] { return play ({ 60 }, 0, (int64) (3600.0 * currentRate), settings.velocity); };
    // ...and the second half: let go of it (an effect hears it 0.1 s more, at the current rate)
    const auto release = [this]
    {
        return isEffect ? play ({ 60 }, 0, (int64) (0.1 * currentRate), settings.velocity)
                        : Script { { { 0, MidiMessage::noteOff (1, 60) } }, {} };
    };
    const auto merge = [] (SampleCheck::Tally a, const SampleCheck::Tally& b)
    {
        if (a.firstBadSample < 0 && b.firstBadSample >= 0) { a.firstBadSample = b.firstBadSample; a.firstBadChannel = b.firstBadChannel; }
        a.nans += b.nans; a.infs += b.infs; a.subnormals += b.subnormals; a.samples += b.samples;
        a.peak = jmax (a.peak, b.peak);
        return a;
    };

    const auto standard = [this, baseRate, bs] { restoreState(); prepare (baseRate, bs); plugin.reset(); };

    // ---- sample rates
    for (double sr : { 22050.0, 32000.0, 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
        specs.push_back ({ "Sample rate", rateName (sr), [=] { restoreState(); prepare (sr, bs); plugin.reset(); return chordScript (sr, bs); } });

    specs.push_back ({ "Sample rate", isEffect ? "Change while a tone plays" : "Change while a note sounds", [=]
    {
        standard();
        auto t = render ((int64) (0.2 * baseRate), noteOn(), bs);
        prepare (96000.0, bs);   // a host switching rate: release, prepare, carry on
        return merge (t, render ((int64) (0.2 * 96000.0), release(), bs));
    } });

    // ---- block sizes
    for (int b : { 1, 2, 3, 16, 64, 333, 2048, 8192 })
        specs.push_back ({ "Block size", String (b) + " samples", [=] { restoreState(); prepare (baseRate, b); plugin.reset(); return chordScript (baseRate, b); } });

    specs.push_back ({ "Block size", "Random sizes, 1 to 1024", [=]
    {
        restoreState(); prepare (baseRate, 1024); plugin.reset();
        std::mt19937 rng (1234);
        SampleCheck::Tally all;
        MidiBuffer m;
        const auto script = play ({ 48, 60, 64 }, 0, (int64) (0.4 * baseRate), settings.velocity);
        const auto events = gated (script.events, (int64) (0.7 * baseRate));
        int64 pos = 0;
        while (pos < (int64) (0.7 * baseRate))
        {
            checkStop();
            const int n = 1 + (int) (rng() % 1024);
            m.clear();
            for (auto& [t, msg] : events)
                if (t >= pos && t < pos + n)
                    m.addEvent (msg, (int) (t - pos));
            processOnce (n, m, pos, &script.input);
            all.scan (buffer.getArrayOfReadPointers(), numOutputs, n, pos);
            pos += n;
        }
        return all;
    } });

    specs.push_back ({ "Block size", "Smaller than prepared (64 of 4096)", [=]
    {
        restoreState(); prepare (baseRate, 4096); plugin.reset();
        return chordScript (baseRate, 64);
    } });

    specs.push_back ({ "Block size", isEffect ? "A zero-length block mid-tone" : "A zero-length block mid-note", [=]
    {
        standard();
        auto t = render ((int64) (0.2 * baseRate), noteOn(), bs);
        processOnce (0, {});
        return merge (t, render ((int64) (0.3 * baseRate), release(), bs));
    } });

    // ---- MIDI
    // (an effect only gets these if it takes MIDI at all)
    const auto midiCase = [&] (const String& name, std::function<Events (double)> make, double seconds = 0.7)
    {
        // (and not an instrument tested through its input: its MIDI is
        // the Instruments tab's business, and the held note would be in the way)
        if (isEffect && (extIn || ! plugin.acceptsMidi()))
            return;
        specs.push_back ({ "MIDI", name, [=] { standard(); return render ((int64) (seconds * baseRate), make (baseRate), bs); } });
    };

    const int vel = settings.velocity;
    midiCase ("Lowest note (0)", [vel] (double sr) { Events e; addChord (e, 0, (int64) (0.4 * sr), { 0 }, vel); return e; });
    midiCase ("Highest note (127)", [vel] (double sr) { Events e; addChord (e, 0, (int64) (0.4 * sr), { 127 }, vel); return e; });
    midiCase ("Velocity 1", [] (double sr) { Events e; addChord (e, 0, (int64) (0.4 * sr), { 60, 64 }, 1); return e; });
    midiCase ("Velocity 127", [] (double sr) { Events e; addChord (e, 0, (int64) (0.4 * sr), { 60, 64 }, 127); return e; });
    midiCase ("All 128 notes at once", [vel] (double sr)
    {
        Events e;
        for (int n = 0; n < 128; ++n) { e.push_back ({ 0, MidiMessage::noteOn (1, n, (uint8) vel) }); e.push_back ({ (int64) (0.4 * sr), MidiMessage::noteOff (1, n) }); }
        return e;
    }, 1.0);
    midiCase ("200 retriggers of one note in one block", [vel] (double sr)
    {
        Events e;
        for (int i = 0; i < 200; ++i) { e.push_back ({ i * 2, MidiMessage::noteOn (1, 60, (uint8) vel) }); e.push_back ({ i * 2 + 1, MidiMessage::noteOff (1, 60) }); }
        e.push_back ({ 400, MidiMessage::noteOn (1, 60, (uint8) vel) });
        e.push_back ({ (int64) (0.4 * sr), MidiMessage::noteOff (1, 60) });
        return e;
    });
    midiCase ("Note-off with no note-on", [] (double) { return Events { { 0, MidiMessage::noteOff (1, 60) }, { 10, MidiMessage::noteOff (1, 127) } }; });
    midiCase ("Pitch bend full down, then full up", [vel] (double sr)
    {
        Events e;
        addChord (e, 0, (int64) (0.5 * sr), { 60 }, vel);
        e.push_back ({ 1, MidiMessage::pitchWheel (1, 0) });
        e.push_back ({ (int64) (0.25 * sr), MidiMessage::pitchWheel (1, 16383) });
        e.push_back ({ (int64) (0.6 * sr), MidiMessage::pitchWheel (1, 8192) });
        return e;
    });
    midiCase ("Mod wheel and aftertouch at maximum", [vel] (double sr)
    {
        Events e;
        addChord (e, 0, (int64) (0.4 * sr), { 60 }, vel);
        e.push_back ({ 1, MidiMessage::controllerEvent (1, 1, 127) });
        e.push_back ({ 2, MidiMessage::channelPressureChange (1, 127) });
        e.push_back ({ 3, MidiMessage::aftertouchChange (1, 60, 127) });
        return e;
    });
    midiCase ("Sustain pedal held over the note-offs", [vel] (double sr)
    {
        Events e;
        e.push_back ({ 0, MidiMessage::controllerEvent (1, 64, 127) });
        addChord (e, 1, (int64) (0.2 * sr), { 60, 64, 67 }, vel);
        e.push_back ({ (int64) (0.5 * sr), MidiMessage::controllerEvent (1, 64, 0) });
        return e;
    }, 0.9);
    midiCase ("All Notes Off / All Sound Off mid-note", [vel] (double sr)
    {
        Events e;
        e.push_back ({ 0, MidiMessage::noteOn (1, 60, (uint8) vel) });
        e.push_back ({ (int64) (0.2 * sr), MidiMessage::allNotesOff (1) });
        e.push_back ({ (int64) (0.3 * sr), MidiMessage::noteOn (1, 64, (uint8) vel) });
        e.push_back ({ (int64) (0.4 * sr), MidiMessage::allSoundOff (1) });
        return e;
    });
    midiCase ("A note on every MIDI channel", [vel] (double sr)
    {
        Events e;
        for (int ch = 1; ch <= 16; ++ch) { e.push_back ({ 0, MidiMessage::noteOn (ch, 47 + ch, (uint8) vel) }); e.push_back ({ (int64) (0.4 * sr), MidiMessage::noteOff (ch, 47 + ch) }); }
        return e;
    });

    // ---- input signals (effects): what a host's audio can throw at it
    if (isEffect)
    {
        const auto inputCase = [&] (const String& name, double seconds, std::function<InputFn (double sr)> make)
        {
            specs.push_back ({ "Input signal", name, [=]
            {
                standard();
                return render ((int64) (seconds * baseRate), Script { {}, make (baseRate) }, bs);
            } });
        };
        const auto sine = [] (double hz, float amp, double sr, double seconds = 1.0e9)
        {
            return InputFn ([=] (int64 p, int) { return p < (int64) (seconds * sr) ? amp * (float) std::sin (MathConstants<double>::twoPi * std::fmod (hz * (double) p / sr, 1.0)) : 0.0f; });
        };
        const float level = Decibels::decibelsToGain (settings.fxInputDb);

        inputCase ("Full-scale sine, 1 kHz (0 dBFS)", 1.0, [=] (double sr) { return sine (1000.0, 1.0f, sr); });
        inputCase ("Hot input: +12 dBFS sine, 100 Hz", 1.0, [=] (double sr) { return sine (100.0, 4.0f, sr); });
        inputCase ("Full-scale square, 100 Hz", 1.0, [] (double sr)
        {
            return InputFn ([sr] (int64 p, int) { return std::fmod (100.0 * (double) p / sr, 1.0) < 0.5 ? 1.0f : -1.0f; });
        });
        inputCase ("Tone at 0.45 x the sample rate", 1.0, [=] (double sr) { return sine (0.45 * sr, level, sr); });
        inputCase ("Nyquist: +1, -1, +1...", 1.0, [] (double) { return InputFn ([] (int64 p, int) { return (p & 1) ? -1.0f : 1.0f; }); });
        inputCase ("Sweep 20 Hz to Nyquist in 2 s", 2.5, [=] (double sr)
        {
            return InputFn ([=] (int64 p, int)
            {
                const double t = (double) p / sr, T = 2.0, f0 = 20.0, f1 = sr / 2;
                if (t >= T) return 0.0f;
                const double k = std::log (f1 / f0) / T;
                return level * (float) std::sin (MathConstants<double>::twoPi * f0 * (std::exp (k * t) - 1.0) / k);
            });
        });
        inputCase ("DC step: 1.0 for 0.5 s, then 0", 1.5, [] (double sr) { return InputFn ([sr] (int64 p, int) { return p < (int64) (0.5 * sr) ? 1.0f : 0.0f; }); });
        inputCase ("One full-scale impulse, then silence", 2.0, [] (double) { return InputFn ([] (int64 p, int) { return p == 0 ? 1.0f : 0.0f; }); });
        inputCase ("White noise at 0 dBFS", 1.0, [] (double)
        {
            return InputFn ([] (int64 p, int ch)
            {
                auto x = (uint32) (p * 2654435761u + (uint32) ch * 40503u);
                x ^= x >> 13; x *= 0x5bd1e995u; x ^= x >> 15;
                return (float) x / 4294967295.0f * 2.0f - 1.0f;
            });
        });
        inputCase ("Denormal input: +-1e-40, 2 s", 2.0, [] (double) { return InputFn ([] (int64 p, int) { return (p & 1) ? -1.0e-40f : 1.0e-40f; }); });
        inputCase ("A sine stopped dead, then 3 s of silence", 3.5, [=] (double sr) { return sine (440.0, level, sr, 0.5); });
    }

    // ---- state
    specs.push_back ({ "State", "10 s of silence from cold", [=] { standard(); return render ((int64) (10.0 * baseRate), Events{}, bs); } });
    specs.push_back ({ "State", isEffect ? "A chord of sines held for 10 s" : "One chord held for 10 s",
                       [=] { standard(); return chordScript (baseRate, bs, 10.0, 11.0); } });
    specs.push_back ({ "State", isEffect ? "reset() while a tone plays" : "reset() while a note sounds", [=]
    {
        standard();
        auto t = render ((int64) (0.2 * baseRate), noteOn(), bs);
        plugin.reset();
        return merge (t, render ((int64) (0.3 * baseRate), release(), bs));
    } });
    specs.push_back ({ "State", "prepareToPlay twice without release", [=]
    {
        restoreState(); prepare (baseRate, bs);
        plugin.prepareToPlay (baseRate, bs);
        return chordScript (baseRate, bs);
    } });

    // ---- parameters at their extremes
    auto& params = plugin.getParameters();
    std::vector<int> tested;
    for (int i = 0; i < params.size() && (int) tested.size() < settings.maxParameters; ++i)
    {
        const auto name = params[i]->getName (64);
        // JUCE-emulated CC parameters (thousands of them), Bypass, which
        // would silence the very output being checked, and read-only meters
        // and readouts, which no host can set
        if (name.startsWith ("MIDI CC ") || name.isEmpty() || params[i] == plugin.getBypassParameter()
            || name.equalsIgnoreCase ("Bypass") || isReadOnly (i))
            continue;
        tested.push_back (i);
        result.parameterNames.add (name);
    }

    if ((int) params.size() > (int) tested.size())
        log ("Parameters: testing " + String ((int) tested.size()) + " of " + String (params.size()));

    const auto shortScript = [this, baseRate, bs]
    {
        return render ((int64) (0.45 * baseRate), play ({ 48, 60, 72 }, 0, (int64) (0.25 * baseRate), settings.velocity), bs);
    };

    for (size_t t = 0; t < tested.size(); ++t)
    {
        const int pi = tested[t];
        for (int extreme : { 0, 1 })
            specs.push_back ({ "Parameters", result.parameterNames[(int) t] + (extreme == 0 ? " at minimum" : " at maximum"),
                               [=, &params]
                               {
                                   standard();
                                   params[pi]->setValue ((float) extreme);
                                   return shortScript();
                               }, (int) t, extreme });
    }

    if (! tested.empty())
    {
        for (int extreme : { 0, 1 })
            specs.push_back ({ "Parameters", extreme == 0 ? "All at minimum" : "All at maximum", [=, &params]
            {
                standard();
                for (int pi : tested) params[pi]->setValue ((float) extreme);
                return shortScript();
            } });

        for (int seed = 1; seed <= 8; ++seed)
            specs.push_back ({ "Parameters", "All random, seed " + String (seed), [=, &params]
            {
                standard();
                std::mt19937 rng ((unsigned) seed);
                std::uniform_real_distribution<float> u (0.0f, 1.0f);
                for (int pi : tested) params[pi]->setValue (u (rng));
                return shortScript();
            } });
    }

    // ---- run them
    log ("NaN/Inf: " + String ((int) specs.size()) + " cases");

    for (size_t i = 0; i < specs.size(); ++i)
    {
        auto& s = specs[i];
        setProgress ((double) i / specs.size(), s.group + ": " + s.name);

        NaNCase c;
        c.group = s.group;
        c.name = s.name;
        c.parameterIndex = s.param;
        c.extreme = s.extreme;

        const auto tally = s.body();
        result.samplesChecked += tally.samples;
        c.peak = (float) tally.peak;

        if (tally.bad())
        {
            c.verdict = Verdict::fail;
            c.detail = describeProblem (tally, currentRate);
            log ("!! " + s.group + " / " + s.name + ": " + c.detail);
        }
        else if (tally.peak > 1000.0)
        {
            c.verdict = Verdict::warn;
            c.detail = "Finite, but peaks at " + dbString (tally.peak) + ": something blows up";
        }
        else
        {
            c.verdict = Verdict::pass;
            c.detail = "Peak " + dbString (tally.peak);
        }

        result.cases.push_back (c);
    }

    // NaN/Inf seen during the other two tests count too
    for (auto& s : sightings)
    {
        NaNCase c;
        c.group = "During the other tests";
        c.name = s.where;
        c.verdict = Verdict::fail;
        c.detail = describeProblem (s.tally, s.rate);
        result.cases.push_back (c);
    }

    // restore the parameters we moved
    restoreState();

    int fails = 0, warns = 0;
    for (auto& c : result.cases)
    {
        if (c.verdict == Verdict::fail) ++fails;
        if (c.verdict == Verdict::warn) ++warns;
    }

    result.verdict = fails > 0 ? Verdict::fail : warns > 0 ? Verdict::warn : Verdict::pass;

    if (fails > 0)
    {
        const NaNCase* first = nullptr;
        for (auto& c : result.cases) if (c.verdict == Verdict::fail) { first = &c; break; }
        result.summary = String (fails) + " of " + String ((int) result.cases.size()) + " cases produced NaN or Inf. First: "
                       + first->group + " / " + first->name + " (" + first->detail + ").";
    }
    else
    {
        result.summary = "No NaN or Inf in " + String ((double) result.samplesChecked / 1.0e6, 1) + " million samples over "
                       + String ((int) result.cases.size()) + " cases"
                       + (warns > 0 ? ", but " + String (warns) + " case(s) blew up past +60 dBFS." : ".");
    }

    log ("NaN/Inf: " + result.summary);
}

//==============================================================================
//  Frequency response (effects): a log sine sweep in, magnitude and phase out
//==============================================================================
void TestRunner::runResponse (ResponseResult& result)
{
    const float gain = Decibels::decibelsToGain (settings.fxInputDb);
    Verdict verdict = Verdict::pass;
    int done = 0;

    for (double sr : settings.sampleRates)
    {
        setProgress ((double) done++ / (double) settings.sampleRates.size(),
                     rateName (sr) + ", log sweep 10 Hz to " + toneHz (0.49 * sr) + " at " + String (roundToInt (settings.fxInputDb)) + " dBFS");

        restoreState();
        prepare (sr, settings.blockSize);
        plugin.reset();
        noteSighting ("Frequency response, start-up silence at " + rateName (sr), render ((int64) (0.2 * sr), Events{}, settings.blockSize));

        ResponseRate rate;
        rate.sampleRate = sr;
        rate.reportedLatency = jmax (0, plugin.getLatencySamples());
        rate.hz = FreqResponse::frequencies (FreqResponse::lowestHz(), FreqResponse::highestHz (sr));

        // 0.1 s silence, the sweep, then 2 s (plus the latency) for the tail
        const auto sweep = FreqResponse::makeSweep (sr, settings.sweepSeconds, gain);
        const auto pre = (size_t) (0.1 * sr);
        const size_t total = pre + sweep.size() + (size_t) (2.0 * sr) + (size_t) rate.reportedLatency;
        std::vector<float> x (total, 0.0f);
        std::copy (sweep.begin(), sweep.end(), x.begin() + (std::ptrdiff_t) pre);

        log ("Frequency response at " + rateName (sr) + ": " + String (settings.sweepSeconds, 1) + " s log sweep, 10 Hz to "
             + hzName (0.49 * sr) + ", " + String (roundToInt (settings.fxInputDb)) + " dBFS; reported latency "
             + String (rate.reportedLatency) + " samples");

        std::vector<std::vector<float>> y ((size_t) jmin (2, numOutputs));
        for (auto& c : y) c.reserve (total);

        Script script;
        script.input = [&x] (int64 pos, int) { return pos >= 0 && (size_t) pos < x.size() ? x[(size_t) pos] : 0.0f; };
        const auto tally = render ((int64) total, script, settings.blockSize,
                                   [&] (int64, const float* const* out, int, int n, double)
                                   {
                                       for (size_t ch = 0; ch < y.size(); ++ch)
                                           y[ch].insert (y[ch].end(), out[ch], out[ch] + n);
                                   });
        noteSighting ("Frequency response sweep at " + rateName (sr), tally);
        plugin.reset();

        if (tally.bad())
        {
            result.findings.add ("[fail] " + rateName (sr) + ": the sweep came out with " + describeProblem (tally, sr) + ".");
            verdict = Verdict::fail;
            continue;
        }

        rate.outputPeakDbfs = toDb (tally.peak);
        if (tally.peak < 1.0e-6)
        {
            rate.silent = true;
            result.findings.add ("[warn] " + rateName (sr) + ": no output from the sweep (peak " + dbString (tally.peak) + ").");
            verdict = worst (verdict, Verdict::warn);
            result.rates.push_back (std::move (rate));
            continue;
        }

        for (auto& ch : y)
        {
            auto m = FreqResponse::measure (x, ch, sr, rate.reportedLatency, rate.hz);
            rate.h.push_back (std::move (m.h));
            rate.peakOffset.push_back (m.peakOffset);
            rate.peakDb.push_back (m.peakDb);
        }

        result.rates.push_back (std::move (rate));
    }

    // ---- what it means, from the first rate that has a response
    const ResponseRate* r = nullptr;
    for (auto& rr : result.rates) if (! rr.silent && ! rr.h.empty()) { r = &rr; break; }

    if (r != nullptr)
    {
        const auto& hz = r->hz;
        const auto& h0 = r->h[0];
        const int i20k = FreqResponse::indexOf (hz, 20000.0);
        const auto dbAt = [&] (int i) { return FreqResponse::db (h0[(size_t) i]); };
        const auto dbText = [] (float v) { return String (std::abs (v) < 0.05f ? 0.0f : v, 1) + " dB"; };

        float lo = 1000, hi = -1000, maxPhase = 0;
        int top = 0;
        for (int i = 0; i <= i20k; ++i)
        {
            const float d = dbAt (i);
            lo = jmin (lo, d);
            if (d > hi) { hi = d; top = i; }
            maxPhase = jmax (maxPhase, std::abs (FreqResponse::degrees (h0[(size_t) i])));
        }

        // -3 dB points either side of the loudest point
        int down = top, up = top;
        while (down > 0 && dbAt (down - 1) > hi - 3.0f) --down;
        while (up < (int) hz.size() - 1 && dbAt (up + 1) > hi - 3.0f) ++up;
        StringArray edges;
        if (down > 0) edges.add ("a low cut at " + hzName (hz[(size_t) down]));
        if (up < (int) hz.size() - 1) edges.add ("a high cut at " + hzName (hz[(size_t) up]));

        const String at1k = dbText (dbAt (FreqResponse::indexOf (hz, 1000.0))) + " at 1 kHz";
        if (hi - lo < 1.0f)
            result.summary = "Flat within " + String (hi - lo, 1) + " dB from 20 Hz to 20 kHz (" + at1k + ").";
        else
            result.summary = dbText (lo) + " to " + dbText (hi) + " from 20 Hz to 20 kHz (" + at1k + ")"
                           + (edges.isEmpty() ? String (".") : ", " + edges.joinIntoString (" and ") + " (-3 dB).");

        result.findings.add (rateName (r->sampleRate) + ", left: " + dbText (lo) + " to " + dbText (hi) + " over 20 Hz-20 kHz, " + at1k
                             + (edges.isEmpty() ? String() : "; -3 dB points: " + edges.joinIntoString (", "))
                             + "; phase within +-" + String (roundToInt (maxPhase)) + " degrees.");

        if (r->h.size() > 1)
        {
            float diff = 0;
            for (int i = 0; i <= i20k; ++i)
                diff = jmax (diff, std::abs (FreqResponse::db (r->h[0][(size_t) i]) - FreqResponse::db (r->h[1][(size_t) i])));
            result.findings.add (diff < 0.1f ? String ("Left and right match (within 0.1 dB).")
                                             : "Left and right differ by up to " + String (diff, 1) + " dB.");
        }

        for (auto& rr : result.rates)
        {
            if (rr.peakOffset.empty()) continue;
            const int off = rr.peakOffset[0];
            const String where = rateName (rr.sampleRate) + ": ";
            if (off < -2)
            {
                result.findings.add ("[warn] " + where + "the plug-in reports " + String (rr.reportedLatency) + " samples of latency, but its output peaks "
                                     + String (-off) + " samples earlier. A host's delay compensation would put it ahead of the other tracks.");
                verdict = worst (verdict, Verdict::warn);
            }
            else if (off > 2)
                result.findings.add (where + "the impulse response peaks " + String (off) + " samples (" + String (1000.0 * off / rr.sampleRate, 2)
                                     + " ms) after the reported latency of " + String (rr.reportedLatency)
                                     + ". Filters, delays and reverbs do this; if the effect should have no delay, check its latency reporting.");
            else
                result.findings.add ("[pass] " + where + "the output lines up with the reported latency (" + String (rr.reportedLatency) + " samples).");
        }
    }
    else if (result.summary.isEmpty())
        result.summary = "No response measured.";

    if (verdict == Verdict::fail)
        result.summary = "NaN/Inf in the output while sweeping. " + result.summary;

    result.verdict = verdict;
    log ("Frequency response: " + verdictName (verdict) + ". " + result.summary);
}

//==============================================================================
//  Distortion: one steady tone (or held note), its harmonics re the fundamental
//==============================================================================
void TestRunner::runDistortion (DistortionResult& result)
{
    const int note = jlimit (12, 120, roundToInt (69.0 + 12.0 * std::log2 (jmax (20.0, settings.distortionHz) / 440.0)));
    const float levelDb = jmin (0.0f, settings.distortionDb);
    int done = 0;

    for (double sr : settings.sampleRates)
    {
        const int order = DistortionAnalysis::fftOrderFor (sr);
        const double hz = isEffect ? DistortionAnalysis::coherentToneHz (settings.distortionHz, sr, order)
                                   : HarmonicAnalysis::noteHz (note);
        const String what = isEffect ? String (hz, 2) + " Hz tone at " + String (levelDb, 1) + " dBFS"
                                     : noteName (note) + " (" + String (hz, 1) + " Hz)";

        restoreState();
        prepare (sr, settings.blockSize);
        plugin.reset();
        setProgress ((double) done / (double) settings.sampleRates.size(), rateName (sr) + ", " + what);
        log ("Distortion at " + rateName (sr) + ": " + what + ", FFT " + String (1 << order)
             + " (" + String (sr / (1 << order), 3) + " Hz bins), left channel");

        noteSighting ("Distortion test, start-up silence at " + rateName (sr), render ((int64) (0.2 * sr), Events{}, settings.blockSize));

        // a second to settle (an envelope, a compressor's attack, an adaptive
        // plug-in finding its level), past any latency, then the capture
        const int64 preroll = (int64) (1.0 * sr) + jmax (0, plugin.getLatencySamples());
        const int capture = HarmonicAnalysis::samplesNeeded (order, DistortionAnalysis::frames);
        const int64 total = preroll + capture;

        Script script;
        if (isEffect)
            script.input = tones ({ hz }, Decibels::decibelsToGain (levelDb), 0, total);
        else
            script.events = { { 0, MidiMessage::noteOn (1, note, (uint8) settings.velocity) },
                              { total, MidiMessage::noteOff (1, note) } };

        std::vector<float> left;
        left.reserve ((size_t) capture);
        auto tally = render (total, script, settings.blockSize,
                             [&] (int64 pos, const float* const* out, int, int n, double)
                             {
                                 for (int i = 0; i < n; ++i)
                                     if (pos + i >= preroll)
                                     {
                                         const float x = out[0][i];
                                         left.push_back (SampleCheck::classify (x) == SampleCheck::Kind::normal
                                                         || x == 0.0f ? x : 0.0f);
                                     }
                             });
        noteSighting ("Distortion test, " + what + " at " + rateName (sr), tally);

        render (settings.blockSize, isEffect ? Events{} : Events { { 0, MidiMessage::noteOff (1, note) } }, settings.blockSize);
        plugin.reset();

        auto d = DistortionAnalysis::analyse (HarmonicAnalysis::powerSpectrum ({ left }, sr, order), hz, isEffect);
        d.note = isEffect ? -1 : note;
        d.inputHz = isEffect ? hz : 0.0;
        d.inputDbfs = isEffect ? levelDb : -200.0f;
        result.rates.push_back (std::move (d));
        ++done;
    }

    const DistortionRate* first = nullptr;
    for (auto& r : result.rates) if (! r.silent) { first = &r; break; }

    if (first == nullptr)
    {
        result.verdict = Verdict::warn;
        result.summary = String (isEffect ? "No tone came out" : "The note made no sound") + " (quieter than -90 dBFS), so no distortion could be measured.";
        log ("Distortion: " + result.summary);
        return;
    }

    // Information, not a verdict: a saturator is meant to add harmonics, and
    // an instrument's harmonics are its sound
    result.verdict = Verdict::info;

    const auto ladder = [] (const DistortionRate& r, int upTo)
    {
        StringArray parts;
        for (auto& h : r.harmonics)
            if (h.h <= upTo && ! h.aboveNyquist)
                parts.add ("H" + String (h.h) + " " + (h.atFloor ? "<" : "") + String (h.dbc, 1));
        return parts.joinIntoString (", ");
    };

    result.summary = "THD " + DistortionAnalysis::percentText (first->thdPercent) + " (" + String (first->thdDb, 1) + " dB) "
                   + (isEffect ? "on a " + String (first->inputHz, 2) + " Hz tone at " + String (first->inputDbfs, 1) + " dBFS"
                               : "on " + noteName (first->note) + " (" + String (first->f0, 1) + " Hz)")
                   + " at " + rateName (first->sampleRate) + "; " + ladder (*first, 3) + " dB re fundamental. "
                   + (isEffect ? "Information, not judged: a saturator is meant to add harmonics, a clean processor isn't."
                               : "This is the oscillator's own harmonic content: information, not pass/fail.");

    for (auto& r : result.rates)
    {
        if (r.silent) { result.findings.add (rateName (r.sampleRate) + ": silent"); continue; }
        result.findings.add (rateName (r.sampleRate) + ": " + (isEffect ? String (r.inputHz, 2) + " Hz at " + String (r.inputDbfs, 1) + " dBFS in, "
                                                                         : noteName (r.note) + ", f0 " + String (r.f0, 2) + " Hz, ")
                             + "fundamental " + String (r.fundamentalDbfs, 1) + " dBFS out");
        result.findings.add ("    THD " + DistortionAnalysis::percentText (r.thdPercent)
                             + " (" + String (r.thdDb, 1) + " dB, " + String (r.harmonicsCounted) + " harmonics to Nyquist), H2-H10 "
                             + DistortionAnalysis::percentText (r.thd10Percent) + " (" + String (r.thd10Db, 1) + " dB), THD+N "
                             + DistortionAnalysis::percentText (r.thdnPercent) + " (" + String (r.thdnDb, 1) + " dB)");
        result.findings.add ("    " + ladder (r, 10) + " dB re fundamental;  noise floor " + String (r.noiseFloorDbc, 1) + " dB (median bin)");
        if (r.thdDb > -100.0f)
        {
            const float diff = r.evenDb - r.oddDb;
            result.findings.add ("    even " + String (r.evenDb, 1) + " dB, odd " + String (r.oddDb, 1) + " dB: "
                                 + (diff > 6.0f ? "even-dominant (an asymmetric curve, tube or tape-like)"
                                    : diff < -6.0f ? "odd-dominant (a symmetric curve, clipper or transistor-like)"
                                                   : "even and odd alike"));
        }
    }
    bool anyFloor = false;
    for (auto& r : result.rates) for (auto& h : r.harmonics) anyFloor = anyFloor || h.atFloor;
    if (anyFloor)
        result.findings.add ("A harmonic marked < is within 10 dB of the noise around it: an upper bound, not a reading.");

    log ("Distortion: " + result.summary);
    for (auto& f : result.findings) log ("  " + f);
}

//==============================================================================
//  Parameter noise: a few notes held while each parameter in turn is swept
//  and jumped; clicks and zipper noise are what stands out from the held sound
//==============================================================================
ParamNoise::Signal TestRunner::renderPlan (const std::vector<ParamNoise::Move>& plan, int64 extra,
                                           AudioProcessorParameter* param, const Script& script, SampleCheck::Tally& tally)
{
    const int64 total = ParamNoise::length (plan) + jmax ((int64) 0, extra);
    const int bs = jmin (settings.blockSize, currentMaxBlock);
    ParamNoise::Signal out ((size_t) jmin (numOutputs, 2), std::vector<float> ((size_t) total, 0.0f));

    const Events sorted = gated (script.events, total);
    size_t next = 0, step = 0;
    MidiBuffer blockMidi;
    float lastSet = -1.0f;

    for (int64 pos = 0; pos < total;)
    {
        checkStop();

        while (step + 1 < plan.size() && pos >= plan[step].end) ++step;
        const auto& mv = plan[step];
        const bool inPlan = pos < mv.end;

        // the host's block grid, split where a step starts (a jump inside a
        // block), and finer in a fast sweep
        int64 n = jmin ((int64) (bs - (int) (pos % bs)), total - pos);
        if (inPlan) n = jmin (n, mv.end - pos, (int64) mv.maxBlock (bs));

        if (param != nullptr && inPlan)
            if (const float v = mv.valueAt (pos); lastSet < 0.0f || std::abs (v - lastSet) > 1.0e-7f)
            {
                param->setValue (v);   // reaches the plug-in at the start of this block
                lastSet = v;
            }

        blockMidi.clear();
        while (next < sorted.size() && sorted[next].first < pos + n)
        {
            blockMidi.addEvent (sorted[next].second, (int) jmax ((int64) 0, sorted[next].first - pos));
            ++next;
        }

        processOnce ((int) n, blockMidi, pos, &script.input);
        const float* const* o = buffer.getArrayOfReadPointers();
        tally.scan (o, numOutputs, (int) n, pos);
        for (size_t ch = 0; ch < out.size(); ++ch)
            std::copy (o[ch], o[ch] + n, out[ch].begin() + (std::ptrdiff_t) pos);

        pos += n;
    }
    return out;
}

void TestRunner::runParamNoise (ParamNoiseResult& r)
{
    const double sr = settings.sampleRates.empty() ? 44100.0 : settings.sampleRates.front();
    const int bs = settings.blockSize;
    r.sampleRate = sr;
    r.blockSize = bs;
    r.notes = settings.paramNoiseNotes;
    r.filter = settings.paramNoiseFilter.trim();
    r.warnDb = settings.paramNoiseWarnDb;
    r.failDb = settings.paramNoiseFailDb;

    // ---- which parameters
    StringArray parts;
    for (auto& t : StringArray::fromTokens (r.filter, ",", "\""))
        if (t.trim().isNotEmpty()) parts.add (t.trim());

    auto& params = plugin.getParameters();
    std::vector<int> chosen;
    for (int i = 0; i < params.size(); ++i)
    {
        const auto name = params[i]->getName (256).trim();
        bool wanted = ! isReadOnly (i) && ! isMidiStandIn (name);
        if (wanted && ! parts.isEmpty())
        {
            wanted = false;
            for (auto& part : parts) wanted = wanted || name.containsIgnoreCase (part);
        }
        if (wanted) chosen.push_back (i); else ++r.skipped;
    }
    if ((int) chosen.size() > settings.maxParameters)
    {
        r.skipped += (int) chosen.size() - settings.maxParameters;
        chosen.resize ((size_t) jmax (0, settings.maxParameters));
    }

    if (chosen.empty())
    {
        r.verdict = Verdict::warn;
        r.summary = parts.isEmpty() ? "The plug-in has no parameters to move."
                                    : "No parameter's name contains " + parts.joinIntoString (" or ", 0) + ".";
        log (r.summary);
        return;
    }

    prepare (sr, bs);
    const auto refPlan = ParamNoise::plan (sr, bs, 0.0f, 0, 1);
    // every plan is this long, give or take a block per jump: the extra covers it
    const int64 extra = (int64) (ParamNoise::randomJumps + 4) * bs;
    const int64 noteOff = ParamNoise::length (refPlan) + extra - 1;
    const auto script = play (r.notes, 0, noteOff, settings.velocity);
    r.secondsPerParameter = (double) ParamNoise::length (refPlan) / sr;

    StringArray noteNames;
    for (int n : r.notes) noteNames.add (noteName (n));
    log ("  " + String ((int) chosen.size()) + " parameter" + (chosen.size() == 1 ? "" : "s") + " to move, "
         + String (r.secondsPerParameter, 1) + " s each, at " + rateName (sr) + " in blocks of " + String (bs) + ", "
         + (isEffect ? "tones at " : "holding ") + noteNames.joinIntoString (", ")
         + (r.skipped > 0 ? " (" + String (r.skipped) + " left out: read-only, MIDI stand-ins" + (parts.isEmpty() ? String() : ", not matching the filter") + " or over the limit)" : String()));

    const auto trace = [] (const std::vector<float>& s)
    {
        constexpr int per = ParamNoiseCase::traceHop / ParamNoise::frame;
        std::vector<float> t;
        for (size_t f = 0; f < s.size(); f += per)
        {
            float m = 0;
            for (size_t k = f; k < jmin (s.size(), f + per); ++k) m = jmax (m, s[k]);
            t.push_back (ParamNoise::toDb (m));
        }
        return t;
    };
    const auto peakOf = [] (const ParamNoise::Signal& x)
    {
        float m = 0;
        for (auto& ch : x) for (float v : ch) if (std::isfinite (v)) m = jmax (m, std::abs (v));
        return m;
    };

    // ---- the notes held with nothing moving: the yardstick
    setProgress (0.0, "the notes held, nothing moving");
    restoreState();
    plugin.reset();
    SampleCheck::Tally heldTally;
    const auto held = renderPlan (refPlan, extra, nullptr, script, heldTally);
    noteSighting ("Parameter noise, nothing moving", heldTally);
    r.heldPeakDbfs = toDb (peakOf (held));
    if (r.heldPeakDbfs < -100.0f)
        log ("  The held " + String (isEffect ? "tones come" : "notes come") + " out silent: clicks can still be heard against silence, but check the patch makes a sound.");

    // ---- each parameter in turn
    for (size_t k = 0; k < chosen.size(); ++k)
    {
        const int i = chosen[k];
        auto* p = params[i];
        ParamNoiseCase c;
        c.index = i;
        c.name = p->getName (256).trim();
        c.numSteps = p->getNumSteps();
        c.stepped = (p->isDiscrete() || p->isBoolean()) && c.numSteps >= 2 && c.numSteps <= 64;
        setProgress ((double) (k + 1) / (double) (chosen.size() + 1), c.name);

        const float userValue = i < (int) originalValues.size() ? originalValues[(size_t) i] : p->getValue();
        const auto plan = ParamNoise::plan (sr, bs, userValue, c.stepped ? c.numSteps : 0, 1000u + (uint32) i);

        p->setValue (plan.front().to);
        plugin.reset();
        SampleCheck::Tally tally;
        const auto moved = renderPlan (plan, extra, p, script, tally);
        p->setValue (userValue);

        c.nonFinite = tally.bad();
        c.badSamples = tally.nans + tally.infs;
        c.peakDbfs = toDb (peakOf (moved));

        const auto scores = ParamNoise::scores (moved, held);
        const auto f = ParamNoise::judge (scores, plan, sr);
        c.baselineDb = f.baselineDb;
        c.worstDb = f.worstDb;
        c.excessDb = f.excessDb;
        c.traceDb = trace (scores);
        for (size_t s = 0; s < plan.size(); ++s)
        {
            const auto& m = plan[s];
            c.steps.push_back ({ m.label, (double) m.start / sr, (double) m.end / sr, m.moves(), f.moveExcessDb[s] });
        }

        int64 at = f.worstFrame >= 0 ? (int64) f.worstFrame * ParamNoise::frame + ParamNoise::frame / 2 : plan[1].start;
        if (c.nonFinite && tally.firstBadSample >= 0) at = tally.firstBadSample;
        c.worstSeconds = (double) at / sr;
        if (f.worstMove >= 0) c.worstStep = plan[(size_t) f.worstMove].label;
        if (c.nonFinite)
            for (auto& m : plan)
                if (at >= m.start && at < m.end) c.worstStep = m.label;

        // half a second round the worst moment
        {
            const int64 len = jmin ((int64) (0.5 * sr), (int64) moved[0].size());
            const int64 start = jlimit ((int64) 0, (int64) moved[0].size() - len, at - len / 2);
            c.clipStart = (double) start / sr;
            for (auto& ch : moved)
            {
                std::vector<float> part (ch.begin() + (std::ptrdiff_t) start, ch.begin() + (std::ptrdiff_t) (start + len));
                for (auto& v : part) if (! std::isfinite (v)) v = 0.0f;
                c.clip.push_back (std::move (part));
            }
        }

        const auto where = " at " + String (c.worstSeconds, 2) + " s, " + c.worstStep;
        if (c.nonFinite)
        {
            c.verdict = Verdict::fail;
            c.detail = String (c.badSamples) + " NaN/Inf samples, the first" + where;
        }
        else if (c.peakDbfs < -100.0f && r.heldPeakDbfs >= -100.0f)
        {
            c.verdict = Verdict::info;
            c.detail = "Silent all the way through (it starts at 0, which mutes it?): nothing to hear";
        }
        else if (c.excessDb >= r.failDb || c.excessDb >= r.warnDb)
        {
            c.verdict = c.excessDb >= r.failDb && ! c.stepped ? Verdict::fail : Verdict::warn;
            c.detail = (c.excessDb >= r.failDb ? "A click " : "A small click or zipper step ") + String (c.excessDb, 1)
                     + " dB above the held sound" + where
                     + (c.stepped ? " (a " + String (c.numSteps) + "-way switch: a step is a real change of sound, so listen before blaming it)" : String());
        }
        else
        {
            c.verdict = Verdict::pass;
            c.detail = "Nothing stands out: worst " + String (jmax (c.excessDb, -99.0f), 1) + " dB re the held sound" + (c.worstStep.isNotEmpty() ? ", " + c.worstStep : String());
        }

        log ("  " + c.name + ": " + verdictName (c.verdict) + "  " + c.detail);
        r.cases.push_back (std::move (c));
    }

    // ---- the verdict, worst first
    std::stable_sort (r.cases.begin(), r.cases.end(), [] (const ParamNoiseCase& a, const ParamNoiseCase& b)
    {
        if (a.verdict != b.verdict) return (int) a.verdict > (int) b.verdict;
        return a.excessDb > b.excessDb;
    });

    int fails = 0, warns = 0, clean = 0;
    for (auto& c : r.cases)
    {
        r.verdict = worst (r.verdict, c.verdict == Verdict::info ? Verdict::pass : c.verdict);
        if (c.verdict == Verdict::fail) ++fails;
        else if (c.verdict == Verdict::warn) ++warns;
        else ++clean;
        if (c.verdict == Verdict::fail || c.verdict == Verdict::warn)
            r.findings.add ("[" + verdictName (c.verdict).toLowerCase() + "] " + c.name + ": " + c.detail);
    }

    r.summary << (int) r.cases.size() << " parameter" << (r.cases.size() == 1 ? "" : "s") << " moved: ";
    if (fails + warns == 0)
        r.summary << "no clicks or zipper noise stand out from the held sound.";
    else
    {
        StringArray bits;
        if (fails > 0) bits.add (String (fails) + " click" + (fails == 1 ? "" : "s"));
        if (warns > 0) bits.add (String (warns) + " borderline");
        bits.add (String (clean) + " clean");
        const auto& w = r.cases.front();
        r.summary << bits.joinIntoString (", ") << ". Worst: " << w.name << ", "
                  << (w.nonFinite ? String ("NaN/Inf") : "+" + String (w.excessDb, 1) + " dB") << " (" << w.worstStep << ").";
    }
    log ("  " + r.summary);
}
