#include "TestRunner.h"
#include "HarmonicAnalysis.h"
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

bool TestRunner::setUpBuses (String& error)
{
    // An instrument gets no audio in. Ask for the main output in stereo and
    // every input bus (side-chains) off; if the plug-in won't have that, try
    // just the inputs off; if not even that, leave it as it comes.
    auto layout = plugin.getBusesLayout();
    for (auto& in : layout.inputBuses)
        in = AudioChannelSet::disabled();

    auto stereo = layout;
    if (! stereo.outputBuses.isEmpty())
        stereo.outputBuses.getReference (0) = AudioChannelSet::stereo();

    if (! plugin.setBusesLayout (stereo))
        plugin.setBusesLayout (layout);

    numOutputs = plugin.getMainBusNumOutputChannels();
    if (numOutputs <= 0)
        numOutputs = plugin.getTotalNumOutputChannels();

    numChannels = jmax (plugin.getTotalNumInputChannels(), plugin.getTotalNumOutputChannels());

    if (numOutputs <= 0)
    {
        error = "The plug-in has no audio outputs.";
        return false;
    }

    log ("Buses: " + String (plugin.getTotalNumInputChannels()) + " in, "
         + String (plugin.getTotalNumOutputChannels()) + " out; testing the main output's "
         + String (numOutputs) + " channel(s)");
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

void TestRunner::restoreState()
{
    if (originalState.getSize() > 0)
        plugin.setStateInformation (originalState.getData(), (int) originalState.getSize());
}

double TestRunner::processOnce (int n, const MidiBuffer& events)
{
    jassert (n <= buffer.getNumSamples());

    // A view of the first n samples: the plug-in sees a buffer of exactly n
    AudioBuffer<float> view (buffer.getArrayOfWritePointers(), numChannels, n);
    view.clear();
    midi = events;

    const auto t0 = Time::getHighResolutionTicks();
    plugin.processBlock (view, midi);
    const auto t1 = Time::getHighResolutionTicks();

    return Time::highResolutionTicksToSeconds (t1 - t0) * 1.0e6;
}

SampleCheck::Tally TestRunner::render (int64 total, const Events& events, int blockSize, const BlockFn& onBlock)
{
    SampleCheck::Tally tally;
    MidiBuffer blockMidi;
    size_t next = 0;

    // events must be in time order
    Events sorted (events);
    std::stable_sort (sorted.begin(), sorted.end(), [] (auto& a, auto& b) { return a.first < b.first; });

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

        const double us = processOnce (n, blockMidi);
        const float* const* out = buffer.getArrayOfReadPointers();
        tally.scan (out, numOutputs, n, pos);

        if (onBlock)
            onBlock (pos, out, numOutputs, n, us);

        pos += n;
    }

    return tally;
}

