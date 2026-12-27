#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "MachineInfo.h"
#include <vector>
#include <complex>

//==============================================================================
/** Everything a test run produces. Plain data: the runner fills it on its
    worker thread, then hands the finished report to the message thread, and
    the views only ever read it.
*/
enum class Verdict { notRun, info, pass, warn, fail };   // info: measured, not judged (worst() ranks it under pass)

inline juce::String verdictName (Verdict v)
{
    switch (v)
    {
        case Verdict::info: return "INFO";
        case Verdict::pass: return "PASS";
        case Verdict::warn: return "WARN";
        case Verdict::fail: return "FAIL";
        case Verdict::notRun: break;
    }
    return "not run";
}

inline Verdict worst (Verdict a, Verdict b) { return (int) a > (int) b ? a : b; }

//==============================================================================
struct TestSettings
{
    std::vector<double> sampleRates { 44100.0, 96000.0 };
    int blockSize = 512;

    // Effects get test audio instead of MIDI: sine tones at the swept notes'
    // pitches, at this peak level (each tone of a chord shares it)
    float fxInputDb = -6.0f;

    // Aliasing sweep
    int lowNote = 36, highNote = 108, noteStep = 1;
    int velocity = 100;
    float aliasWarnDbc = -60.0f;     // worst non-harmonic spur, relative to the strongest harmonic
    float aliasFailDbc = -40.0f;

    // Denormals
    double denormalTailSeconds = 20.0;

    // NaN/Inf
    int maxParameters = 256;         // parameters tried at their extremes

    // Frequency response (effects only): a log sine sweep at fxInputDb
    double sweepSeconds = 3.0;

    // Distortion: one steady tone (an effect) or held note (an instrument)
    // near this frequency; an effect's tone at distortionDb peak. The tone is
    // moved to an odd FFT bin (see DistortionAnalysis::coherentToneHz)
    double distortionHz = 1000.0;
    float distortionDb = -6.0f;

    bool runAliasing = true, runDenormals = true, runNaN = true, runResponse = true, runDistortion = true;

    // Parameter noise: opt-in, never part of the standard run (the app's
    // "Parameter noise" button and TestRigCli --param-sweep turn it on, and
    // the other tests off). Three notes held while each parameter in turn is
    // swept and jumped; clicks and zipper noise are flagged against the same
    // notes held with nothing moving. See ParamNoise.h.
    bool runParamNoise = false;
    juce::String paramNoiseFilter;     // comma-separated parts of names ("cut, res"); empty: every parameter
    std::vector<int> paramNoiseNotes { 36, 60, 84 };   // C2, C4, C6: low, mid and high
    float paramNoiseWarnDb = 6.0f;     // a click this far above the held sound's loudest moment: WARN
    float paramNoiseFailDb = 12.0f;    // and this far: FAIL

    // An instrument with an audio input (an "Ext In" or side-chain bus),
    // tested as an effect: the effect tests' audio goes into that bus, and a
    // note is held through every render so its envelope / VCA is open
    bool instrumentAsEffect = false;
    int extInputBus = -1;           // -1: ExtInput::chooseBus picks it
    bool extInputGate = true;       // hold a note through each render
    int extInputGateNote = 69;      // A4: 0 V on most keyboards' CV, so key tracking leaves the filter where it's set
    bool extInputProfile = true;    // apply a known instrument's ExtInput::Profile if it needs one
};

//==============================================================================
struct AliasNote
{
    int note = 0;
    double expectedF0 = 0, measuredF0 = 0;
    bool silent = false;
    float peakDbfs = -200.0f;
    float worstSpurDbc = -200.0f;    // strongest non-harmonic peak, dB below the strongest harmonic
    float worstSpurHz = 0.0f;
    float inharmonicDbc = -200.0f;   // all non-harmonic power / harmonic power
    std::vector<float> spectrumDb;   // power spectrum, dB relative to the strongest bin (numBins)
    std::vector<int> spurBins;       // non-harmonic peaks within 80 dB of the top
    float floorDbc = -200.0f;        // the measurement's own floor (HarmonicAnalysis::measurementFloorDbc)

    /** The worst spur is the measurement's floor, not the plug-in: within 6 dB of it */
    bool belowFloor() const { return worstSpurDbc <= floorDbc + 6.0f; }

    /** "-71.3 dBc", or "below the -158 dBc measurement floor" */
    juce::String spurText (int decimals = 1) const
    {
        return belowFloor() ? "below the " + juce::String (juce::roundToInt (floorDbc + 6.0f)) + " dBc measurement floor"
                            : juce::String (worstSpurDbc, decimals) + " dBc";
    }
};

struct AliasRate
{
    double sampleRate = 0;
    int fftSize = 0;
    std::vector<AliasNote> notes;

