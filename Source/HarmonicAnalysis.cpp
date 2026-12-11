#include "HarmonicAnalysis.h"
#include <juce_dsp/juce_dsp.h>
#include <complex>
#include <map>
#include <mutex>

namespace HarmonicAnalysis
{

int fftOrderFor (double sampleRate)
{
    return sampleRate > 50000.0 ? 15 : 14;
}

namespace
{
    /** In-place iterative radix-2 complex FFT, in double: the float FFT's own
        rounding sits around -140 dB, above what's being measured. */
    void fftDouble (std::vector<std::complex<double>>& a)
    {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[i], a[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const double ang = -juce::MathConstants<double>::twoPi / (double) len;
            const std::complex<double> wl (std::cos (ang), std::sin (ang));
            for (size_t i = 0; i < n; i += len)
            {
                std::complex<double> w (1.0, 0.0);
                for (size_t k = 0; k < len / 2; ++k)
                {
                    // recomputed exactly every 64 steps so the twiddle doesn't drift
                    if ((k & 63) == 0) w = std::polar (1.0, ang * (double) k);
                    const auto u = a[i + k], v = a[i + k + len / 2] * w;
                    a[i + k] = u + v;
                    a[i + k + len / 2] = u - v;
                    w *= wl;
                }
            }
        }
    }
}

Spectrum powerSpectrum (const std::vector<std::vector<float>>& channels, double sampleRate, int order)
{
    Spectrum s;
    s.sampleRate = sampleRate;
    s.fftSize = 1 << order;
    s.power.assign ((size_t) s.fftSize / 2 + 1, 0.0);

    const int n = s.fftSize;
    const int hop = n / 2;

    // 7-term Blackman-Harris: side lobes below -180 dB, main lobe +-7 bins
    static constexpr double a[] { 0.27105140069342, 0.43329793923448, 0.21812299949381, 0.06592544638803,
                                  0.01081174209838, 0.00077658482522, 0.00001388721735 };
    std::vector<double> window ((size_t) n);
    double windowPower = 0;
    for (int i = 0; i < n; ++i)
    {
        const double x = juce::MathConstants<double>::twoPi * i / n;
        double w = 0;
        for (int t = 0; t < 7; ++t)
            w += (t % 2 ? -a[t] : a[t]) * std::cos (t * x);
        window[(size_t) i] = w;
        windowPower += w * w;
    }

    std::vector<std::complex<double>> work ((size_t) n);
    int frames = 0;

    for (const auto& ch : channels)
    {
        for (size_t start = 0; start + (size_t) n <= ch.size(); start += (size_t) hop)
        {
            for (int i = 0; i < n; ++i)
                work[(size_t) i] = { (double) ch[start + (size_t) i] * window[(size_t) i], 0.0 };

            fftDouble (work);

            for (int k = 0; k <= n / 2; ++k)
                s.power[(size_t) k] += std::norm (work[(size_t) k]);

            ++frames;
        }
    }

    if (frames > 0)
        for (auto& p : s.power)
            p /= (frames * windowPower);

    return s;
}

double harmonicToleranceHz (const Spectrum& s, double f0, int h)
{
    // the 7-term window's main lobe is +-7 bins
    return 7.5 * s.binHz() + h * f0 * 0.0012;
}

//==============================================================================
namespace
{
    /** Power captured by the harmonic windows of a candidate f0. */
    double harmonicScore (const Spectrum& s, double f0)
    {
        const double bin = s.binHz();
        const int last = (int) s.power.size() - 1;
        double total = 0;

        for (int h = 1; h * f0 < last * bin; ++h)
        {
            // narrower than the classification window: just the main lobe's
            // core, so a wrong f0 can't collect a neighbour's energy
            const double tol = 2.0 * bin + h * f0 * 0.0006;
            const int lo = juce::jmax (1, (int) std::floor ((h * f0 - tol) / bin));
            const int hi = juce::jmin (last, (int) std::ceil ((h * f0 + tol) / bin));
            double best = 0;
            for (int k = lo; k <= hi; ++k)
                best = juce::jmax (best, s.power[(size_t) k]);
            total += best;
        }

        return total;
    }

