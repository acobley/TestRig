#pragma once

#include "TestTypes.h"
#include "SampleCheck.h"
#include "ParamNoise.h"
#include <atomic>
#include <functional>

//==============================================================================
/** Runs the tests on one plug-in instance, an instrument (played with
    MIDI notes) or an effect (fed sine tones at the same notes' pitches, plus
    test signals of its own in the NaN/Inf cases, plus a sine sweep for its
    frequency response), offline (as fast as the
    plug-in can go, not in real time), on whatever thread calls run().

    The instance must be created, and later deleted, on the message thread;
    everything in between (bus layout, prepareToPlay, processBlock, state and
    parameter changes) happens on the calling thread, as a host's audio and
    worker threads would do it.

    The calling thread's flush-to-zero state is turned OFF for the run (and put
    back afterwards), as a DAW that doesn't set it would leave it: a plug-in
    that needs denormals flushed has to do it itself, so that's what's tested.
*/
class TestRunner
{
public:
    using ProgressFn = std::function<void (double fraction, const juce::String& status)>;
    using LogFn = std::function<void (const juce::String&)>;

    TestRunner (juce::AudioPluginInstance&, TestSettings, ProgressFn, LogFn);

    /** Runs the selected tests. Returns when done or stopped. */
    void run (TestReport& report);

    /** Any thread: makes run() return at the next block. */
    void stop() { stopRequested = true; }

private:
    struct Stopped {};

    using Events = std::vector<std::pair<juce::int64, juce::MidiMessage>>;
    using InputFn = std::function<float (juce::int64 position, int channel)>;

    /** What a render plays: MIDI events, and (for an effect) its audio input. */
    struct Script
    {
        Events events;
        InputFn input;
    };

    using BlockFn = std::function<void (juce::int64 position, const float* const* out, int numOut, int numSamples, double micros)>;

    juce::AudioPluginInstance& plugin;
    const TestSettings settings;
    ProgressFn progress;
    LogFn log;
    std::atomic<bool> stopRequested { false };

    // The user's settings, taken once queued parameter changes have reached
    // the plug-in: its own state chunk, and every parameter's normalised
    // value, because a chunk doesn't always hold everything (see restoreState)
    juce::MemoryBlock originalState;
    std::vector<float> originalValues;

    // Per parameter: declared read-only by the plug-in (ParamFlags::readOnly),
    // a meter or live readout it writes itself. Never set, never compared.
    std::vector<bool> readOnly;
    bool isReadOnly (int i) const { return i >= 0 && i < (int) readOnly.size() && readOnly[(size_t) i]; }
    bool isEffect = false;
    int numChannels = 2, numOutputs = 2, numInputs = 0;

    // An instrument tested as an effect through its audio input (see
    // TestSettings::instrumentAsEffect): the input is fed at inputOffset in
    // the process buffer (the channels of the buses before it come first),
    // and every render holds gateNote from its first sample to its last
    bool extIn = false;
    int inputOffset = 0;
    int gateNote = -1;

    // The user's settings when a profile (ExtInput::Profile) changes some for
    // the run: put back at the very end, over the test settings
    juce::MemoryBlock userState;
    std::vector<float> userValues;
    bool profileApplied = false;
    std::vector<int> profileParams;
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    double currentRate = 0;
    int currentMaxBlock = 0;

    double progressBase = 0, progressSpan = 1;
    juce::String phase;

    // NaN/Inf seen anywhere outside the NaN test's own cases
    struct Sighting { juce::String where; SampleCheck::Tally tally; double rate; };
    std::vector<Sighting> sightings;

    bool setUpBuses (juce::String& error, TestReport&);
    bool setUpExtInput (juce::String& error, ExtInputResult&);
    void applyProfile (ExtInputResult&);
    void putBackUserState();
    /** Is the external input heard at all? Fills r; false if it isn't. */
    bool checkExtInput (ExtInputResult& r);
    void prepare (double sampleRate, int maxBlock);
    void captureState (TestReport&);
    void recordSettings (PluginSettings&);
    void restoreState();
    void flushParameters();
    void logParameters();

    /** Renders `total` samples in blocks of up to `blockSize`, delivering the
        events at their sample positions. Every output sample is checked. */
    SampleCheck::Tally render (juce::int64 total, const Script&, int blockSize, const BlockFn& = {});
    SampleCheck::Tally render (juce::int64 total, const Events& e, int blockSize, const BlockFn& f = {})
    {
        return render (total, Script { e, {} }, blockSize, f);
    }

    /** The events in time order, with the held note (an instrument tested
        through its input) wrapped round them: on at 0, off at total - 1. */
    Events gated (Events, juce::int64 total) const;

    /** One processBlock of n samples (n <= the prepared maximum), its input
        filled from `input` (or silent), starting at `position`. */
    double processOnce (int n, const juce::MidiBuffer&, juce::int64 position = 0, const InputFn* input = nullptr);

    /** "Play these notes from `on` to `off`": note-ons and offs for an
        instrument; for an effect, sine tones at those pitches, gated, sharing
        the FX input level. */
    Script play (std::vector<int> notes, juce::int64 on, juce::int64 off, int velocity) const;

    /** A tone generator at the current rate: sum of sines, gated to [on, off). */
    InputFn tones (std::vector<double> hz, float peak, juce::int64 on, juce::int64 off) const;

    void setProgress (double withinPhase, const juce::String& status);
    void checkStop() const { if (stopRequested) throw Stopped{}; }
    void noteSighting (const juce::String& where, const SampleCheck::Tally&);

    void runAliasing (AliasResult&);
    void runDenormals (DenormalResult&);
    void runNaN (NaNResult&);
    void runResponse (ResponseResult&);
    void runDistortion (DistortionResult&);
    void runParamNoise (ParamNoiseResult&);

    /** Parameter noise: renders the plan's length (and `extra` samples more),
        moving `param` as the plan says (nullptr: nothing moves), each host
        block split where a step starts, with `script` playing throughout. */
    ParamNoise::Signal renderPlan (const std::vector<ParamNoise::Move>& plan, juce::int64 extra,
                                   juce::AudioProcessorParameter* param, const Script& script, SampleCheck::Tally& tally);

    void denormalPass (DenormalRun&, bool flushToZero, std::vector<float>* keep,
                       const std::vector<float>* compareWith, juce::int64& firstDifference,
                       const Script&, juce::int64 total, int blockSize);
};