    float binHz() const { return fftSize > 0 ? (float) (sampleRate / fftSize) : 0.0f; }
};

struct AliasResult
{
    Verdict verdict = Verdict::notRun;
    juce::String summary;
    std::vector<AliasRate> rates;
};

//==============================================================================
struct DenormalRun
{
    bool hostFlushesToZero = false;
    std::vector<float> blockMicros;     // processBlock time, per block
    std::vector<float> blockPeak;       // |x| max over the block's output (linear)
    std::vector<int> blockSubnormals;   // denormal samples in the block's output
};

struct DenormalResult
{
    Verdict verdict = Verdict::notRun;
    juce::String summary;
    juce::StringArray findings;

    double sampleRate = 0;
    int blockSize = 0;
    double noteOnSeconds = 0, noteOffSeconds = 0;

    DenormalRun plain, repeat, flushed;   // FTZ off, FTZ off again (determinism), FTZ on

    float silentMicros = 0;     // median block time before any note
    float tailMicros = 0;       // median over the last quarter of the tail, FTZ off
    float tailMicrosFTZ = 0;    // the same with the host flushing denormals
    juce::int64 subnormalOutputSamples = 0;
    float finalPeak = 0;
    double silentAfterSeconds = -1;     // first time the output is exactly 0 from then on (-1: never)
    bool deterministic = true;          // two FTZ-off runs gave identical output
    double ftzDivergesAtSeconds = -1;   // first sample where FTZ on/off outputs differ (-1: never)
    bool appleSilicon = false;
    juce::String cpu;                   // the processor the CPU figures were measured on
};

//==============================================================================
struct NaNCase
{
    juce::String group, name;
    Verdict verdict = Verdict::notRun;
    juce::String detail;
    float peak = 0;
    int parameterIndex = -1;    // for the parameter matrix
    int extreme = -1;           // 0 = minimum, 1 = maximum
};

struct NaNResult
{
    Verdict verdict = Verdict::notRun;
    juce::String summary;
    std::vector<NaNCase> cases;
    juce::StringArray parameterNames;
    juce::int64 samplesChecked = 0;
};

//==============================================================================
/** One sample rate's measured transfer function: input sweep -> output, per
    output channel, at log-spaced frequencies, with the reported latency taken
    out (as a host's delay compensation would), so 0 dB and 0 degrees mean
    "the same as going straight through". */
struct ResponseRate
{
    double sampleRate = 0;
    int reportedLatency = 0;                        // samples
    std::vector<float> hz;                          // log-spaced, pointsPerOctave apart
    std::vector<std::vector<std::complex<float>>> h; // [channel][point], already 1/48-octave smoothed
    std::vector<int> peakOffset;                    // impulse-response peak, samples after the reported latency, per channel
    std::vector<float> peakDb;                      // that peak's level, per channel
    float outputPeakDbfs = -200.0f;
    bool silent = false;

    static constexpr int pointsPerOctave = 48;
};

struct ResponseResult
{
    Verdict verdict = Verdict::notRun;
    juce::String summary;
    juce::StringArray findings;                     // "[pass] ...", "[warn] ...", "[fail] ...", or plain notes
    std::vector<ResponseRate> rates;
};

//==============================================================================
/** Harmonic distortion of one steady tone at one sample rate, measured like
    The Lab's Distortion view: dB relative to the fundamental. */
struct DistortionHarmonic
{
    int h = 0;                       // 2..10
    double hz = 0;
    float dbc = -200.0f;             // power in the harmonic's window lobe, re the fundamental's
    bool aboveNyquist = false;       // not measurable at this rate
    bool atFloor = false;            // less than 10 dB above the local noise floor: an upper bound
};

struct DistortionRate
{
    double sampleRate = 0;
    int fftSize = 0;
    int note = -1;                   // instruments: the note held
    double inputHz = 0;              // effects: the tone fed in (on an odd FFT bin)
    float inputDbfs = -200.0f;       // effects: its peak level
    double f0 = 0;                   // the fundamental as measured
    float fundamentalDbfs = -200.0f; // its peak level in the output
    bool silent = false;
    int channel = 0;                 // 0 = left

    float thdPercent = 0, thdDb = -200.0f;          // every harmonic below Nyquist (as The Lab's THD)
    float thd10Percent = 0, thd10Db = -200.0f;      // H2..H10 only
    float thdnPercent = 0, thdnDb = -200.0f;        // everything but the fundamental, 20 Hz..20 kHz (or Nyquist)
    float evenDb = -200.0f, oddDb = -200.0f;        // H2+H4+.. and H3+H5+.. re the fundamental
    int harmonicsCounted = 0;                       // up to Nyquist
    float noiseFloorDbc = -200.0f;                  // median bin, re the fundamental's peak bin
    std::vector<DistortionHarmonic> harmonics;      // H2..H10
    std::vector<float> spectrumDb;                  // per bin, dB re the fundamental's peak bin

