#include "FreqResponse.h"
#include <juce_dsp/juce_dsp.h>

using namespace juce;

namespace
{
    using Cx = std::complex<float>;

    int orderFor (size_t n)
    {
        int o = 1;
        while ((size_t) 1 << o < n) ++o;
        return o;
    }

    /** JUCE's inverse FFT may or may not divide by the size, depending on the
        engine; find out once, so results don't depend on it. */
    float inverseScale (dsp::FFT& fft)
    {
        const int n = fft.getSize();
        std::vector<Cx> in ((size_t) n, Cx (1.0f, 0.0f)), out ((size_t) n);
        fft.perform (reinterpret_cast<dsp::Complex<float>*> (in.data()), reinterpret_cast<dsp::Complex<float>*> (out.data()), true);
        return std::abs (out[0].real()) > 1.0e-9f ? 1.0f / out[0].real() : 1.0f;
    }

    void transform (dsp::FFT& fft, std::vector<Cx>& v, bool inverse)
    {
        std::vector<Cx> out (v.size());
        fft.perform (reinterpret_cast<dsp::Complex<float>*> (v.data()), reinterpret_cast<dsp::Complex<float>*> (out.data()), inverse);
        v.swap (out);
    }
}

namespace FreqResponse
{
    double lowestHz() { return 20.0; }
    double highestHz (double sampleRate) { return 0.46 * sampleRate; }

    std::vector<float> makeSweep (double sr, double seconds, float peak, double f1)
    {
        const double f2 = 0.49 * sr;
        const double L = seconds / std::log (f2 / f1);
        const auto n = (size_t) (seconds * sr);
        std::vector<float> x (n);

        // fades: in until 1.4 x f1, out from 0.95 x f2
        const double fadeIn = L * std::log (1.4), fadeOut = L * std::log (1.0 / 0.95);

        for (size_t i = 0; i < n; ++i)
        {
            const double t = (double) i / sr;
            double g = 1.0;
            if (t < fadeIn) g = 0.5 - 0.5 * std::cos (MathConstants<double>::pi * t / fadeIn);
            const double toEnd = seconds - t;
            if (toEnd < fadeOut) g *= 0.5 - 0.5 * std::cos (MathConstants<double>::pi * toEnd / fadeOut);
            const double phase = MathConstants<double>::twoPi * f1 * L * (std::exp (t / L) - 1.0);
            x[i] = (float) (peak * g * std::sin (phase));
        }
        return x;
    }

    std::vector<float> frequencies (double lo, double hi)
    {
        std::vector<float> f;
        const double step = std::pow (2.0, 1.0 / ResponseRate::pointsPerOctave);
        for (double v = lo; v <= hi * 1.0001; v *= step)
            f.push_back ((float) v);
        return f;
    }

    int indexOf (const std::vector<float>& freqs, double hz)
    {
        if (freqs.empty()) return -1;
        const auto it = std::lower_bound (freqs.begin(), freqs.end(), (float) hz);
        if (it == freqs.end()) return (int) freqs.size() - 1;
        const int i = (int) (it - freqs.begin());
        return (i > 0 && std::abs (freqs[(size_t) i - 1] - hz) < std::abs (freqs[(size_t) i] - hz)) ? i - 1 : i;
    }

