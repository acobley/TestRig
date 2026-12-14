#include "ParamNoise.h"
#include <algorithm>
#include <random>

namespace ParamNoise
{

std::vector<float> scores (const Signal& moved, const Signal& held)
{
    if (moved.empty() || moved[0].empty()) return {};

    const auto n = (std::int64_t) moved[0].size();
    const auto at = [] (const Signal& x, size_t ch, std::int64_t i)
    {
        if (ch >= x.size() || i < 0 || i >= (std::int64_t) x[ch].size()) return 0.0f;
        const float v = x[ch][(size_t) i];
        return std::isfinite (v) ? v : 0.0f;
    };
    const auto d2 = [&] (const Signal& x, size_t ch, std::int64_t i)
    {
        return i < 2 ? 0.0f : at (x, ch, i) - 2.0f * at (x, ch, i - 1) + at (x, ch, i - 2);
    };

    // per sample, over the channels: |second difference| (the loudest
    // channel's) of each render, and the power of each render and of the
    // moved one's second difference, as running sums for the side windows
    std::vector<float> md ((size_t) n, 0.0f), hd ((size_t) n, 0.0f);
    std::vector<double> mPow ((size_t) n + 1, 0.0), hPow ((size_t) n + 1, 0.0), dPow ((size_t) n + 1, 0.0);
    const auto chans = moved.size();
    for (std::int64_t i = 0; i < n; ++i)
    {
        double mp = 0, hp = 0, dp = 0;
        for (size_t ch = 0; ch < chans; ++ch)
        {
            const float a = d2 (moved, ch, i), b = d2 (held, ch, i);
            md[(size_t) i] = std::max (md[(size_t) i], std::abs (a));
            hd[(size_t) i] = std::max (hd[(size_t) i], std::abs (b));
            mp += (double) at (moved, ch, i) * at (moved, ch, i);
            hp += (double) at (held, ch, i) * at (held, ch, i);
            dp += (double) a * a;
        }
        mPow[(size_t) i + 1] = mPow[(size_t) i] + mp / (double) chans;
        hPow[(size_t) i + 1] = hPow[(size_t) i] + hp / (double) chans;
        dPow[(size_t) i + 1] = dPow[(size_t) i] + dp / (double) chans;
    }
    const auto rms = [n] (const std::vector<double>& sum, std::int64_t from, std::int64_t to)   // samples [from, to)
    {
        from = std::max ((std::int64_t) 0, from);
        to = std::min (n, to);
        return to > from ? std::sqrt (std::max (0.0, sum[(size_t) to] - sum[(size_t) from]) / (double) (to - from)) : 0.0;
    };

    float peak = 0;
    for (auto& ch : moved) for (float v : ch) if (std::isfinite (v)) peak = std::max (peak, std::abs (v));
    const float gateHere = std::max (gate, relativeGate * peak);

    constexpr std::int64_t side = sideFrames * frame;
    constexpr double tiny = 1.0e-7;
    const auto numFrames = (size_t) ((n + frame - 1) / frame);
    std::vector<float> out (numFrames, 0.0f);

    for (std::int64_t i = 2; i < n; ++i)
    {
        const float m = md[(size_t) i];
        if (m < gateHere) continue;

        // the sides: just before, just after (a gap of a few samples, so a
        // click isn't its own yardstick)
        const std::int64_t b0 = i - 4 - side, b1 = i - 4, a0 = i + 5, a1 = i + 5 + side;

        // what the held render's second difference here predicts, at the moved
        // render's level (the louder side's, for a change of level)
        double held2 = 0;
        for (std::int64_t k = std::max ((std::int64_t) 0, i - 2); k <= std::min (n - 1, i + 2); ++k)
            held2 = std::max (held2, (double) hd[(size_t) k]);
        const double hr = rms (hPow, b0, a1);
        const double level = hr > tiny ? std::max (rms (mPow, b0, b1), rms (mPow, a0, a1)) / hr : 0.0;

        // and never less than a share of the moved render's own second
        // difference round here: what a render that doesn't repeat
        // exactly (random phases, noise) can be held to
        const double own = ownShare * std::max (rms (dPow, b0, b1), rms (dPow, a0, a1));

        const double score = m / std::max ({ held2 * level, own, tiny });
        auto& f = out[(size_t) (i / frame)];
        f = std::max (f, (float) score);
    }
    return out;
}

//==============================================================================
std::vector<Move> plan (double sr, int hostBlock, float userValue, int numSteps, std::uint32_t seed)
{
    const int B = std::max (1, hostBlock);
    const auto samples = [sr] (double s) { return (std::int64_t) std::llround (s * sr); };
    const auto v2 = [] (float v) { return juce::String (v, 2); };

    std::mt19937 rng (seed);
    std::uniform_real_distribution<float> uniform (0.0f, 1.0f);
    const bool stepped = numSteps >= 2 && numSteps <= 64;
    const auto onStep = [&] (float v)
    {
        return stepped ? (float) std::round (v * (float) (numSteps - 1)) / (float) (numSteps - 1) : v;
    };

    std::vector<Move> p;
    std::int64_t pos = 0;

    const auto add = [&] (Move::Kind k, double seconds, float from, float to, const juce::String& label, bool midBlock = false)
    {
        Move m;
        m.kind = k;
        m.from = from;
        m.to = to;
        m.label = label;
        m.midBlock = midBlock;

        if (k == Move::jump && ! p.empty())
        {
            // the jump lands on a host block boundary, or inside a block:
            // the step before it is stretched to reach that sample
            std::int64_t at = (pos + B - 1) / B * B;
            if (midBlock && B > 1)
                at += 1 + (std::int64_t) (rng() % (std::uint32_t) (B - 1));
            p.back().end = at;
            pos = at;
        }
        m.start = pos;
        m.end = pos + std::max ((std::int64_t) 1, samples (seconds));
        pos = m.end;
        p.push_back (m);
    };

    add (Move::settle, settleSeconds, 0, 0, "settle at 0");
    add (Move::slowSweep, slowSweepSeconds, 0, 1, "slow sweep 0 -> 1 (" + juce::String (slowSweepSeconds, 0) + " s)");
    add (Move::hold, holdSeconds, 1, 1, "hold at 1");
    add (Move::fastSweep, fastSweepSeconds, 1, 0, "fast sweep 1 -> 0 (" + juce::String (juce::roundToInt (fastSweepSeconds * 1000)) + " ms)");
    add (Move::hold, holdSeconds, 0, 0, "hold at 0");
    add (Move::fastSweep, fastSweepSeconds, 0, 1, "fast sweep 0 -> 1 (" + juce::String (juce::roundToInt (fastSweepSeconds * 1000)) + " ms)");
    add (Move::hold, holdSeconds, 1, 1, "hold at 1");
    add (Move::jump, jumpHoldSeconds, 1, 0, "jump 1 -> 0, on a block boundary", false);
    add (Move::jump, jumpHoldSeconds, 0, 1, "jump 0 -> 1, inside a block", true);

    float last = 1;
    for (int i = 0; i < randomJumps; ++i)
    {
        float v = onStep (uniform (rng));
        for (int tries = 0; tries < 8 && std::abs (v - last) < 0.05f; ++tries)
            v = onStep (uniform (rng));
        const bool mid = (i % 2) == 0;
        add (Move::jump, jumpHoldSeconds, last, v, "jump " + v2 (last) + " -> " + v2 (v) + (mid ? ", inside a block" : ", on a block boundary"), mid);
        last = v;
    }
    add (Move::jump, finalHoldSeconds, last, userValue, "jump " + v2 (last) + " -> " + v2 (userValue) + " (back to its setting), inside a block", true);
    return p;
}

//==============================================================================
Finding judge (const std::vector<float>& rel, const std::vector<Move>& p, double sr)
{
    Finding r;
    r.moveExcessDb.assign (p.size(), -200.0f);
    if (p.empty() || rel.empty()) return r;

    const auto samples = [sr] (double s) { return (std::int64_t) std::llround (s * sr); };
    const auto maxOver = [] (const std::vector<float>& s, std::int64_t from, std::int64_t to, int* at = nullptr)
    {
        // samples [from, to) -> the frames that cover them
        const int f0 = std::max (0, frameOf (from));
        const int f1 = std::min ((int) s.size(), frameOf (std::max (from, to - 1)) + 1);
        float m = 0;
        for (int f = f0; f < f1; ++f)
            if (s[(size_t) f] > m) { m = s[(size_t) f]; if (at != nullptr) *at = f; }
        return m;
    };

    // the yardstick: the moved render's own holds, once each has settled
    const auto total = length (p);
    float base = 0;
    for (auto& m : p)
        if (m.kind == Move::hold || m.kind == Move::jump)
            // (stopping two frames short: the next step's change may land
            // inside this step's last frame)
            base = std::max (base, maxOver (rel, m.start + samples (settledAfterSeconds), m.end - 2 * frame));
    base = std::max (base, floorScore);
    r.baselineDb = toDb (base);

    float worst = 0;
    for (size_t i = 0; i < p.size(); ++i)
    {
        const auto& m = p[i];
        if (! m.moves()) continue;
        // a sweep's whole length, a jump's first moments; and the smoothing after
        const auto end = std::min (total, (m.kind == Move::jump ? m.start : m.end) + samples (eventTailSeconds));
        int at = -1;
        const float s = maxOver (rel, m.start - frame, end, &at);
        r.moveExcessDb[i] = s > 0 ? toDb (s) - r.baselineDb : -200.0f;
        if (s > worst)
        {
            worst = s;
            r.worstFrame = at;
            r.worstMove = (int) i;
        }
    }
    r.worstDb = toDb (worst);
    r.excessDb = worst > 0 ? r.worstDb - r.baselineDb : -200.0f;
    return r;
}

}