    float binHz() const { return fftSize > 0 ? (float) (sampleRate / fftSize) : 0.0f; }
};

struct DistortionResult
{
    Verdict verdict = Verdict::notRun;
    juce::String summary;
    juce::StringArray findings;
    std::vector<DistortionRate> rates;
};

//==============================================================================
/** Parameter noise: one parameter moved while the notes are held. */
struct ParamNoiseStep
{
    juce::String label;               // "jump 0.37 -> 0.81, inside a block"
    double start = 0, end = 0;        // seconds into the render
    bool moves = false;               // false: a hold (the settled sound)
    float excessDb = -200.0f;         // its loudest click score re the yardstick (moves only)
};

struct ParamNoiseCase
{
    int index = 0;                    // in the plug-in's parameter list
    juce::String name;
    bool stepped = false;             // a switch or a few-way choice: a jump is a real change of sound, so WARN at worst
    int numSteps = 0;
    Verdict verdict = Verdict::notRun;
    juce::String detail;

    float baselineDb = -200.0f;       // the loudest click score in its settled holds (the yardstick)
    float worstDb = -200.0f;          // the loudest while it moved
    float excessDb = -200.0f;         // worstDb - baselineDb: how far a change stands out
    double worstSeconds = 0;          // where, in the render
    juce::String worstStep;           // during which step
    bool nonFinite = false;           // NaN or Inf in the output while it moved
    juce::int64 badSamples = 0;
    float peakDbfs = -200.0f;

    std::vector<ParamNoiseStep> steps;

    // the click score over the whole render, dB, one value (the loudest) per traceHop samples
    std::vector<float> traceDb;
    static constexpr int traceHop = 256;

    // the output around the worst moment, to look at and listen to
    std::vector<std::vector<float>> clip;   // [channel][sample]
    double clipStart = 0;                   // seconds into the render
};

struct ParamNoiseResult
{
    Verdict verdict = Verdict::notRun;
    juce::String summary;
    juce::StringArray findings;

    double sampleRate = 0;
    int blockSize = 0;
    std::vector<int> notes;
    double secondsPerParameter = 0;
    juce::String filter;
    int skipped = 0;                  // read-only, MIDI controller stand-ins, filtered out, or over the limit
    float warnDb = 6, failDb = 12;
    float heldPeakDbfs = -200.0f;
    std::vector<ParamNoiseCase> cases;   // worst first
};

//==============================================================================
/** An instrument tested through its audio input: which input, how it was
    driven, and whether the input reached the output at all. */
struct ExtInputResult
{
    bool used = false;
    int bus = -1;
    juce::String busName;
    int channels = 0;
    int inputBuses = 0;                 // input buses the plug-in has (the others get silence, or are off)
    bool gate = true;
    int gateNote = 69;
    int velocity = 100;

    juce::String profileLabel, profileWhy;   // parameter changes TestRig made for the run (a known instrument)
    juce::StringArray profileChanges;        // "Patch Filter In 1: OSC1 OUT1 -> EXT IN"

    Verdict verdict = Verdict::notRun;  // pass: it reaches; warn: it reaches but the synth adds sound of its own
    bool reaches = false;
    float bestRiseDb = -200.0f;
    double bestHz = 0;
    float ownSoundDbfs = -200.0f;       // output peak with the input silent (the note held)
    float toneOutDbfs = -200.0f;        // output peak with the probe tones in
    struct Probe { double hz; float silentDb, toneDb; };
    std::vector<Probe> probes;
    juce::String summary;
    juce::StringArray findings;

    /** "the "Ext In" input (bus 1, stereo), holding A4" */
    juce::String describe() const
    {
        const auto chans = channels == 1 ? juce::String ("mono") : channels == 2 ? juce::String ("stereo") : juce::String (channels) + " ch";
        return "its \"" + busName + "\" input (bus " + juce::String (bus) + ", " + chans + ")"
             + (gate ? ", holding " + juce::MidiMessage::getMidiNoteName (gateNote, true, true, 4) + " at velocity " + juce::String (velocity) + " through every test signal"
                     : ", with no note held");
    }
};

//==============================================================================
/** One parameter as the tests ran it. */
struct ParamSetting
{
    int index = 0;                          // in the plug-in's parameter list
    juce::String name, valueText, defaultText;
    float value = 0, defaultValue = 0;      // normalised 0-1
    bool changed = false;                   // differs from its default
    bool isBypass = false;
    bool automatable = true;                // false: a host can't automate it (it's still a setting)
    bool setForTest = false;                // TestRig changed it for the run (ExtInput::Profile), and put it back after
    bool readOnly = false;                  // a meter or live readout the plug-in writes itself: never "changed", not state
};