void TestRunner::setProgress (double withinPhase, const String& status)
{
    progress (progressBase + progressSpan * jlimit (0.0, 1.0, withinPhase), phase + ": " + status);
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
    const auto startTicks = Time::getHighResolutionTicks();

    // Off, as a host that leaves it alone would have it (see the header)
    FtzState ftzOff (false);

    String error;
    if (! setUpBuses (error))
    {
        report.error = error;
        return;
    }

    plugin.getStateInformation (originalState);

    const int numTests = (settings.runAliasing ? 1 : 0) + (settings.runDenormals ? 1 : 0) + (settings.runNaN ? 1 : 0);
    const double weightA = settings.runAliasing ? 0.5 : 0.0;
    const double weightD = settings.runDenormals ? 0.2 : 0.0;
    const double weightN = settings.runNaN ? 0.3 : 0.0;
    const double totalWeight = jmax (0.001, weightA + weightD + weightN);
    ignoreUnused (numTests);

    try
    {
        if (settings.runAliasing)
        {
            phase = "Aliasing";
            progressBase = 0; progressSpan = weightA / totalWeight;
            runAliasing (report.aliasing);
        }

        if (settings.runDenormals)
        {
            phase = "Denormals";
            progressBase = weightA / totalWeight; progressSpan = weightD / totalWeight;
            runDenormals (report.denormals);
        }

        if (settings.runNaN)
        {
            phase = "NaN/Inf";
            progressBase = (weightA + weightD) / totalWeight; progressSpan = weightN / totalWeight;
            runNaN (report.nan);
        }
    }
    catch (const Stopped&)
    {
        report.cancelled = true;
        log ("Stopped.");
    }

    plugin.releaseResources();
    restoreState();

    report.secondsTaken = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - startTicks);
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
        noteSighting ("Aliasing sweep, start-up silence at " + rateName (sr), render ((int64) (0.2 * sr), {}, settings.blockSize));

        const int64 preroll = (int64) (0.25 * sr);
        const int capture = HarmonicAnalysis::samplesNeeded (order, frames);

        for (int note : notes)
        {
            setProgress ((double) done / totalSteps, rateName (sr) + ", " + noteName (note));

            std::vector<std::vector<float>> captured ((size_t) jmin (2, numOutputs));
            for (auto& c : captured) c.reserve ((size_t) capture);

            Events on { { 0, MidiMessage::noteOn (1, note, (uint8) settings.velocity) } };
            auto tally = render (preroll + capture, on, settings.blockSize,
                                 [&] (int64 pos, const float* const* out, int, int n, double)
                                 {
                                     for (int i = 0; i < n; ++i)
                                         if (pos + i >= preroll)
                                             for (size_t ch = 0; ch < captured.size(); ++ch)
                                                 captured[ch].push_back (out[ch][i]);
                                 });
            noteSighting ("Aliasing sweep, " + noteName (note) + " at " + rateName (sr), tally);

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
                auto tt = render (settings.blockSize, t == 0 ? off : Events{}, settings.blockSize,
                                  [&] (int64, const float* const*, int, int, double) {});
                blockPeak = tt.peak;
                noteSighting ("Aliasing sweep, release of " + noteName (note) + " at " + rateName (sr), tt);
                quietBlocks = blockPeak < 1.0e-5 ? quietBlocks + 1 : 0;
            }
            plugin.reset();

            const auto spectrum = HarmonicAnalysis::powerSpectrum (captured, sr, order);
            rate.notes.push_back (HarmonicAnalysis::analyse (spectrum, note, HarmonicAnalysis::noteHz (note), toDb (peak)));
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
        result.summary = "No note made a sound (all quieter than -90 dBFS), so nothing could be measured.";
        return;
    }

    result.verdict = worstDbc > settings.aliasFailDbc ? Verdict::fail
                   : worstDbc > settings.aliasWarnDbc ? Verdict::warn
                                                      : Verdict::pass;

    result.summary = "Worst non-harmonic spur " + String (worstDbc, 1) + " dBc at "
                   + String (worstNote->worstSpurHz, 0) + " Hz, on " + noteName (worstNote->note)
                   + " at " + rateName (worstRate) + ". "
                   + String (overWarn) + " of " + String (sounding) + " note tests above "
                   + String (settings.aliasWarnDbc, 0) + " dBc, " + String (overFail) + " above "
                   + String (settings.aliasFailDbc, 0) + " dBc.";
    log ("Aliasing: " + result.summary);
}