    double bestNear (const Spectrum& s, double centre, double centsEitherSide, double stepCents, double& score)
    {
        double best = centre;
        score = -1;
        for (double c = -centsEitherSide; c <= centsEitherSide + 1e-9; c += stepCents)
        {
            const double f = centre * std::pow (2.0, c / 1200.0);
            const double sc = harmonicScore (s, f);
            if (sc > score) { score = sc; best = f; }
        }
        return best;
    }
}

namespace
{
    double maxPowerOf (const Spectrum& s)
    {
        double m = 0;
        for (auto p : s.power) m = juce::jmax (m, p);
        return m;
    }

    /** Strongest bin within ~5 cents (and 2 bins) of f, in dB relative to `ref`. */
    double levelNear (const Spectrum& s, double f, double ref)
    {
        const double bin = s.binHz();
        const int last = (int) s.power.size() - 1;
        const double tol = 2.0 * bin + f * 0.003;
        const int lo = juce::jlimit (0, last, (int) std::floor ((f - tol) / bin));
        const int hi = juce::jlimit (0, last, (int) std::ceil ((f + tol) / bin));
        double best = 0;
        for (int k = lo; k <= hi; ++k) best = juce::jmax (best, s.power[(size_t) k]);
        return 10.0 * std::log10 (best / ref + 1e-30);
    }

