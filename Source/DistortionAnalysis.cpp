#include "DistortionAnalysis.h"
#include <algorithm>

namespace DistortionAnalysis
{

double coherentToneHz (double requestedHz, double sampleRate, int order)
{
    const juce::int64 n = (juce::int64) 1 << order;
    const double exact = requestedHz * (double) n / sampleRate;
    const juce::int64 centre = (juce::int64) std::llround (exact);

    const auto clear = [n] (juce::int64 k)
    {
        // a harmonic m*k folds to +-(j*N - m*k): its distance from the
        // nearest harmonic is (j*N) mod k, for j = 1..4 (harmonics up to 4 fs)
        for (juce::int64 j = 1; j <= 4; ++j)
        {
            const juce::int64 r = (j * n) % k;
            if (std::min (r, k - r) < aliasClearanceBins)
                return false;
        }
        return true;
    };

    juce::int64 fallback = 0;
    for (juce::int64 d = 0; d <= 400; ++d)
        for (const juce::int64 k : { centre - d, centre + d })
        {
            if (k < 3 || (k & 1) == 0 || k >= n / 2) continue;
            if (fallback == 0) fallback = k;
            if (clear (k)) return (double) k * sampleRate / (double) n;
        }

    return (double) (fallback > 0 ? fallback : 3) * sampleRate / (double) n;
}

juce::String percentText (float p)
{
    // two significant figures at least, however small
    const int decimals = p >= 10.0f ? 1 : p >= 0.1f ? 2
                       : p > 0.0f ? juce::jmin (12, 1 - (int) std::floor (std::log10 (p)))
                                  : 1;
    return juce::String (p, decimals) + " %";
}

namespace
{
    double toDb (double powerRatio) { return 10.0 * std::log10 (powerRatio + 1e-30); }

    struct Lobe { double power = 0; int centre = 0; };

    /** The component near hz: its centre bin (exact, or the strongest within
        the search width) and the power summed over its main lobe. */
    Lobe lobeAt (const HarmonicAnalysis::Spectrum& s, double hz, double searchHz)
    {
        const double bin = s.binHz();
        const int last = (int) s.power.size() - 1;
        Lobe l;
        l.centre = juce::jlimit (1, last, (int) std::lround (hz / bin));
        if (searchHz > 0)
        {
            const int lo = juce::jlimit (1, last, (int) std::floor ((hz - searchHz) / bin));
            const int hi = juce::jlimit (1, last, (int) std::ceil ((hz + searchHz) / bin));
            for (int k = lo; k <= hi; ++k)
                if (s.power[(size_t) k] > s.power[(size_t) l.centre]) l.centre = k;
        }
        for (int k = juce::jmax (1, l.centre - lobeBins); k <= juce::jmin (last, l.centre + lobeBins); ++k)
            l.power += s.power[(size_t) k];
        return l;
    }

    double median (std::vector<double> v)
    {
        if (v.empty()) return 0;
        auto mid = v.begin() + (std::ptrdiff_t) (v.size() / 2);
        std::nth_element (v.begin(), mid, v.end());
        return *mid;
    }

