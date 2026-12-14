#pragma once

#include <juce_core/juce_core.h>
#include <vector>
#include <cstdint>
#include <cmath>

//==============================================================================
/** The parameter noise test's plan and its click detector: plain functions,
    no plug-in, so the unit tests can check them on made-up signals.

    The idea: zipper noise and clicks come from how a plug-in smooths (or
    doesn't) a parameter change, which hardly depends on the note. So a few
    notes are held while one parameter at a time is moved - a slow sweep, two
    fast sweeps and a run of jumps - and the same notes are rendered once with
    nothing moving. Each moment's "click score" is compared with the held
    render's at the same moment; a change that stands well above what the
    parameter's own settled holds reach that way is a click or a zipper step.
*/
namespace ParamNoise
{
    /** Frames: the detector looks at the signal in steps of this many samples. */
    constexpr int frame = 32;

    /** The side windows a moment is measured against, in frames (8 x 32 =
        256 samples, about 6 ms at 44.1 kHz), just before it and just after. */
    constexpr int sideFrames = 8;

    /** A second difference smaller than this (-80 dBFS) never counts: a step
        in a signal that quiet isn't heard. */
    constexpr float gate = 1.0e-4f;

    /** Nor one more than 60 dB below the render's own peak: a step that far
        under the sound (a gain sweep's first step out of silence) is masked. */
    constexpr float relativeGate = 1.0e-3f;

    /** The yardstick never falls below this (6 dB): a change has to beat
        ordinary wobble, not just the held render. */
    constexpr float floorScore = 2.0f;

    /** A moment is never held to less than this share of the moved render's
        own second difference round it (see scores()). */
    constexpr double ownShare = 0.3;

    using Signal = std::vector<std::vector<float>>;   // [channel][sample]

    /** Per frame: how far the moved render's sharpest moment stands out from
        what the held render (the same notes from the same reset, nothing
        moving) does at the same sample. Each sample's |second difference|
        (the loudest channel's) is divided by the held render's within two
        samples, scaled to the moved render's level there (the louder of the
        sides just before and just after: a change of level is allowed), and
        never by less than ownShare of the moved render's own RMS second
        difference round it. A step in the waveform (a click) makes one huge
        second difference that the held render doesn't have; a waveform's own
        sharp corners (a saw's reset) are in both, at the same samples, so
        they cancel. Linear, the frame's loudest; 0 where the moved render's
        second difference is under the gate. Non-finite samples count as 0
        (the caller reports those separately). */
    std::vector<float> scores (const Signal& moved, const Signal& held);

    inline float toDb (float linear) { return linear > 0 ? 20.0f * std::log10 (linear) : -200.0f; }

    /** Frames covering samples [start, end). */
    inline int frameOf (std::int64_t sample) { return (int) (sample / frame); }

    //==========================================================================
    /** One step of the plan: hold a value, sweep to one, or jump to one. */
    struct Move
    {
        enum Kind { settle, hold, slowSweep, fastSweep, jump };
        Kind kind = hold;
        std::int64_t start = 0, end = 0;   // samples
        float from = 0, to = 0;            // normalised; a hold or a jump stays at `to`
        bool midBlock = false;             // a jump that lands inside a host block (the block is split there)
        juce::String label;

        bool moves() const { return kind == slowSweep || kind == fastSweep || kind == jump; }

        /** The value for a block starting at `pos` (a sweep is stepped once per block). */
        float valueAt (std::int64_t pos) const
        {
            if (kind != slowSweep && kind != fastSweep) return to;
            const double t = end > start ? (double) (pos - start) / (double) (end - start) : 1.0;
            return from + (to - from) * (float) juce::jlimit (0.0, 1.0, t);
        }

        /** The longest block this step is rendered in: the host's own block,
            or 32 samples in a fast sweep (a fine-grained host, or a knob
            turned fast with no smoothing of its own to hide behind). */
        int maxBlock (int hostBlock) const { return kind == fastSweep ? juce::jmin (hostBlock, 32) : hostBlock; }
    };

    /** How long each part of the plan lasts. */
    constexpr double settleSeconds = 0.4, slowSweepSeconds = 2.0, fastSweepSeconds = 0.02,
                     holdSeconds = 0.25, jumpHoldSeconds = 0.2, finalHoldSeconds = 0.3;
    constexpr int randomJumps = 6;

    /** After a change, this long is still "the change" (smoothing settling)... */
    constexpr double eventTailSeconds = 0.08;
    /** ...and from this long after it, a hold counts as the settled sound. */
    constexpr double settledAfterSeconds = 0.12;

    /** The plan for one parameter: settle at 0; sweep slowly to 1; fast
        sweeps 1 -> 0 -> 1; jumps 1 -> 0 -> 1 and to random values (half on
        host block boundaries, half inside a block); back to `userValue`.
        A parameter with numSteps values (2..64) has its random values on
        those steps. `seed` makes the random values repeatable. */
    std::vector<Move> plan (double sampleRate, int hostBlock, float userValue, int numSteps, std::uint32_t seed);

    /** Its length in samples. */
    inline std::int64_t length (const std::vector<Move>& p) { return p.empty() ? 0 : p.back().end; }

    //==========================================================================
    /** What the detector made of one parameter's render. */
    struct Finding
    {
        float baselineDb = -200.0f;    // the loudest score in the settled holds (the yardstick)
        float worstDb = -200.0f;       // the loudest during a change
        float excessDb = -200.0f;      // worstDb - baselineDb
        int worstFrame = -1;
        int worstMove = -1;            // index into the plan
        std::vector<float> moveExcessDb;   // per step of the plan (-200 for the holds)
    };

    /** scores() of the parameter's render: the loudest during each change
        against the loudest in the parameter's own settled holds (the
        yardstick). A plug-in that doesn't repeat exactly, or a parameter
        that moves the waveform's corners (tuning), scores high in its holds
        too, and so raises its own yardstick. */
    Finding judge (const std::vector<float>& scores, const std::vector<Move>& plan, double sampleRate);
}