    /** Grid search within +-60 cents, then the power-weighted mean of the
        interpolated harmonic peaks, each divided by its harmonic number. */
    double refine (const Spectrum& s, double centre, double ref)
    {
        double score;
        double f = bestNear (s, centre, 60.0, 1.0, score);

        const double bin = s.binHz();
        const int last = (int) s.power.size() - 1;
        double sumW = 0, sumF = 0;

        for (int h = 1; h <= 64 && h * f < (last - 2) * bin; ++h)
        {
            const double tol = 2.0 * bin + h * f * 0.0006;
            const int lo = juce::jmax (1, (int) std::floor ((h * f - tol) / bin));
            const int hi = juce::jmin (last - 1, (int) std::ceil ((h * f + tol) / bin));
            int k = lo;
            for (int j = lo; j <= hi; ++j) if (s.power[(size_t) j] > s.power[(size_t) k]) k = j;

            const double p = s.power[(size_t) k];
            if (p < ref * 1.0e-6 || k <= 0 || k >= last)
                continue;

            // parabolic interpolation on log power
            const double a = std::log (s.power[(size_t) k - 1] + 1e-300), b = std::log (p), c = std::log (s.power[(size_t) k + 1] + 1e-300);
            const double denom = a - 2 * b + c;
            const double offset = std::abs (denom) > 1e-12 ? juce::jlimit (-0.5, 0.5, 0.5 * (a - c) / denom) : 0.0;

            sumF += p * ((k + offset) * bin / h);
            sumW += p;
        }

        return sumW > 0 ? sumF / sumW : f;
    }
}

double estimateF0 (const Spectrum& s, double expectedF0)
{
    if (s.power.empty())
        return 0;

    const double ref = maxPowerOf (s);
    if (ref <= 0)
        return expectedF0;

    const double nyquist = s.sampleRate / 2;
    double f = refine (s, expectedF0, ref);

    // Patch an octave (or two) up: nothing at f or 3f, so the pitch is 2f
    for (int i = 0; i < 2 && f * 2 < nyquist * 0.95; ++i)
    {
        if (levelNear (s, f, ref) < -40.0 && levelNear (s, 3 * f, ref) < -40.0)
            f = refine (s, 2 * f, ref);
        else
            break;
    }

    // A sub-oscillator or an octave down: a strong component at f/2
    for (int i = 0; i < 2 && f / 2 > 8.0; ++i)
    {
        if (levelNear (s, f / 2, ref) > -30.0)
            f = refine (s, f / 2, ref);
        else
            break;
    }

    return f;
}

AliasNote analyse (const Spectrum& s, int note, double expectedF0, float peakDbfs)
{
    AliasNote r;
    r.note = note;
    r.expectedF0 = expectedF0;
    r.peakDbfs = peakDbfs;

    const int numBins = (int) s.power.size();
    double maxPower = 0;
    for (auto p : s.power)
        maxPower = juce::jmax (maxPower, p);

    r.spectrumDb.resize ((size_t) numBins);
    for (int k = 0; k < numBins; ++k)
        r.spectrumDb[(size_t) k] = maxPower > 0 ? (float) juce::jmax (-200.0, 10.0 * std::log10 (s.power[(size_t) k] / maxPower + 1e-30))
                                                : -200.0f;

    if (peakDbfs < -90.0f || maxPower <= 0)
    {
        r.silent = true;
        return r;
    }

    const double f0 = estimateF0 (s, expectedF0);
    r.measuredF0 = f0;

    const double bin = s.binHz();
    const int firstBin = (int) std::ceil (15.0 / bin);          // below 15 Hz: DC and offsets, not judged
    std::vector<char> harmonic ((size_t) numBins, 0);

    for (int h = 1; h * f0 - harmonicToleranceHz (s, f0, h) < (numBins - 1) * bin; ++h)
    {
        const double tol = harmonicToleranceHz (s, f0, h);
        const int lo = juce::jmax (0, (int) std::floor ((h * f0 - tol) / bin));
        const int hi = juce::jmin (numBins - 1, (int) std::ceil ((h * f0 + tol) / bin));
        for (int k = lo; k <= hi; ++k)
            harmonic[(size_t) k] = 1;
    }

    double harmonicPower = 0, otherPower = 0;
    for (int k = firstBin; k < numBins; ++k)
        (harmonic[(size_t) k] ? harmonicPower : otherPower) += s.power[(size_t) k];

    r.inharmonicDbc = harmonicPower > 0 ? (float) juce::jmax (-200.0, 10.0 * std::log10 (otherPower / harmonicPower + 1e-30))
                                        : 0.0f;

    // Spurs: local maxima (over +-3 bins) among the non-harmonic bins
    for (int k = juce::jmax (firstBin, 3); k < numBins - 3; ++k)
    {
        if (harmonic[(size_t) k])
            continue;

        const float v = r.spectrumDb[(size_t) k];
        bool isPeak = v > -195.0f;
        for (int j = k - 3; j <= k + 3 && isPeak; ++j)
            if (j != k && r.spectrumDb[(size_t) j] > v)
                isPeak = false;

        if (! isPeak)
            continue;

        if (v > -80.0f)
            r.spurBins.push_back (k);

        if (v > r.worstSpurDbc)
        {
            r.worstSpurDbc = v;
            r.worstSpurHz = (float) (k * bin);
        }
    }

    return r;
}

float measurementFloorDbc (double sampleRate, int order, int frames)
{
    static std::mutex lock;
    static std::map<std::tuple<double, int, int>, float> cache;
    const std::lock_guard<std::mutex> l (lock);
    const auto key = std::make_tuple (sampleRate, order, frames);
    if (auto it = cache.find (key); it != cache.end()) return it->second;

    // a pure sine, rounded to float as any plug-in's output is, off a bin centre
    const double f = 997.3 * sampleRate / 44100.0;
    std::vector<float> x ((size_t) samplesNeeded (order, frames));
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = (float) (0.5 * std::sin (juce::MathConstants<double>::twoPi * f * (double) i / sampleRate));

    const auto r = analyse (powerSpectrum ({ x }, sampleRate, order), 0, f, -6.0f);
    return cache[key] = r.worstSpurDbc;
}

} // namespace HarmonicAnalysis
