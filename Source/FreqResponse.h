#pragma once

#include "TestTypes.h"

//==============================================================================
/** The frequency-response measurement, kept free of plug-ins and threads so
    tests/AnalysisTests.cpp can check it against filters whose answer is known.

    The effect is fed an exponential ("log") sine sweep. Deconvolving the
    output by the sweep gives the effect's impulse response; with this kind of
    sweep, any harmonic distortion the effect adds lands *before* the linear
    impulse response in time, so a window around the linear part leaves it
    out. The window's spectrum is the transfer function: magnitude (gain, dB)
    and phase, at every frequency the sweep covered.

    The reported latency is taken out before the phase is read, as a host's
    delay compensation would: a correctly reported delay shows as flat 0
    degrees, an unreported one as a phase that falls steeply with frequency.
*/
namespace FreqResponse
{
    /** The sweep: from f1 up to 0.49 x sampleRate over `seconds`, at `peak`,
        faded in and out so it starts and stops cleanly. */
    std::vector<float> makeSweep (double sampleRate, double seconds, float peak, double f1 = 10.0);

    /** Where the measurement is good: 20 Hz to 0.46 x sampleRate. */
    double lowestHz();
    double highestHz (double sampleRate);

    /** Log-spaced points, ResponseRate::pointsPerOctave per octave, lo..hi. */
    std::vector<float> frequencies (double lo, double hi);

    struct Measured
    {
        std::vector<std::complex<float>> h;   // at the requested frequencies, 1/48-octave smoothed
        int peakOffset = 0;                   // impulse response peak, samples after `latency`
        float peakDb = -200.0f;
    };

    /** x: exactly what went in (sweep with any silence around it); y: what
        came out, same length, long enough for the tail. */
    Measured measure (const std::vector<float>& x, const std::vector<float>& y, double sampleRate,
                      int latency, const std::vector<float>& hz);

    /** Smooths over +-halfWidth points (power-averaged magnitude, complex-
        averaged phase). halfWidth 0 returns the input. */
    std::vector<std::complex<float>> smooth (const std::vector<std::complex<float>>&, int halfWidth);

    inline float db (std::complex<float> v) { return 20.0f * std::log10 (std::max (1.0e-10f, std::abs (v))); }
    inline float degrees (std::complex<float> v) { return std::arg (v) * 180.0f / juce::MathConstants<float>::pi; }

    /** Index of the point nearest to hz. */
    int indexOf (const std::vector<float>& freqs, double hz);
}
