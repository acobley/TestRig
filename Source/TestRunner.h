#pragma once

#include "TestTypes.h"
#include "SampleCheck.h"
#include <atomic>
#include <functional>

//==============================================================================
/** Runs the three tests on one plug-in instance, offline (as fast as the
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
    using BlockFn = std::function<void (juce::int64 position, const float* const* out, int numOut, int numSamples, double micros)>;

    juce::AudioPluginInstance& plugin;
    const TestSettings settings;
    ProgressFn progress;
    LogFn log;
    std::atomic<bool> stopRequested { false };

    juce::MemoryBlock originalState;
    int numChannels = 2, numOutputs = 2;
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    double currentRate = 0;
    int currentMaxBlock = 0;

    double progressBase = 0, progressSpan = 1;
    juce::String phase;

    // NaN/Inf seen anywhere outside the NaN test's own cases
    struct Sighting { juce::String where; SampleCheck::Tally tally; double rate; };
    std::vector<Sighting> sightings;

    bool setUpBuses (juce::String& error);
    void prepare (double sampleRate, int maxBlock);
    void restoreState();

    /** Renders `total` samples in blocks of up to `blockSize`, delivering the
        events at their sample positions. Every output sample is checked. */
    SampleCheck::Tally render (juce::int64 total, const Events&, int blockSize, const BlockFn& = {});

    /** One processBlock of n samples (n <= the prepared maximum). */
    double processOnce (int n, const juce::MidiBuffer&);

    void setProgress (double withinPhase, const juce::String& status);
    void checkStop() const { if (stopRequested) throw Stopped{}; }
    void noteSighting (const juce::String& where, const SampleCheck::Tally&);

    void runAliasing (AliasResult&);
    void runDenormals (DenormalResult&);
    void runNaN (NaNResult&);

    void denormalPass (DenormalRun&, bool flushToZero, std::vector<float>* keep,
                       const std::vector<float>* compareWith, juce::int64& firstDifference,
                       const Events&, juce::int64 total, int blockSize);
};
