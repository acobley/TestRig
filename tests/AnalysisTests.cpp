// Checks the aliasing analysis against signals whose answer is known.
#include "../Source/HarmonicAnalysis.h"
#include "../Source/SampleCheck.h"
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

    std::cout << (failures == 0 ? "\nAll passed\n" : "\nFAILURES: ") << (failures == 0 ? "" : juce::String (failures).toRawUTF8()) << "\n";
    return failures == 0 ? 0 : 1;
}
