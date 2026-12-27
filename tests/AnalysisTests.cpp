// Checks the aliasing analysis against signals whose answer is known.
#include "../Source/HarmonicAnalysis.h"
#include "../Source/SampleCheck.h"
#include "../Source/FreqResponse.h"
#include "../Source/DistortionAnalysis.h"
#include "../Source/ExtInput.h"
#include "../Source/ParamNoise.h"
#include "../Source/MachineInfo.h"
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

    std::cout << "Distortion (THD)\n";
    {
        // a sine with harmonics at known levels re the fundamental (dBc)
        const auto tone = [] (double f0, double rate, int samples, std::vector<std::pair<int, double>> harmonics)
        {
            std::vector<float> x ((size_t) samples);
            for (int i = 0; i < samples; ++i)
            {
                const double t = (double) i / rate;
                double v = 0.5 * std::sin (juce::MathConstants<double>::twoPi * f0 * t);
                for (auto [h, dbc] : harmonics)
                    v += 0.5 * std::pow (10.0, dbc / 20.0) * std::sin (juce::MathConstants<double>::twoPi * h * f0 * t + 0.3 * h);
                x[(size_t) i] = (float) v;
            }
            return x;
        };
        const auto run = [&] (double requested, double rate, std::vector<std::pair<int, double>> hs, bool coherent)
        {
            const int order = DistortionAnalysis::fftOrderFor (rate);
            const double f = coherent ? DistortionAnalysis::coherentToneHz (requested, rate, order) : requested;
            const auto x = tone (f, rate, samplesNeeded (order, DistortionAnalysis::frames), hs);
            return DistortionAnalysis::analyse (powerSpectrum ({ x }, rate, order), f, coherent);
        };

        // the tone's bin: odd, near 1 kHz, folded harmonics clear of the harmonics
        for (double rate : { 44100.0, 48000.0, 96000.0 })
        {
            const int order = DistortionAnalysis::fftOrderFor (rate);
            const double f = DistortionAnalysis::coherentToneHz (1000.0, rate, order);
            const double k = f * (1 << order) / rate;
            std::cout << "    " << rate << " Hz: tone " << juce::String (f, 3) << " Hz (bin " << k << ")\n";
            check (std::abs (k - std::round (k)) < 1e-6 && ((juce::int64) std::llround (k) % 2) == 1, "on an odd bin");
            check (std::abs (f - 1000.0) < 5.0, "within 5 Hz of 1 kHz");
        }
        {
            // The Lab's 999.76 Hz at 48 kHz (bin 1365): 65536 mod 1365 = 16, so
            // its folded harmonics sit 16 bins (12 Hz) from the harmonics - moved
            const double f = DistortionAnalysis::coherentToneHz (1000.0, 48000.0, 16);
            check (std::abs (f - 999.755859375) > 0.1, "48 kHz: not bin 1365, whose aliases sit 12 Hz from the harmonics");
        }

        // sine + H2 at -40 dB + H3 at -50 dB: THD = sqrt (0.01^2 + 0.00316^2) = 1.049 %
        for (double rate : { 44100.0, 96000.0 })
        {
            auto r = run (1000.0, rate, { { 2, -40.0 }, { 3, -50.0 } }, true);
            const double expected = 100.0 * std::sqrt (std::pow (10.0, -4.0) + std::pow (10.0, -5.0));
            std::cout << "    " << rate << " Hz coherent: THD " << r.thdPercent << " % (" << r.thdDb << " dB), H2 "
                      << r.harmonics[0].dbc << ", H3 " << r.harmonics[1].dbc << ", H4 " << r.harmonics[2].dbc
                      << ", THD+N " << r.thdnPercent << " %, fundamental " << r.fundamentalDbfs << " dBFS, floor " << r.noiseFloorDbc << "\n";
            check (! r.silent, "not silent");
            check (std::abs (r.thdPercent - expected) < 0.005, "THD 1.049 % (+-0.005)");
            check (std::abs (r.thd10Percent - expected) < 0.005, "H2-H10 THD the same");
            check (std::abs (r.thdDb - 20.0 * std::log10 (expected / 100.0)) < 0.05, "THD -39.6 dB");
            check (std::abs (r.harmonics[0].dbc + 40.0f) < 0.05f && std::abs (r.harmonics[1].dbc + 50.0f) < 0.05f, "H2 -40, H3 -50 (+-0.05)");
            check (r.harmonics[2].dbc < -130.0f && r.harmonics[2].atFloor, "H4 absent, at the floor");
            check (std::abs (r.fundamentalDbfs + 6.02f) < 0.05f, "fundamental -6.02 dBFS (amplitude 0.5)");
            check (std::abs (r.thdnPercent - expected) < 0.01, "THD+N = THD with no noise");
            check (r.evenDb > r.oddDb + 9.0f, "even-dominant");
        }

        // the same, off-bin (an instrument's note): f0 searched for, harmonics at their peaks
        {
            auto r = run (1046.5, 44100.0, { { 2, -40.0 }, { 3, -50.0 } }, false);
            std::cout << "    off-bin 1046.5 Hz: f0 " << r.f0 << ", THD " << r.thdPercent << " %, H2 " << r.harmonics[0].dbc << ", H3 " << r.harmonics[1].dbc << "\n";
            check (std::abs (r.f0 - 1046.5) < 0.05, "f0 found");
            check (std::abs (r.thdPercent - 1.049f) < 0.01f, "THD 1.049 % off-bin too (lobe sums, no scalloping)");
        }

        // a pure float sine: the measurement's own floor
        {
            auto r = run (1000.0, 44100.0, {}, true);
            std::cout << "    pure float sine: THD " << r.thdDb << " dB, floor " << r.noiseFloorDbc << " dB\n";
            check (r.thdDb < -120.0f, "pure sine: THD below -120 dB");
        }

        // hard clipping: odd harmonics, heavy THD; H2..H10 shown, more counted
        {
            const int order = DistortionAnalysis::fftOrderFor (44100.0);
            const double f = DistortionAnalysis::coherentToneHz (1000.0, 44100.0, order);
            auto x = tone (f, 44100.0, samplesNeeded (order, DistortionAnalysis::frames), {});
            for (auto& v : x) v = juce::jlimit (-0.25f, 0.25f, v);
            auto r = DistortionAnalysis::analyse (powerSpectrum ({ x }, 44100.0, order), f, true);
            std::cout << "    clipped at -12 dBFS: THD " << r.thdPercent << " %, H3 " << r.harmonics[1].dbc << ", H2 " << r.harmonics[0].dbc
                      << ", " << r.harmonicsCounted << " harmonics counted\n";
            check (r.thdPercent > 10.0f, "heavy THD");
            check (r.oddDb > r.evenDb + 40.0f, "odd-dominant");
            check (r.harmonicsCounted == 21, "every harmonic below Nyquist counted (H2..H22)");
            check (r.harmonics.size() == 9, "H2..H10 reported");
        }

        {
            std::vector<float> quiet ((size_t) samplesNeeded (16, DistortionAnalysis::frames), 0.0f);
            auto r = DistortionAnalysis::analyse (powerSpectrum ({ quiet }, 44100.0, 16), 1000.0, true);
            check (r.silent, "silence is marked silent");
        }
    }

    std::cout << "\nExternal input (instruments with a side-chain, tested as effects)\n";
    {
        using ExtInput::BusDesc;
        check (ExtInput::chooseBus ({}) == -1, "no input buses: none chosen");
        check (ExtInput::chooseBus ({ { "Ext In", 2, false } }) == 0, "one bus, off by default (Minisonic): chosen");
        check (ExtInput::chooseBus ({ { "Input", 2, true }, { "Sidechain", 2, false } }) == 1, "main + side-chain: the side-chain");
        check (ExtInput::chooseBus ({ { "Sidechain In", 2, false }, { "Input", 2, true } }) == 0, "a side-chain named first is still found");
        check (ExtInput::chooseBus ({ { "Input", 2, true }, { "Input 2", 2, false } }) == 1, "two unnamed buses: bus 1, the usual side-chain slot");
        check (ExtInput::chooseBus ({ { "Input", 2, true }, { "Key", 0, false } }) == 0, "a bus with no channels isn't chosen");
        check (ExtInput::looksLikeSidechain ("SC In") && ExtInput::looksLikeSidechain ("Aux Input") && ExtInput::looksLikeSidechain ("External"),
               "side-chain names: SC, Aux, External");
        check (! ExtInput::looksLikeSidechain ("Scale") && ! ExtInput::looksLikeSidechain ("Main Input") && ! ExtInput::looksLikeSidechain ("Next"),
               "not side-chain names: Scale, Main Input, Next");

        juce::PluginDescription d;
        d.isInstrument = false;
        check (ExtInput::fromDescription (d) == ExtInput::Known::no, "an effect isn't an ext-in instrument (it's an effect already)");
        d.isInstrument = true; d.pluginFormatName = "VST3"; d.numInputChannels = 0;
        check (ExtInput::fromDescription (d) == ExtInput::Known::unknown, "VST3 instrument, no default-active input: must be loaded to know");
        d.numInputChannels = 2;
        check (ExtInput::fromDescription (d) == ExtInput::Known::yes, "VST3 instrument with an active input: yes");
        d.pluginFormatName = "AudioUnit"; d.numInputChannels = 0;
        check (ExtInput::fromDescription (d) == ExtInput::Known::no, "AU instrument with no input element: no");

        const auto e = ExtInput::decode (ExtInput::encode ({ true, "Ext|In", 2 }));
        check (e.has_value() && e->hasInput && e->busName == "ExtIn" && e->channels == 2, "cache entry round trip (| dropped from the name)");
        check (ExtInput::decode ("0").has_value() && ! ExtInput::decode ("0")->hasInput, "cache: no input");
        check (! ExtInput::decode ("garbage").has_value(), "cache: junk is ignored");

        // the "input reaches the output" judgement
        using P = ExtInput::ProbeTone;
        check (! ExtInput::judge ({ { 311, -120, -120 }, { 1370, -160, -160 }, { 4700, -177, -177 } }).reaches,
               "output the same with and without the input (Minisonic's default patch): doesn't reach");
        check (ExtInput::judge ({ { 311, -200, -20 }, { 1370, -200, -32 }, { 4700, -200, -54 } }).reaches,
               "tones come out, silence without them: reaches");
        check (ExtInput::judge ({ { 311, -200, -130 }, { 1370, -200, -140 }, { 4700, -200, -150 } }).reaches == false,
               "a rise that's all below -110 dBFS (leakage, dither) doesn't count");
        const auto lp = ExtInput::judge ({ P { 311, -200, -200 }, P { 1370, -200, -200 }, P { 4700, -90, -40 } });
        check (lp.reaches && lp.bestIndex == 2 && std::abs (lp.bestHz - 4700) < 1, "a high-pass that only lets the top tone through still reaches");
        check (! ExtInput::judge ({ { 311, -30, -25 }, { 1370, -40, -36 }, { 4700, -50, -45 } }).reaches,
               "a synth's own sound that barely moves (+5 dB) isn't the input reaching it");

        // the level meter the judgement reads: a sine's peak in dBFS
        {
            const double sr = 44100;
            std::vector<float> x (22050);
            for (size_t i = 0; i < x.size(); ++i)
                x[i] = (float) (0.5 * std::sin (juce::MathConstants<double>::twoPi * 1370.0 * (double) i / sr)
                                + 0.5 * std::sin (juce::MathConstants<double>::twoPi * 440.0 * (double) i / sr));
            const float at = ExtInput::toneLevelDb (x.data(), (int) x.size(), 1370.0, sr);
            const float off = ExtInput::toneLevelDb (x.data(), (int) x.size(), 311.0, sr);
            check (std::abs (at + 6.02f) < 0.2f, "tone level: a 0.5 sine reads -6 dB");
            check (off < -80.0f, "tone level: nothing at 311 Hz with 440 Hz beside it");
        }

        for (double f : ExtInput::probeHz())
        {
            const double h = f / 440.0;
            check (std::abs (h - std::round (h)) > 0.05, "probe tone " + juce::String (f) + " Hz is clear of A4's harmonics");
        }
    }

    std::cout << "\nParameter noise\n";
    {
        const double sr = 44100;
        const int block = 512;
        const auto plan = ParamNoise::plan (sr, block, 0.5f, 0, 7);

        bool ordered = true, edges = true, inside = true;
        for (size_t i = 1; i < plan.size(); ++i)
        {
            ordered = ordered && plan[i].start == plan[i - 1].end && plan[i].end > plan[i].start;
            if (plan[i].kind == ParamNoise::Move::jump)
            {
                if (plan[i].midBlock) inside = inside && plan[i].start % block != 0;
                else                  edges = edges && plan[i].start % block == 0;
            }
        }
        check (ordered, "plan: the steps follow on, none empty");
        check (edges && inside, "plan: jumps land on host block boundaries or inside a block, as labelled");
        check (std::abs (plan.back().to - 0.5f) < 1e-6f, "plan: it ends back at the parameter's setting");
        const auto stepped = ParamNoise::plan (sr, block, 0.0f, 4, 7);
        bool onSteps = true;
        for (auto& m : stepped)
            if (m.kind == ParamNoise::Move::jump)
                onSteps = onSteps && std::abs (m.to * 3.0f - std::round (m.to * 3.0f)) < 1e-5f;
        check (onSteps, "plan: a 4-way switch only jumps to its 4 values");

        // the "plug-in": three octaves of a waveform, its gain moved as the
        // plan says (each block taking the value at its start), unsmoothed or
        // smoothed over about 5 ms
        const auto total = ParamNoise::length (plan) + 8 * block;
        const auto render = [&] (bool saw, bool move, bool smooth)
        {
            ParamNoise::Signal x (2, std::vector<float> ((size_t) total));
            double g = move ? 0.0 : 0.5, target = g;
            size_t step = 0;
            const double coeff = 1.0 - std::exp (-1.0 / (0.005 * sr));
            for (std::int64_t n = 0; n < total; ++n)
            {
                while (step + 1 < plan.size() && n >= plan[step].end) ++step;
                // a host block starts here, or a step does: the value changes
                if (move && n < plan[step].end && (n % block == 0 || n == plan[step].start
                                                   || (plan[step].kind == ParamNoise::Move::fastSweep && n % 32 == 0)))
                    target = plan[step].valueAt (n);
                g = smooth ? g + (target - g) * coeff : target;
                double v = 0;
                for (double f : { 65.41, 261.63, 1046.5 })
                {
                    const double ph = std::fmod (f * (double) n / sr, 1.0);
                    v += saw ? 2.0 * ph - 1.0 : std::sin (juce::MathConstants<double>::twoPi * ph);
                }
                x[0][(size_t) n] = x[1][(size_t) n] = (float) (0.2 * g * v);
            }
            return x;
        };

        for (bool saw : { false, true })
        {
            const auto held = render (saw, false, false);
            const auto hard = ParamNoise::judge (ParamNoise::scores (render (saw, true, false), held), plan, sr);
            const auto soft = ParamNoise::judge (ParamNoise::scores (render (saw, true, true), held), plan, sr);
            const auto still = ParamNoise::judge (ParamNoise::scores (held, held), plan, sr);
            const juce::String what = saw ? "naive saws" : "sines";
            std::cout << "    " << what << ": unsmoothed gain +" << hard.excessDb << " dB, smoothed " << soft.excessDb
                      << " dB, not moved " << still.excessDb << " dB\n";
            check (hard.excessDb >= 12.0f, what + ": an unsmoothed gain clicks (FAIL, +12 dB or more)");
            check (soft.excessDb < 6.0f, what + ": the same gain smoothed over 5 ms doesn't (under +6 dB)");
            check (still.excessDb < 1.0f, what + ": nothing moving, nothing stands out");
        }
    }

    std::cout << "\nThe machine the report names\n";
    {
        const auto pc = [] (const char* maker, const char* product, const char* version) { return MachineInfo::pcModel (maker, product, version); };
        check (pc ("Dell Inc.", "XPS 15 9520", "") == "Dell Inc. XPS 15 9520", "a PC's maker and model");
        check (pc ("LENOVO", "21AH00BDUK", "ThinkPad T14 Gen 3") == "LENOVO ThinkPad T14 Gen 3 (21AH00BDUK)", "Lenovo's name is in the version");
        check (pc ("HP", "HP EliteBook 840 G8", "") == "HP EliteBook 840 G8", "the maker isn't repeated");
        check (pc ("System manufacturer", "System Product Name", "System Version").isEmpty(), "a self-built PC's placeholders are left out");
        check (pc ("To Be Filled By O.E.M.", "To Be Filled By O.E.M.", "").isEmpty() && pc ("ACME", "Default string", "").isEmpty(), "so are these");

        const auto m = MachineInfo::current();
        std::cout << "    this one: " << m.describe() << "\n";
        check (m.os.isNotEmpty() && m.processor.isNotEmpty() && m.memory.isNotEmpty() && m.process.isNotEmpty(), "this machine is described");
    }

    std::cout << "\nThe test's name in saved file names\n";
    {
        const auto pass = Verdict::pass;
        TestReport full;    // a synth, every standard test
        full.plugin.name = "MS-20: V2";
        full.started = juce::Time (2026, 11, 27, 16, 0);
        full.aliasing.verdict = full.denormals.verdict = full.nan.verdict = full.distortion.verdict = pass;
        check (full.testName() == "Full test", "every test: Full test");
        check (full.fileName() == "MS-20 V2 - Full test - 2026-12-27 1600", "plug-in, test and time, with nothing Windows refuses: " + full.fileName());

        auto fx = full;
        fx.isEffect = true;
        check (fx.testName() == "Aliasing + Denormals + NaN-Inf + Distortion", "an effect stopped before its response isn't a full test");
        fx.response.verdict = pass;
        check (fx.testName() == "Full test", "an effect's full test includes the response");

        auto ext = fx;
        ext.settings.instrumentAsEffect = true;
        check (ext.testName() == "Ext In", "every test through the audio input: Ext In");

        TestReport one;
        one.settings.runDenormals = one.settings.runNaN = one.settings.runResponse = one.settings.runDistortion = false;
        check (one.testName() == "Aliasing", "stopped before anything finished: what was asked for");
        one.aliasing.verdict = Verdict::fail;
        check (one.testName() == "Aliasing", "aliasing alone");
        one.isEffect = one.settings.instrumentAsEffect = true;
        check (one.testName() == "Ext In Aliasing", "aliasing alone, through the audio input");

        TestReport param;
        param.settings = one.settings;
        param.settings.instrumentAsEffect = param.settings.runAliasing = false;
        param.settings.runParamNoise = true;
        param.paramNoise.verdict = Verdict::warn;
        check (param.testName() == "Param test", "the parameter noise sweep: Param test");
        param.settings.instrumentAsEffect = true;
        check (param.testName() == "Ext In Param test", "and through the audio input");
    }

    std::cout << (failures == 0 ? "\nAll passed\n" : "\nFAILURES: ") << (failures == 0 ? "" : juce::String (failures).toRawUTF8()) << "\n";
    return failures == 0 ? 0 : 1;
}
