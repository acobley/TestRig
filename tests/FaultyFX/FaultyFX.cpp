// FaultyFX: a deliberately broken VST3 effect, FaultySynth's counterpart, to
// prove TestRig's effect tests find what they say they find. Each fault can
// be switched off, so the same plug-in is also the "clean" control:
//
//   Drive           Hard clipping with no oversampling (aliases); at 0 the
//                   gain is 1 and a test tone under 0 dBFS passes cleanly
//   Denormal trap   64 one-pole smoothers per channel, never flushed, with no
//                   ScopedNoDenormals: once the input stops they decay into
//                   denormals and stick at the smallest one for good
//   Resonance       at its maximum divides by zero: Inf, then NaN
//
// Not installed anywhere: build/.../FaultyFX.vst3 is used in place.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

using namespace juce;

class FaultyFX final : public AudioProcessor
{
public:
    FaultyFX()
        : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo(), true)
                                           .withOutput ("Output", AudioChannelSet::stereo(), true))
    {
        addParameter (drive     = new AudioParameterFloat ({ "drive", 1 }, "Drive", 0.0f, 1.0f, 0.6f));
        addParameter (trap      = new AudioParameterBool  ({ "trap", 1 }, "Denormal trap", true));
        addParameter (resonance = new AudioParameterFloat ({ "res", 1 }, "Resonance", 0.0f, 1.0f, 0.2f));
        addParameter (mix       = new AudioParameterFloat ({ "mix", 1 }, "Mix", 0.0f, 1.0f, 1.0f));
    }

    const String getName() const override              { return "FaultyFX"; }
    bool acceptsMidi() const override                  { return false; }
    bool producesMidi() const override                 { return false; }
    double getTailLengthSeconds() const override       { return 0; }
    int getNumPrograms() override                      { return 1; }
    int getCurrentProgram() override                   { return 0; }
    void setCurrentProgram (int) override              {}
    const String getProgramName (int) override         { return "Default"; }
    void changeProgramName (int, const String&) override {}
    bool hasEditor() const override                    { return true; }
    AudioProcessorEditor* createEditor() override      { return new GenericAudioProcessorEditor (*this); }

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto out = l.getMainOutputChannelSet();
        return (out == AudioChannelSet::stereo() || out == AudioChannelSet::mono()) && l.getMainInputChannelSet() == out;
    }

    void prepareToPlay (double, int) override { reset(); }
    void releaseResources() override {}
    void reset() override { std::fill (std::begin (state), std::end (state), 0.0f); tail[0] = tail[1] = 0.0f; }

    void getStateInformation (MemoryBlock& dest) override
    {
        MemoryOutputStream out (dest, false);
        for (auto* p : getParameters())
            out.writeFloat (p->getValue());
    }

    void setStateInformation (const void* data, int size) override
    {
        MemoryInputStream in (data, (size_t) size, false);
        for (auto* p : getParameters())
            if (! in.isExhausted())
                p->setValueNotifyingHost (in.readFloat());
    }

    using AudioProcessor::processBlock;

    void processBlock (AudioBuffer<float>& buffer, MidiBuffer&) override
    {
        // NB: deliberately no ScopedNoDenormals
        const float gain = 1.0f + 49.0f * drive->get();
        const float res = resonance->get();
        const float q = 1.0f / (1.0f - res);          // Inf at res == 1
        const float wet = mix->get();
        const bool useTrap = trap->get();

        for (int ch = 0; ch < jmin (2, buffer.getNumChannels()); ++ch)
        {
            float* d = buffer.getWritePointer (ch);
            float* s = state + ch * numSmoothers;

            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                const float dry = d[i];
                float x = jlimit (-1.0f, 1.0f, dry * gain) / std::sqrt (gain);   // naive hard clip
                x *= res > 0.0f ? q * (1.0f - res) : 1.0f;                       // NaN at res == 1

                if (useTrap)
                {
                    // a slow one-pole "tail": in silence it decays into the
                    // denormals and sticks at the smallest one forever...
                    tail[ch] = tail[ch] * 0.9995f + x * 0.0005f;

                    // ...and 64 smoothers chase it, doing denormal arithmetic
                    float acc = 0;
                    for (int k = 0; k < numSmoothers; ++k)
                    {
                        s[k] += (x + tail[ch] - s[k]) * (0.5f + 0.004f * k);
                        acc += s[k];
                    }
                    x = acc / numSmoothers;
                }

                d[i] = dry + (x - dry) * wet;
            }
        }
    }

private:
    static constexpr int numSmoothers = 64;
    AudioParameterFloat *drive, *resonance, *mix;
    AudioParameterBool* trap;
    float state[2 * numSmoothers] {};
    float tail[2] {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FaultyFX)
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FaultyFX(); }
