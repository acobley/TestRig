#pragma once

#include "HarmonicAnalysis.h"

//==============================================================================
/** The harmonic-distortion measurement (THD), kept free of plug-ins and
    threads like HarmonicAnalysis, so tests/AnalysisTests.cpp can feed it
    synthetic signals of known distortion.

    It is meant to read like The Lab's Distortion view: one steady tone near
    1 kHz in, the output's spectrum in dB relative to the fundamental, the
    harmonics H2..H10 marked, and
        THD   = sqrt (sum of every harmonic's power below Nyquist) / fundamental
        THD10 = the same over H2..H10 only
        THD+N = everything but the fundamental, 20 Hz..20 kHz (or Nyquist)

    Each component's power is the sum over its window's main lobe (+-7 bins of
    the 7-term Blackman-Harris window), so a harmonic between two bins reads
    the same as one on a bin.

    For an effect the tone sits exactly on an ODD bin of the FFT, as in The
    Lab, so every harmonic lands exactly on a bin too, and harmonics folded
    back from above Nyquist (aliases) land between them. The bin is also
    chosen so those folded harmonics land well clear (24+ bins) of every
    harmonic's window, where they could otherwise be counted as harmonics.
*/
namespace DistortionAnalysis
{
    /** 2^16 points at 44.1/48 kHz, 2^17 above: ~0.7 Hz bins, as The Lab's 65536 at 48 kHz. */
    inline int fftOrderFor (double sampleRate) { return sampleRate > 50000.0 ? 17 : 16; }

    /** Frames averaged (50% overlap): the capture is samplesNeeded (order, frames). */
    constexpr int frames = 3;

    /** The window's main lobe either side of a component's centre bin. */
    constexpr int lobeBins = 7;

    /** Folded harmonics are kept at least this many bins from any harmonic. */
    constexpr int aliasClearanceBins = 24;

    /** The tone an effect is fed for a requested frequency: on an odd bin of
        a 2^order FFT, nearest the request, whose folded harmonics clear the
        harmonics' windows. */
    double coherentToneHz (double requestedHz, double sampleRate, int order);

    /** Measures one channel's spectrum. coherent: the fundamental is exactly
        expectedF0 (an effect fed coherentToneHz); otherwise (an instrument)
        it is searched for near expectedF0 and each harmonic at its own peak.
        Output quieter than -90 dBFS is marked silent. */
    DistortionRate analyse (const HarmonicAnalysis::Spectrum&, double expectedF0, bool coherent);

    /** "3.28 %" with sensible decimals for any size */
    juce::String percentText (float percent);
}
