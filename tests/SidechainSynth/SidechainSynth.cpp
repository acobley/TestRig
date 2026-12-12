// SidechainSynth: a VST3 instrument with an audio input, like Minisonic's
// "Ext In": a side-chain bus that is off until a host routes something to it,
// feeding a one-pole low-pass and an amp that opens only while a note is held.
// TestRig's --as-effect tests are checked against it:
//
//   Cutoff        the low-pass, 100 Hz to 10 kHz (0.5 = 1 kHz)
//   Input level   0 cuts the input off: TestRig must say it isn't reaching the output
//   Needs note    the amp opens only with a note held (on by default)
//   Osc level     a saw at the held note's pitch, mixed in: TestRig must warn
//                 that the synth adds sound of its own
//
// Not installed anywhere: build/.../SidechainSynth.vst3 is used in place.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

using namespace juce;

class SidechainSynth final : public AudioProcessor
{
public:
    SidechainSynth()
        : AudioProcessor (BusesProperties()
                              .withInput ("Sidechain", AudioChannelSet::stereo(), false)
                              .withOutput ("Output", AudioChannelSet::stereo(), true))
    {
        addParameter (cutoff    = new AudioParameterFloat ({ "cut", 1 }, "Cutoff", 0.0f, 1.0f, 0.5f));
        addParameter (inLevel   = new AudioParameterFloat ({ "inl", 1 }, "Input level", 0.0f, 1.0f, 1.0f));
        addParameter (needsNote = new AudioParameterBool  ({ "gate", 1 }, "Needs note", true));
        addParameter (oscLevel  = new AudioParameterFloat ({ "osc", 1 }, "Osc level", 0.0f, 1.0f, 0.0f));
    }

    const String getName() const override              { return "SidechainSynth"; }
    bool acceptsMidi() const override                  { return true; }
    bool producesMidi() const override                 { return false; }
    double getTailLengthSeconds() const override       { return 0; }
    bool hasEditor() const override                    { return false; }
    AudioProcessorEditor* createEditor() override      { return nullptr; }
    int getNumPrograms() override                      { return 1; }
    int getCurrentProgram() override                   { return 0; }
    void setCurrentProgram (int) override              {}
    const String getProgramName (int) override         { return "Default"; }
    void changeProgramName (int, const String&) override {}

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        if (l.getMainOutputChannelSet() != AudioChannelSet::stereo()) return false;
        const auto in = l.getChannelSet (true, 0);
        return in.isDisabled() || in == AudioChannelSet::mono() || in == AudioChannelSet::stereo();
    }

    void prepareToPlay (double sampleRate, int) override { rate = sampleRate; reset(); }
    void releaseResources() override {}
    void reset() override { lp[0] = lp[1] = 0.0f; held = 0; phase = 0; }

    void getStateInformation (MemoryBlock& dest) override
    {
        MemoryOutputStream out (dest, false);
        for (auto* p : getParameters()) out.writeFloat (p->getValue());
    }

    void setStateInformation (const void* data, int size) override
    {
        MemoryInputStream in (data, (size_t) size, false);
        for (auto* p : getParameters())
            if (! in.isExhausted()) p->setValueNotifyingHost (in.readFloat());
    }

    using AudioProcessor::processBlock;

    void processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi) override
    {
        ScopedNoDenormals noDenormals;
        const int inChans = getChannelCountOfBus (true, 0);
        const float hz = 100.0f * std::pow (100.0f, cutoff->get());
        const float a = 1.0f - std::exp (-MathConstants<float>::twoPi * hz / (float) rate);

        // the side-chain, copied out before the output overwrites its channels
        scratch.setSize (2, buffer.getNumSamples(), false, false, true);
        for (int ch = 0; ch < 2; ++ch)
        {
            if (inChans > 0) scratch.copyFrom (ch, 0, buffer, jmin (ch, inChans - 1), 0, buffer.getNumSamples());
            else scratch.clear (ch, 0, buffer.getNumSamples());
        }
        buffer.clear();

        auto it = midi.begin();
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            for (; it != midi.end() && (*it).samplePosition <= i; ++it)
            {
                const auto m = (*it).getMessage();
                if (m.isNoteOn()) { ++held; noteHz = (float) m.getMidiNoteInHertz (m.getNoteNumber()); }
                else if (m.isNoteOff()) held = jmax (0, held - 1);
                else if (m.isAllNotesOff() || m.isAllSoundOff()) held = 0;
            }
            const float amp = (! needsNote->get() || held > 0) ? 1.0f : 0.0f;
            float saw = 0.0f;
            if (held > 0)
            {
                saw = (float) (2.0 * phase - 1.0);
                phase += noteHz / rate;
                if (phase >= 1.0) phase -= 1.0;
            }
            for (int ch = 0; ch < 2; ++ch)
            {
                lp[ch] += a * (scratch.getSample (ch, i) * inLevel->get() - lp[ch]);
                buffer.setSample (ch, i, amp * lp[ch] + 0.5f * oscLevel->get() * saw);
            }
        }
    }

private:
    AudioParameterFloat *cutoff, *inLevel, *oscLevel;
    AudioParameterBool* needsNote;
    AudioBuffer<float> scratch;
    double rate = 44100, phase = 0;
    float noteHz = 440.0f;
    float lp[2] {};
    int held = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SidechainSynth)
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SidechainSynth(); }
