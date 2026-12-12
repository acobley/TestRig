// Checks the aliasing analysis against signals whose answer is known.
#include "../Source/HarmonicAnalysis.h"
#include "../Source/SampleCheck.h"
#include "../Source/FreqResponse.h"
#include <iostream>
#include <limits>

using namespace HarmonicAnalysis;

namespace
{
    int failures = 0;

    void check (bool ok, const juce::String& what)
    {
        std::cout << (ok ? "  ok    " : "  FAIL  ") << what << "\n";
        if (! ok) ++failures;
    }

    using Signal = std::vector<std::vector<float>>;

    Signal additiveSaw (double f0, double sr, int samples, double amp = 0.5)
    {
        std::vector<float> x ((size_t) samples, 0.0f);
        for (int h = 1; h * f0 < sr / 2; ++h)
            for (int i = 0; i < samples; ++i)
                x[(size_t) i] += (float) (amp * 2.0 / juce::MathConstants<double>::pi * std::sin (juce::MathConstants<double>::twoPi * h * f0 * i / sr) / h);
        return { x };
    }

    Signal naiveSaw (double f0, double sr, int samples)
    {
        std::vector<float> x ((size_t) samples);
        double phase = 0;
        for (auto& v : x) { v = (float) (0.5 * (2 * phase - 1)); phase += f0 / sr; if (phase >= 1) phase -= 1; }
        return { x };
    }

    AliasNote measure (const Signal& s, double sr, int note, double expected)
    {
        const int order = fftOrderFor (sr);
        auto spec = powerSpectrum (s, sr, order);
        float peak = 0;
        for (auto& ch : s) for (float v : ch) peak = std::max (peak, std::abs (v));
        return analyse (spec, note, expected, 20.0f * std::log10 (peak + 1e-30f));
    }
}

