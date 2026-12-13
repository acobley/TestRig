// FaultySynth: a deliberately broken VST3 instrument, to prove TestRig finds
// what it says it finds. Each fault can be switched off, so the same plug-in
// is also the "clean" control:
//
//   Oscillator      Naive saw (aliases badly) or PolyBLEP saw (much cleaner)
//   Denormal trap   64 one-pole smoothers per voice, never flushed, with no
//                   ScopedNoDenormals: in the tail they decay into denormals
//                   and stick at the smallest one for good
//   Blow-up         Resonance at its maximum divides by zero: Inf, then NaN
//   Not saved       a setting the state chunk leaves out (it does nothing to
//                   the sound): TestRig must notice, and set it back itself
//
// Not a fault, a control for that check:
//
//   Meter           a read-only output meter (kIsReadOnly in the VST3) that
//                   the processor writes on every block, to a new value each
//                   time, and that isn't in the state chunk - as a real
//                   synth's "live" cutoff readout. TestRig must leave it out
//                   of the round-trip check, and never set it
//
// Not installed anywhere: build/.../FaultySynth.vst3 is used in place.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

using namespace juce;

namespace
{
    constexpr int numSmoothers = 64;

    struct Voice
    {
        int note = -1;
        bool held = false;
        double phase = 0, inc = 0;
        float env = 0, velocity = 0;
        float smoothers[numSmoothers] {};
        float lp = 0;
    };

    float polyBlep (double t, double dt)
    {
        if (t < dt)       { t /= dt;             return (float) (t + t - t * t - 1.0); }
        if (t > 1.0 - dt) { t = (t - 1.0) / dt;  return (float) (t * t + t + t + 1.0); }
        return 0.0f;
    }
}

class FaultySynth final : public AudioProcessor
{
public:
    FaultySynth()
        : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true))
    {
        addParameter (oscillator = new AudioParameterChoice ({ "osc", 1 }, "Oscillator", { "Naive saw", "PolyBLEP saw" }, 0));
        addParameter (trap       = new AudioParameterBool   ({ "trap", 1 }, "Denormal trap", true));
        addParameter (resonance  = new AudioParameterFloat  ({ "res", 1 }, "Resonance", 0.0f, 1.0f, 0.2f));
        addParameter (cutoff     = new AudioParameterFloat  ({ "cut", 1 }, "Cutoff", 0.0f, 1.0f, 1.0f));
        addParameter (level      = new AudioParameterFloat  ({ "lvl", 1 }, "Level", 0.0f, 1.0f, 0.5f));
        addParameter (notSaved   = new AudioParameterChoice ({ "nsv", 1 }, "Not saved", { "Low", "High" }, 0));
        addParameter (meter      = new AudioParameterFloat  ({ "mtr", 1 }, "Meter", NormalisableRange<float> (0.0f, 1.0f), 0.0f,
                                                             AudioParameterFloatAttributes().withCategory (AudioProcessorParameter::outputMeter)
                                                                                            .withAutomatable (false)));
    }

    const String getName() const override              { return "FaultySynth"; }
    bool acceptsMidi() const override                  { return true; }
    bool producesMidi() const override                 { return false; }
    bool isSynth() const                               { return true; }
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
        return l.getMainOutputChannelSet() == AudioChannelSet::stereo() || l.getMainOutputChannelSet() == AudioChannelSet::mono();
    }

    void prepareToPlay (double sr, int) override { sampleRate = sr; reset(); }
    void releaseResources() override {}
    void reset() override { for (auto& v : voices) v = Voice{}; }

    void getStateInformation (MemoryBlock& dest) override
    {
        // the fault: everything but "Not saved" (and the meter, rightly: it's a reading)
        MemoryOutputStream out (dest, false);
        for (auto* p : getParameters())
            if (p != notSaved && p != meter)
                out.writeFloat (p->getValue());
    }

    void setStateInformation (const void* data, int size) override
    {
        MemoryInputStream in (data, (size_t) size, false);
        for (auto* p : getParameters())
            if (p != notSaved && p != meter && ! in.isExhausted())
                p->setValueNotifyingHost (in.readFloat());
    }

    using AudioProcessor::processBlock;

    void processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi) override
    {
        // NB: deliberately no ScopedNoDenormals
        buffer.clear();
        const int n = buffer.getNumSamples();
        int pos = 0;

        for (const auto m : midi)
        {
            render (buffer, pos, m.samplePosition - pos);
            pos = m.samplePosition;
            handle (m.getMessage());
        }

        render (buffer, pos, n - pos);

        // the meter: a new reading on every block, whatever is playing
        meterPhase = std::fmod (meterPhase + 0.137, 1.0);
        meter->setValueNotifyingHost ((float) meterPhase);
    }

private:
    AudioParameterChoice* oscillator;
    AudioParameterBool* trap;
    AudioParameterFloat *resonance, *cutoff, *level;
    AudioParameterChoice* notSaved;
    AudioParameterFloat* meter;
    double meterPhase = 0;
    double sampleRate = 44100;
    Voice voices[16];

    void handle (const MidiMessage& m)
    {
        if (m.isNoteOn())
        {
            Voice* v = &voices[0];
            for (auto& c : voices) if (c.note < 0 && c.env <= 0) { v = &c; break; }
            *v = Voice{};
            v->note = m.getNoteNumber();
            v->held = true;
            v->velocity = m.getFloatVelocity();
            v->inc = MidiMessage::getMidiNoteInHertz (v->note) / sampleRate;
        }
        else if (m.isNoteOff())
        {
            for (auto& v : voices) if (v.note == m.getNoteNumber() && v.held) v.held = false;
        }
        else if (m.isAllNotesOff() || m.isAllSoundOff())
        {
            for (auto& v : voices) v.held = false;
        }
    }

    void render (AudioBuffer<float>& buffer, int start, int num)
    {
        if (num <= 0) return;

        const bool blep = oscillator->getIndex() == 1;
        const bool useTrap = trap->get();
        const float res = resonance->get();
        const float gain = level->get();
        // Blow-up: 1 / (1 - res) is Inf at res == 1, and Inf * 0 = NaN
        const float q = 1.0f / (1.0f - res);
        const float coeff = jlimit (0.001f, 1.0f, cutoff->get());

        for (auto& v : voices)
        {
            if (v.note < 0) continue;

            for (int i = start; i < start + num; ++i)
            {
                const float target = v.held ? 1.0f : 0.0f;
                // the envelope is a one-pole too: in the tail it decays forever
                v.env += (target - v.env) * (v.held ? 0.01f : 0.0005f);

                float s = (float) (2.0 * v.phase - 1.0);
                if (blep) s -= polyBlep (v.phase, v.inc);
                v.phase += v.inc;
                if (v.phase >= 1.0) v.phase -= 1.0;

                v.lp += (s - v.lp) * coeff;
                float out = v.lp * (res > 0.0f ? q * (1.0f - res) : 1.0f) * v.env * v.velocity;

                if (useTrap)
                {
                    float acc = 0;
                    for (int k = 0; k < numSmoothers; ++k)
                    {
                        v.smoothers[k] += (out - v.smoothers[k]) * (0.5f + 0.004f * k);
                        acc += v.smoothers[k];
                    }
                    out = acc / numSmoothers;
                }

                for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                    buffer.addSample (ch, i, out * gain * 0.3f);
            }

            if (! useTrap && ! v.held && v.env < 1.0e-6f)
                v = Voice{};   // done: without the trap a voice ends cleanly
        }
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FaultySynth)
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FaultySynth(); }