//==============================================================================
//  Denormals: a note, its release, and a long silent tail
//==============================================================================
void TestRunner::denormalPass (DenormalRun& run, bool flushToZero, std::vector<float>* keep,
                               const std::vector<float>* compareWith, int64& firstDifference,
                               const Events& events, int64 total, int blockSize)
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
   #if JUCE_ARM
    r.appleSilicon = true;
   #endif

    const int64 total = (int64) ((r.noteOffSeconds + settings.denormalTailSeconds) * sr);
    Events events;
    addChord (events, (int64) (r.noteOnSeconds * sr), (int64) (r.noteOffSeconds * sr), { 48, 55, 60, 64 }, settings.velocity);

    restoreState();
    prepare (sr, bs);

    log ("Denormal test at " + rateName (sr) + ", " + String (bs) + "-sample blocks, "
         + String (settings.denormalTailSeconds, 0) + " s tail");

    // Warm-up, so the first timed run isn't paying for cold caches
    setProgress (0.0, "warming up");
    {
        Events warm;
        addChord (warm, 0, (int64) (0.3 * sr), { 60 }, settings.velocity);
        render ((int64) (0.6 * sr), warm, bs);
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

    if (! r.deterministic)
    {
        f.add ("[info] Two identical runs gave different output (random noise, or something time-based), "
               "so the FTZ on/off comparison can't be used; judging by CPU time and output values only.");
    }
    else if (r.ftzDivergesAtSeconds >= 0)
    {
        const bool inTail = r.ftzDivergesAtSeconds >= r.noteOffSeconds;
        f.add (String ("[warn] Output changes when the host flushes denormals to zero, from ")
               + String (r.ftzDivergesAtSeconds, 3) + " s (" + (inTail ? "after the note-off" : "while the note sounds")
               + "). The plug-in computes with denormals and has no flush-to-zero guard of its own "
                 "(juce::ScopedNoDenormals or an FTZ/DAZ guard around process()).");
        v = worst (v, Verdict::warn);
    }
    else
    {
        f.add ("[pass] Output is bit-identical with the host's flush-to-zero on and off: the plug-in either "
               "guards itself or never meets a denormal.");
    }

    if (ratioFTZ > 1.5f && r.tailMicros - r.tailMicrosFTZ > 1.0f)
    {
        f.add ("[fail] In the silent tail each block costs " + String (ratioFTZ, 1) + "x what it does with FTZ on ("
               + String (r.tailMicros, 1) + " vs " + String (r.tailMicrosFTZ, 1) + " us): denormal arithmetic.");
        v = Verdict::fail;
    }
    else
    {
        f.add ("[pass] Silent-tail CPU with FTZ off vs on: " + String (r.tailMicros, 1) + " vs "
               + String (r.tailMicrosFTZ, 1) + " us per block (" + String (ratioFTZ, 2) + "x).");
    }

    if (ratioSilent > 2.0f && r.tailMicros - r.silentMicros > 2.0f)
    {
        f.add ("[warn] After the notes stop, blocks cost " + String (ratioSilent, 1) + "x what they did before the first note ("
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
        f.add ("[pass] Output reaches exact zero " + String (r.silentAfterSeconds - r.noteOffSeconds, 2) + " s after the note-off and stays there.");
    else if (r.finalPeak < 1.0e-7f)
    {
        f.add ("[warn] Output never settles: " + String (tailAfter - r.noteOffSeconds, 0) + " s after the note-off it is still "
               + dbString (r.finalPeak) + ", not zero. A tiny value that never dies away is the classic denormal trap.");
        v = worst (v, Verdict::warn);
    }
    else
        f.add ("[info] Still sounding at the end of the tail (" + dbString (r.finalPeak) + "): a long release? "
               "Lengthen the tail to see it end.");

    if (r.appleSilicon)
        f.add ("[info] Measured on Apple Silicon, where denormal arithmetic costs little in hardware: the CPU figures "
               "understate the cost on Intel Macs and Windows PCs. The FTZ on/off output comparison is unaffected.");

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

    // The usual: a chord, held then released
    const auto chordScript = [this] (double sr, int block, double hold = 0.4, double total = 0.7)
    {
        Events ev;
        addChord (ev, 0, (int64) (hold * sr), { 48, 60, 64, 67 }, settings.velocity);
        return render ((int64) (total * sr), ev, block);
    };

    const auto standard = [this, baseRate, bs] { restoreState(); prepare (baseRate, bs); plugin.reset(); };

    // ---- sample rates
    for (double sr : { 22050.0, 32000.0, 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
        specs.push_back ({ "Sample rate", rateName (sr), [=] { restoreState(); prepare (sr, bs); plugin.reset(); return chordScript (sr, bs); } });

    specs.push_back ({ "Sample rate", "Change while a note sounds", [=]
    {
        standard();
        Events on { { 0, MidiMessage::noteOn (1, 60, (uint8) settings.velocity) } };
        auto t = render ((int64) (0.2 * baseRate), on, bs);
        prepare (96000.0, bs);   // a host switching rate: release, prepare, carry on
        auto u = render ((int64) (0.2 * 96000.0), { { 0, MidiMessage::noteOff (1, 60) } }, bs);
        u.nans += t.nans; u.infs += t.infs; u.peak = jmax (u.peak, t.peak);
        if (u.firstBadSample < 0 && t.firstBadSample >= 0) { u.firstBadSample = t.firstBadSample; u.firstBadChannel = t.firstBadChannel; }
        return u;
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
        int64 pos = 0;
        while (pos < (int64) (0.7 * baseRate))
        {
            checkStop();
            const int n = 1 + (int) (rng() % 1024);
            m.clear();
            if (pos == 0) for (int note : { 48, 60, 64 }) m.addEvent (MidiMessage::noteOn (1, note, (uint8) settings.velocity), 0);
            if (pos < (int64) (0.4 * baseRate) && pos + n >= (int64) (0.4 * baseRate))
                for (int note : { 48, 60, 64 }) m.addEvent (MidiMessage::noteOff (1, note), (int) ((int64) (0.4 * baseRate) - pos));
            processOnce (n, m);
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

    specs.push_back ({ "Block size", "A zero-length block mid-note", [=]
    {
        standard();
        Events on { { 0, MidiMessage::noteOn (1, 60, (uint8) settings.velocity) } };
        auto t = render ((int64) (0.2 * baseRate), on, bs);
        processOnce (0, {});
        auto u = render ((int64) (0.3 * baseRate), { { 0, MidiMessage::noteOff (1, 60) } }, bs);
        u.nans += t.nans; u.infs += t.infs; u.peak = jmax (u.peak, t.peak);
        return u;
    } });

    // ---- MIDI
    const auto midiCase = [&] (const String& name, std::function<Events (double)> make, double seconds = 0.7)
    {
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

    // ---- state
    specs.push_back ({ "State", "10 s of silence from cold", [=] { standard(); return render ((int64) (10.0 * baseRate), {}, bs); } });
    specs.push_back ({ "State", "One note held for 10 s", [=] { standard(); return chordScript (baseRate, bs, 10.0, 11.0); } });
    specs.push_back ({ "State", "reset() while a note sounds", [=]
    {
        standard();
        Events on { { 0, MidiMessage::noteOn (1, 60, (uint8) settings.velocity) } };
        auto t = render ((int64) (0.2 * baseRate), on, bs);
        plugin.reset();
        auto u = render ((int64) (0.3 * baseRate), { { 0, MidiMessage::noteOff (1, 60) } }, bs);
        u.nans += t.nans; u.infs += t.infs; u.peak = jmax (u.peak, t.peak);
        return u;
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
        // JUCE-emulated CC parameters (thousands of them), and Bypass, which
        // would silence the very output being checked
        if (name.startsWith ("MIDI CC ") || name.isEmpty() || params[i] == plugin.getBypassParameter()
            || name.equalsIgnoreCase ("Bypass"))
            continue;
        tested.push_back (i);
        result.parameterNames.add (name);
    }

    if ((int) params.size() > (int) tested.size())
        log ("Parameters: testing " + String ((int) tested.size()) + " of " + String (params.size()));

    const auto shortScript = [this, baseRate, bs]
    {
        Events ev;
        addChord (ev, 0, (int64) (0.25 * baseRate), { 48, 60, 72 }, settings.velocity);
        return render ((int64) (0.45 * baseRate), ev, bs);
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