    Measured measure (const std::vector<float>& x, const std::vector<float>& y, double sr, int latency, const std::vector<float>& hz)
    {
        Measured m;
        m.h.assign (hz.size(), Cx());
        const size_t n = jmin (x.size(), y.size());
        if (n == 0) return m;

        // ---- impulse response: Y / X, regularised where the sweep has no energy
        const int order = orderFor (n);
        const auto M = (size_t) 1 << order;
        dsp::FFT fft (order);
        const float scale = inverseScale (fft);

        std::vector<Cx> X (M), Y (M);
        for (size_t i = 0; i < n; ++i) { X[i] = x[i]; Y[i] = y[i]; }
        transform (fft, X, false);
        transform (fft, Y, false);

        float maxX = 0;
        for (auto& v : X) maxX = jmax (maxX, std::norm (v));
        const float eps = maxX * 1.0e-9f;
        for (size_t k = 0; k < M; ++k)
            Y[k] = Y[k] * std::conj (X[k]) / (std::norm (X[k]) + eps);
        transform (fft, Y, true);

        const auto ir = [&] (int64 i) { return Y[(size_t) (((i % (int64) M) + (int64) M) % (int64) M)].real() * scale; };

        // ---- find the peak, from 0.1 s before the reported latency (an
        //      over-reported one) to 1 s after
        const int64 lat = latency;
        const int64 before = (int64) (0.1 * sr), after = (int64) (1.0 * sr);
        int64 peakAt = lat;
        float peak = 0;
        for (int64 i = lat - before; i < lat + after; ++i)
            if (std::abs (ir (i)) > peak) { peak = std::abs (ir (i)); peakAt = i; }

        m.peakOffset = (int) (peakAt - lat);
        m.peakDb = peak > 0 ? 20.0f * std::log10 (peak) : -200.0f;

        // ---- window: 5 ms before the earlier of latency and peak, up to 1 s
        //      after the reported latency; fade in over the first 5 ms, out
        //      over the last quarter
        const int64 pre = (int64) (0.005 * sr);
        const int64 start = jmin (lat, peakAt) - pre, end = lat + after;
        const int64 len = end - start;
        const int64 fadeOut = len / 4;

        const int qOrder = orderFor ((size_t) (2 * len));
        const auto Q = (size_t) 1 << qOrder;
        dsp::FFT fftQ (qOrder);
        std::vector<Cx> G (Q);

        for (int64 i = start; i < end; ++i)
        {
            const int64 k = i - start;
            float w = 1.0f;
            if (k < pre) w = 0.5f - 0.5f * std::cos (MathConstants<float>::pi * (float) k / (float) pre);
            if (end - i < fadeOut) w *= 0.5f - 0.5f * std::cos (MathConstants<float>::pi * (float) (end - i) / (float) fadeOut);
            // time measured from the reported latency: a delay the host makes up for isn't phase
            G[(size_t) (((i - lat) % (int64) Q + (int64) Q) % (int64) Q)] = ir (i) * w;
        }
        transform (fftQ, G, false);

        // ---- sample at the requested points, averaged over +-1/96 octave
        const double binHz = sr / (double) Q;
        const double half = std::pow (2.0, 0.5 / ResponseRate::pointsPerOctave);
        for (size_t p = 0; p < hz.size(); ++p)
        {
            const double lo = hz[p] / half / binHz, hi = hz[p] * half / binHz;
            const int k0 = jmax (1, (int) std::ceil (lo)), k1 = jmin ((int) Q / 2, (int) std::floor (hi));

            if (k1 < k0)
            {
                // narrower than a bin: interpolate
                const double b = hz[p] / binHz;
                const int k = (int) b;
                const float t = (float) (b - k);
                m.h[p] = G[(size_t) k] * (1.0f - t) + G[(size_t) k + 1] * t;
                continue;
            }

            double power = 0;
            Cx sum;
            for (int k = k0; k <= k1; ++k) { power += std::norm (G[(size_t) k]); sum += G[(size_t) k]; }
            const float mag = (float) std::sqrt (power / (k1 - k0 + 1));
            m.h[p] = std::abs (sum) > 0 ? sum / std::abs (sum) * mag : Cx (mag, 0.0f);
        }
        return m;
    }

    std::vector<std::complex<float>> smooth (const std::vector<std::complex<float>>& h, int halfWidth)
    {
        if (halfWidth <= 0) return h;
        std::vector<Cx> out (h.size());
        const int n = (int) h.size();
        for (int i = 0; i < n; ++i)
        {
            double power = 0;
            Cx sum;
            int count = 0;
            for (int j = jmax (0, i - halfWidth); j <= jmin (n - 1, i + halfWidth); ++j)
            {
                power += std::norm (h[(size_t) j]);
                sum += h[(size_t) j];
                ++count;
            }
            const float mag = (float) std::sqrt (power / count);
            out[(size_t) i] = std::abs (sum) > 0 ? sum / std::abs (sum) * mag : Cx (mag, 0.0f);
        }
        return out;
    }
}