    /** The noise around a component, as the power a lobe of noise would hold. */
    double localFloorLobe (const HarmonicAnalysis::Spectrum& s, int centre)
    {
        const int last = (int) s.power.size() - 1;
        std::vector<double> v;
        for (int k = centre - 80; k <= centre + 80; ++k)
            if (k >= 1 && k <= last && std::abs (k - centre) > lobeBins + 3)
                v.push_back (s.power[(size_t) k]);
        // the median of noise power is ln 2 of its mean
        return median (std::move (v)) / 0.6931 * (2 * lobeBins + 1);
    }
}

DistortionRate analyse (const HarmonicAnalysis::Spectrum& s, double expectedF0, bool coherent)
{
    DistortionRate r;
    r.sampleRate = s.sampleRate;
    r.fftSize = s.fftSize;

    const int numBins = (int) s.power.size();
    if (numBins < 16 || expectedF0 <= 0)
    {
        r.silent = true;
        return r;
    }

    const double bin = s.binHz();
    const double nyquist = s.sampleRate / 2;
    const int last = numBins - 1;

    double f0 = expectedF0;
    if (! coherent)
        f0 = HarmonicAnalysis::estimateF0 (s, expectedF0);
    r.f0 = f0;

    const auto search = [&] (double hz) { return coherent ? 0.0 : 2.0 * bin + hz * 0.0006; };
    const auto fund = lobeAt (s, f0, search (f0));

    // amplitude from the lobe's power (powerSpectrum's scaling: a sine of
    // amplitude A holds A^2 N / 4 over its lobe)
    const double amp = std::sqrt (4.0 * fund.power / (double) s.fftSize);
    r.fundamentalDbfs = (float) (20.0 * std::log10 (amp + 1e-30));

    if (r.fundamentalDbfs < -90.0f || fund.power <= 0)
    {
        r.silent = true;
        return r;
    }

    if (! coherent && fund.centre > 1 && fund.centre < last)
    {
        // the fundamental's interpolated peak, for the report
        const double a = std::log (s.power[(size_t) fund.centre - 1] + 1e-300), b = std::log (s.power[(size_t) fund.centre] + 1e-300),
                     c = std::log (s.power[(size_t) fund.centre + 1] + 1e-300);
        const double denom = a - 2 * b + c;
        if (std::abs (denom) > 1e-12)
            r.f0 = (fund.centre + juce::jlimit (-0.5, 0.5, 0.5 * (a - c) / denom)) * bin;
        f0 = r.f0;
    }

    const double peakRef = s.power[(size_t) fund.centre];

    double all = 0, ten = 0, even = 0, odd = 0;
    for (int h = 2; h * f0 + (lobeBins + 1) * bin < nyquist; ++h)
    {
        // an instrument's high harmonics carry any error in f0 times h:
        // search around h * f0, but not further than halfway to the next
        const double hz = h * f0;
        const auto l = lobeAt (s, hz, coherent ? 0.0 : juce::jmin (search (hz), 0.4 * f0));
        all += l.power;
        if (h <= 10) ten += l.power;
        (h % 2 == 0 ? even : odd) += l.power;
        r.harmonicsCounted = h - 1;

        if (h <= 10)
        {
            DistortionHarmonic dh;
            dh.h = h;
            dh.hz = coherent ? hz : l.centre * bin;
            dh.dbc = (float) toDb (l.power / fund.power);
            dh.atFloor = l.power < 10.0 * localFloorLobe (s, l.centre);
            r.harmonics.push_back (dh);
        }
    }
    for (int h = (int) r.harmonics.size() + 2; h <= 10; ++h)
    {
        DistortionHarmonic dh;
        dh.h = h;
        dh.hz = h * f0;
        dh.aboveNyquist = true;
        r.harmonics.push_back (dh);
    }

    r.thdPercent = (float) (100.0 * std::sqrt (all / fund.power));
    r.thdDb = (float) toDb (all / fund.power);
    r.thd10Percent = (float) (100.0 * std::sqrt (ten / fund.power));
    r.thd10Db = (float) toDb (ten / fund.power);
    r.evenDb = (float) toDb (even / fund.power);
    r.oddDb = (float) toDb (odd / fund.power);

    // THD+N and the noise floor over 20 Hz..20 kHz (or Nyquist)
    const int lo = juce::jmax (1, (int) std::ceil (20.0 / bin));
    const int hi = juce::jmin (last, (int) std::floor (juce::jmin (20000.0, nyquist) / bin));
    double rest = 0;
    std::vector<double> band;
    band.reserve ((size_t) juce::jmax (0, hi - lo + 1));
    for (int k = lo; k <= hi; ++k)
    {
        band.push_back (s.power[(size_t) k]);
        if (std::abs (k - fund.centre) > lobeBins)
            rest += s.power[(size_t) k];
    }
    r.thdnPercent = (float) (100.0 * std::sqrt (rest / fund.power));
    r.thdnDb = (float) toDb (rest / fund.power);
    r.noiseFloorDbc = (float) toDb (median (std::move (band)) / peakRef);

    r.spectrumDb.resize ((size_t) numBins);
    for (int k = 0; k < numBins; ++k)
        r.spectrumDb[(size_t) k] = (float) juce::jmax (-250.0, toDb (s.power[(size_t) k] / peakRef));

    return r;
}

} // namespace DistortionAnalysis
