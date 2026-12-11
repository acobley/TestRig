#pragma once

#include "TestTypes.h"

//==============================================================================
/** The aliasing measurement, kept free of plug-ins and threads so the tests
    in tests/AnalysisTests.cpp can feed it synthetic signals.

    An instrument playing note n makes (ideally) energy only at whole multiples
    of its fundamental f0. Everything else in the spectrum is a component the
    oscillators shouldn't have made: alias products folded back from above
    Nyquist (the usual case), plus noise, ring modulation, or detuned layers
    if the patch has them. So test with a plain patch.

    f0 is not taken on trust from the note number: the patch might be tuned,
    an octave up or down, or have a sub-oscillator. It is searched for within
    +-60 cents of the note's pitch at several octaves, and the highest
    candidate whose harmonics hold (practically) all the energy wins.
*/
namespace HarmonicAnalysis
{
    /** Welch-averaged power spectrum, in double: 7-term Blackman-Harris window
        (side lobes below -180 dB, so a harmonic's leakage can't pass for a
        spur), 50% overlap, power summed over the channels.
        power.size() == fftSize / 2 + 1. */
    struct Spectrum
    {
        double sampleRate = 0;
        int fftSize = 0;
        std::vector<double> power;

        double binHz() const { return sampleRate / fftSize; }
    };

    /** The FFT size used at a sample rate: ~0.35 s, so bins are ~2.7-2.9 Hz. */
    int fftOrderFor (double sampleRate);

    /** Samples needed for `frames` overlapping frames of size 2^order. */
    inline int samplesNeeded (int order, int frames) { return (1 << order) / 2 * (frames + 1); }

    Spectrum powerSpectrum (const std::vector<std::vector<float>>& channels, double sampleRate, int order);

    /** Fundamental in Hz (0 if the spectrum is empty). */
    double estimateF0 (const Spectrum&, double expectedF0);

    /** The bin tolerance around harmonic h of f0: the window's main lobe plus
        two cents, since a high harmonic carries any error in f0 times h. */
    double harmonicToleranceHz (const Spectrum&, double f0, int h);

    /** Classifies every bin as harmonic or not and measures what isn't.
        A note quieter than -90 dBFS is marked silent and not judged. */
    AliasNote analyse (const Spectrum&, int note, double expectedF0, float peakDbfs);

    /** The deepest spur this measurement can see: the worst spur it finds in a
        pure sine rounded to float (a plug-in's output is float), in dBc.
        Cached per sample rate, FFT order and frame count. A spur within a few
        dB of this is the measurement, not the plug-in. */
    float measurementFloorDbc (double sampleRate, int order, int frames);

    /** Note number -> Hz, A4 = 440. */
    inline double noteHz (int note) { return 440.0 * std::pow (2.0, (note - 69) / 12.0); }
}