/** The plug-in's settings as tested: every parameter, taken once the
    user's edits had reached it. */
struct PluginSettings
{
    juce::String program;                   // the current program's name, if it has programs
    size_t stateBytes = 0;                  // its saved state (chunk)
    int totalParameters = 0;                // including the MIDI CC stand-ins not listed
    std::vector<ParamSetting> params;

    int numChanged() const
    {
        int n = 0;
        for (auto& p : params) if (p.changed) ++n;
        return n;
    }

    /** "Quality = High, Cutoff = 1.2 kHz, ..." for the changed ones, up to maxShown */
    juce::String changedList (int maxShown) const
    {
        juce::StringArray out;
        int n = 0;
        for (auto& p : params)
            if (p.changed && n++ < maxShown) out.add (p.name + " = " + p.valueText);
        auto s = out.joinIntoString (", ");
        if (n > maxShown) s << ", and " << (n - maxShown) << " more";
        return s;
    }
};

//==============================================================================
struct TestReport
{
    juce::PluginDescription plugin;
    bool isEffect = false;      // tested with audio in rather than MIDI notes
    TestSettings settings;
    juce::Time started;
    MachineInfo machine;        // the computer it ran on
    double secondsTaken = 0;
    bool cancelled = false;
    juce::String error;

    AliasResult aliasing;
    DenormalResult denormals;
    NaNResult nan;
    ResponseResult response;
    DistortionResult distortion;
    ExtInputResult extInput;    // an instrument tested as an effect through its audio input
    ParamNoiseResult paramNoise;   // opt-in: only when settings.runParamNoise

    // Parameters the plug-in's own saved state (its chunk) didn't bring back
    // when TestRig restored it, as "Quality (High -> Low)". TestRig sets these
    // back directly, so the tests still ran with the user's settings; this is
    // a note about the plug-in, not a test result, and doesn't affect overall().
    juce::StringArray stateNotRestored;

    // The plug-in's settings as the tests ran them
    PluginSettings pluginSettings;

    juce::String stateNote() const
    {
        if (stateNotRestored.isEmpty()) return {};
        return "Restoring the plug-in's saved state didn't bring back: " + stateNotRestored.joinIntoString (", ")
             + ". TestRig set " + (stateNotRestored.size() == 1 ? "it" : "them") + " back directly, but a DAW reopening a project would lose "
             + (stateNotRestored.size() == 1 ? "it." : "them.");
    }

    /** What was run, for the names of saved files (so nothing a file name
        can't hold): "Full test" (every standard test that applies),
        "Aliasing", "Aliasing + Distortion" or "Param test", with "Ext In" in
        front for an instrument tested through its audio input, whose full
        run is just "Ext In". A stopped run is named for the tests that
        finished, or if none did, for the ones asked for. */
    juce::String testName() const
    {
        const auto name = [this] (bool finishedOnly)
        {
            const auto ran = [finishedOnly] (bool asked, Verdict v) { return asked && (! finishedOnly || v != Verdict::notRun); };
            juce::StringArray tests;
            if (ran (settings.runAliasing, aliasing.verdict))               tests.add ("Aliasing");
            if (ran (settings.runDenormals, denormals.verdict))             tests.add ("Denormals");
            if (ran (settings.runNaN, nan.verdict))                         tests.add ("NaN-Inf");
            if (ran (settings.runResponse && isEffect, response.verdict))   tests.add ("Response");
            if (ran (settings.runDistortion, distortion.verdict))           tests.add ("Distortion");
            const bool full = tests.size() == (isEffect ? 5 : 4);
            if (ran (settings.runParamNoise, paramNoise.verdict))           tests.add ("Param test");
            return full && ! settings.runParamNoise ? juce::String ("Full test") : tests.joinIntoString (" + ");
        };

        auto s = name (true);
        if (s.isEmpty()) s = name (false);
        if (settings.instrumentAsEffect)
            return s.isEmpty() || s == "Full test" ? juce::String ("Ext In") : "Ext In " + s;
        return s.isEmpty() ? juce::String ("Test") : s;
    }

    /** The name a saved report starts with: "MS-20 - Ext In - 2026-12-27 1600" (no extension) */
    juce::String fileName() const
    {
        return juce::File::createLegalFileName (plugin.name + " - " + testName() + " - " + started.formatted ("%Y-%m-%d %H%M"));
    }

    Verdict overall() const
    {
        // Distortion is information (INFO) unless it couldn't measure (WARN)
        return worst (worst (worst (worst (worst (worst (aliasing.verdict, denormals.verdict), nan.verdict), response.verdict), distortion.verdict),
                             extInput.used ? extInput.verdict : Verdict::notRun), paramNoise.verdict);
    }
};