int main()
{
    const double sr = 44100;
    const int n = samplesNeeded (fftOrderFor (sr), 3);

    std::cout << "Band-limited saw, C7\n";
    {
        auto r = measure (additiveSaw (noteHz (96), sr, n), sr, 96, noteHz (96));
        std::cout << "    worst spur " << r.worstSpurDbc << " dBc, f0 " << r.measuredF0 << "\n";
        check (! r.silent, "not silent");
        check (std::abs (r.measuredF0 - noteHz (96)) < 0.5, "f0 found");
        check (r.worstSpurDbc < -90.0f, "no spur above -90 dBc");
    }

    std::cout << "Naive saw, C7\n";
    {
        auto r = measure (naiveSaw (noteHz (96), sr, n), sr, 96, noteHz (96));
        std::cout << "    worst spur " << r.worstSpurDbc << " dBc at " << r.worstSpurHz << " Hz\n";
        check (r.worstSpurDbc > -40.0f, "aliasing found above -40 dBc");
        check (r.spurBins.size() > 10, "many spurs");
    }

    std::cout << "Naive saw, C2 (aliases far down)\n";
    {
        auto r = measure (naiveSaw (noteHz (36), sr, n), sr, 36, noteHz (36));
        std::cout << "    worst spur " << r.worstSpurDbc << " dBc, f0 " << r.measuredF0 << "\n";
        check (r.worstSpurDbc < -40.0f, "low note aliases less than C7");
    }

    std::cout << "Saw tuned +30 cents, an octave up\n";
    {
        const double f = noteHz (60) * 2.0 * std::pow (2.0, 30.0 / 1200.0);
        auto r = measure (additiveSaw (f, sr, n), sr, 60, noteHz (60));
        std::cout << "    f0 " << r.measuredF0 << " (true " << f << "), worst spur " << r.worstSpurDbc << "\n";
        check (std::abs (r.measuredF0 - f) < 0.3, "f0 found despite tuning and octave");
        check (r.worstSpurDbc < -90.0f, "still clean");
    }

    std::cout << "Saw with a sub-oscillator an octave down\n";
    {
        auto s = additiveSaw (noteHz (60), sr, n);
        auto sub = additiveSaw (noteHz (60) / 2, sr, n, 0.25);
        for (size_t i = 0; i < s[0].size(); ++i) s[0][i] += sub[0][i];
        auto r = measure (s, sr, 60, noteHz (60));
        std::cout << "    f0 " << r.measuredF0 << ", worst spur " << r.worstSpurDbc << "\n";
        check (std::abs (r.measuredF0 - noteHz (60) / 2) < 0.3, "f0 is the sub's");
        check (r.worstSpurDbc < -90.0f, "sub isn't counted as aliasing");
    }

    std::cout << "Silence\n";
    {
        Signal s { std::vector<float> ((size_t) n, 0.0f) };
        auto r = measure (s, sr, 60, noteHz (60));
        check (r.silent, "silent note not judged");
    }

    std::cout << "96 kHz naive saw, C8, aliases less than at 44.1\n";
    {
        const int n96 = samplesNeeded (fftOrderFor (96000), 3);
        auto r96 = measure (naiveSaw (noteHz (108), 96000, n96), 96000, 108, noteHz (108));
        auto r44 = measure (naiveSaw (noteHz (108), sr, n), sr, 108, noteHz (108));
        std::cout << "    44.1k " << r44.worstSpurDbc << " dBc, 96k " << r96.worstSpurDbc << " dBc\n";
        check (r96.worstSpurDbc < r44.worstSpurDbc, "higher rate, less aliasing");
    }

    std::cout << "Frequency response\n";
    {
        using namespace FreqResponse;
        const double fs = 48000;
        const auto sweep = makeSweep (fs, 3.0, 0.5f);
        const size_t pre = (size_t) (0.1 * fs), total = pre + sweep.size() + (size_t) (2.0 * fs);
        std::vector<float> x (total, 0.0f);
        std::copy (sweep.begin(), sweep.end(), x.begin() + (std::ptrdiff_t) pre);
        const auto hz = frequencies (lowestHz(), highestHz (fs));

        const auto run = [&] (std::function<float (size_t, const std::vector<float>&, std::vector<float>&)> sys, int latency)
        {
            std::vector<float> y (total, 0.0f);
            for (size_t i = 0; i < total; ++i) y[i] = sys (i, x, y);
            return measure (x, y, fs, latency, hz);
        };

        const auto worstErr = [&] (const Measured& m, std::function<std::complex<double> (double)> expected, float& dbErr, float& degErr)
        {
            dbErr = 0; degErr = 0;
            for (size_t p = 0; p < hz.size(); ++p)
            {
                const auto e = expected (hz[p]);
                dbErr = std::max (dbErr, std::abs (db (m.h[p]) - (float) (20 * std::log10 (std::abs (e)))));
                float d = degrees (m.h[p]) - (float) (std::arg (e) * 180 / juce::MathConstants<double>::pi);
                while (d > 180) d -= 360;
                while (d < -180) d += 360;
                degErr = std::max (degErr, std::abs (d));
            }
        };

        float dbErr, degErr;
        auto straight = run ([] (size_t i, auto& in, auto&) { return in[i]; }, 0);
        worstErr (straight, [] (double) { return std::complex<double> (1, 0); }, dbErr, degErr);
        std::cout << "    straight through: " << dbErr << " dB, " << degErr << " deg\n";
        check (dbErr < 0.05f && degErr < 0.5f, "straight through is flat, 0 dB and 0 degrees");
        check (straight.peakOffset == 0, "no delay found");

        auto half = run ([] (size_t i, auto& in, auto&) { return 0.5f * in[i]; }, 0);
        check (std::abs (db (half.h[(size_t) indexOf (hz, 1000)]) + 6.02f) < 0.05f, "half gain reads -6 dB");

        auto delayed = run ([] (size_t i, auto& in, auto&) { return i >= 64 ? in[i - 64] : 0.0f; }, 64);
        worstErr (delayed, [] (double) { return std::complex<double> (1, 0); }, dbErr, degErr);
        check (dbErr < 0.05f && degErr < 0.5f && delayed.peakOffset == 0, "reported 64-sample latency is taken out");

        auto hidden = run ([] (size_t i, auto& in, auto&) { return i >= 10 ? in[i - 10] : 0.0f; }, 0);
        worstErr (hidden, [&] (double f) { return std::polar (1.0, -juce::MathConstants<double>::twoPi * f * 10 / fs); }, dbErr, degErr);
        std::cout << "    unreported 10-sample delay: peak at +" << hidden.peakOffset << ", " << dbErr << " dB, " << degErr << " deg\n";
        check (hidden.peakOffset == 10 && dbErr < 0.1f && degErr < 2.0f, "unreported delay found, phase falls with frequency");

        auto early = run ([] (size_t i, auto& in, auto&) { return i >= 10 ? in[i - 10] : 0.0f; }, 40);
        check (early.peakOffset == -30, "over-reported latency shows as an early peak");

        // one-pole low-pass, y = a x + (1 - a) y[-1], fc ~ 1 kHz
        const double a = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * 1000 / fs);
        auto lp = run ([a] (size_t i, auto& in, auto& out) { return (float) (a * in[i] + (1 - a) * (i > 0 ? out[i - 1] : 0.0f)); }, 0);
        worstErr (lp, [&] (double f)
                  {
                      const auto z = std::polar (1.0, -juce::MathConstants<double>::twoPi * f / fs);
                      return a / (1.0 - (1.0 - a) * z);
                  }, dbErr, degErr);
        std::cout << "    one-pole low-pass: " << dbErr << " dB, " << degErr << " deg worst error\n";
        check (dbErr < 0.1f && degErr < 1.0f, "one-pole low-pass matches its formula");

        // harmonic distortion must not leak into the linear response
        auto bent = run ([] (size_t i, auto& in, auto&) { return in[i] + 0.2f * in[i] * in[i] + 0.1f * in[i] * in[i] * in[i]; }, 0);
        const float at1k = db (bent.h[(size_t) indexOf (hz, 1000)]);
        float spread = 0;
        for (size_t p = (size_t) indexOf (hz, 50); p < (size_t) indexOf (hz, 15000); ++p)
            spread = std::max (spread, std::abs (db (bent.h[p]) - at1k));
        std::cout << "    distorting system: " << at1k << " dB at 1 kHz, " << spread << " dB spread 50 Hz-15 kHz\n";
        check (spread < 0.3f, "distortion stays out of the response");

        auto smoothed = smooth (lp.h, 8);
        check (std::abs (db (smoothed[(size_t) indexOf (hz, 100)])) < 0.1f, "smoothing keeps a flat passband");
    }

    std::cout << "Sample classification\n";
    {
        using SampleCheck::Kind;
        check (SampleCheck::classify (0.0f) == Kind::zero, "zero");
        check (SampleCheck::classify (-0.0f) == Kind::zero, "minus zero");
        check (SampleCheck::classify (1.0e-40f) == Kind::subnormal, "denormal");
        check (SampleCheck::classify (std::numeric_limits<float>::denorm_min()) == Kind::subnormal, "smallest denormal");
        check (SampleCheck::classify (std::numeric_limits<float>::min()) == Kind::normal, "smallest normal");
        check (SampleCheck::classify (std::numeric_limits<float>::infinity()) == Kind::inf, "inf");
        check (SampleCheck::classify (-std::numeric_limits<float>::infinity()) == Kind::inf, "-inf");
        check (SampleCheck::classify (std::numeric_limits<float>::quiet_NaN()) == Kind::nan, "NaN");
        check (std::abs (SampleCheck::magnitude (std::numeric_limits<float>::denorm_min()) - 1.401298464e-45) < 1e-50, "denormal magnitude exact");
    }

    std::cout << "Measurement floor (7-term Blackman-Harris, double FFT)\n";
    {
        const int order = fftOrderFor (sr);
        const auto sine = [&] (double spurDbc)
        {
            std::vector<float> x ((size_t) n);
            const double spurAmp = 0.5 * std::pow (10.0, spurDbc / 20.0);
            for (size_t i = 0; i < x.size(); ++i)
                x[i] = (float) (0.5 * std::sin (juce::MathConstants<double>::twoPi * 997.3 * (double) i / sr)
                                + (spurDbc > -300 ? spurAmp * std::sin (juce::MathConstants<double>::twoPi * 4321.7 * (double) i / sr) : 0.0));
            return Signal { x };
        };

        auto pure = measure (sine (-1000), sr, 0, 997.3);
        const float floorDbc = measurementFloorDbc (sr, order, 3);
        std::cout << "    pure float sine: worst spur " << pure.worstSpurDbc << " dBc; measurement floor " << floorDbc << " dBc\n";
        check (pure.worstSpurDbc < -140.0f, "pure sine: worst spur below -140 dBc");
        check (floorDbc < -140.0f, "measurement floor below -140 dBc");
        pure.floorDbc = floorDbc;
        check (pure.belowFloor(), "pure sine reported as below the floor");

        auto spur = measure (sine (-100.0), sr, 0, 997.3);
        spur.floorDbc = floorDbc;
        std::cout << "    sine + -100 dBc spur: worst spur " << spur.worstSpurDbc << " dBc at " << spur.worstSpurHz << " Hz\n";
        check (std::abs (spur.worstSpurDbc + 100.0f) < 3.0f, "a -100 dBc spur measures -100 dBc (+-3)");
        check (std::abs (spur.worstSpurHz - 4321.7f) < 5.0f, "at its frequency");
        check (! spur.belowFloor(), "and isn't mistaken for the floor");
    }

    std::cout << "Denormal tail rules\n";
    {
        using DenormalRules::Tail;
        check (DenormalRules::classifyTail (0.0) == Tail::silent, "exact zero is silent");
        check (DenormalRules::classifyTail (std::pow (10.0, -465.9 / 20.0)) == Tail::normalFloat,
               "-466 dBFS (VocalFilter's tail) is a normal float, not a denormal: no warning");
        check (DenormalRules::classifyTail (1.0e-39) == Tail::denormal, "1e-39 (below FLT_MIN) is in the denormal range");
        check (DenormalRules::classifyTail (std::numeric_limits<float>::denorm_min()) == Tail::denormal, "the smallest denormal is a denormal");
        check (DenormalRules::classifyTail (1.0e-6) == Tail::audible, "-120 dBFS is still sounding");

        using DenormalRules::TailCost;
        check (DenormalRules::classifyTailCost (1.1f, 0.5f, true) == TailCost::fine, "same cost is fine");
        check (DenormalRules::classifyTailCost (2.0f, 0.5f, false) == TailCost::fine, "2x of almost nothing is fine");
        check (DenormalRules::classifyTailCost (2.0f, 3.0f, true) == TailCost::timingOnly,
               "2x slower with bit-identical, exact-zero output is timing noise, not a fail (CI's EPYC runners)");
        check (DenormalRules::classifyTailCost (2.0f, 3.0f, false) == TailCost::denormal,
               "2x slower with output that changes under FTZ is denormal arithmetic: fail");
        check (DenormalRules::classifyTailCost (40.0f, 200.0f, false) == TailCost::denormal, "the trap still fails");
    }

    std::cout << (failures == 0 ? "\nAll passed\n" : "\nFAILURES: ") << (failures == 0 ? "" : juce::String (failures).toRawUTF8()) << "\n";
    return failures == 0 ? 0 : 1;
}
