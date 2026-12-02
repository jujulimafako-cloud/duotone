#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "DuotoneDSP.h"

using APVTS = juce::AudioProcessorValueTreeState;

static const char* const knobIds[]   = { "drive2", "level2", "drive3", "level3", "lowCut", "highCut", "shape" };
static const char* const knobNames[] = { "2nd Drive", "2nd Level", "3rd Drive", "3rd Level", "Low Cut", "High Cut", "Shape" };

static APVTS::ParameterLayout createLayout()
{
    APVTS::ParameterLayout layout;
    auto addFloat = [&] (const juce::String& id, const juce::String& name,
                         juce::NormalisableRange<float> range, float def)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, range, def));
    };
    auto freq = [] (float centre)
    {
        juce::NormalisableRange<float> r (20.0f, 20000.0f, 1.0f);
        r.setSkewForCentre (centre);
        return r;
    };

    for (juce::String suffix : { "A", "B" })
    {
        const juce::NormalisableRange<float> drive (-12.0f, 24.0f, 0.1f), level (0.0f, 100.0f, 0.1f);
        const juce::NormalisableRange<float> ranges[] = { drive, level, drive, level, freq (400.0f), freq (4000.0f), freq (4000.0f) };
        const float defaults[] = { 0.0f, 25.0f, 0.0f, 15.0f, 20.0f, 20000.0f, 20000.0f };
        for (int i = 0; i < 7; ++i)
            addFloat (knobIds[i] + suffix, juce::String (knobNames[i]) + " " + suffix, ranges[i], defaults[i]);
    }
    addFloat ("mix", "Dry/Wet", { 0.0f, 100.0f, 0.1f }, 100.0f);
    addFloat ("output", "Output", { -18.0f, 18.0f, 0.1f }, 0.0f);

    for (auto [id, name, def] : { std::tuple { "midSide", "M/S Mode", false },
                                  std::tuple { "serial", "Serial", false },
                                  std::tuple { "delta", "Distortion Solo", false },
                                  std::tuple { "link", "Link A/B", true } })
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def));

    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "solo", 1 }, "Channel Solo",
                juce::StringArray { "Off", "Solo L/M", "Solo R/S" }, 0));
    return layout;
}

class DuotoneProcessor : public juce::AudioProcessor
{
public:
    DuotoneProcessor()
        : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                           .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          state (*this, nullptr, "DUOTONE", createLayout()) {}

    void prepareToPlay (double sampleRate, int blockSize) override
    {
        oversampling.initProcessing ((size_t) blockSize);
        oversampling.reset();
        engine.prepare (sampleRate * oversampling.getOversamplingFactor());
        setLatencySamples (juce::roundToInt (oversampling.getLatencyInSamples()));
    }
    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
            && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        const bool link = value ("link") > 0.5f;
        engine.a.set (channelSettings ("A"));
        engine.b.set (channelSettings (link ? "A" : "B"));

        duo::GlobalSettings g;
        g.midSide        = value ("midSide") > 0.5f;
        g.serial         = value ("serial") > 0.5f;
        g.distortionSolo = value ("delta") > 0.5f;
        g.solo           = static_cast<duo::Solo> ((int) value ("solo"));
        g.mix            = value ("mix") / 100.0;
        g.outputGain     = juce::Decibels::decibelsToGain (value ("output"));

        juce::dsp::AudioBlock<float> block (buffer);
        auto up = oversampling.processSamplesUp (block);
        auto* left  = up.getChannelPointer (0);
        auto* right = up.getChannelPointer (1);
        for (size_t i = 0; i < up.getNumSamples(); ++i)
        {
            double l = left[i], r = right[i];
            engine.process (l, r, g);
            left[i] = (float) l;
            right[i] = (float) r;
        }
        oversampling.processSamplesDown (block);
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                          { return true; }
    const juce::String getName() const override              { return "Duotone"; }
    bool acceptsMidi() const override                        { return false; }
    bool producesMidi() const override                       { return false; }
    double getTailLengthSeconds() const override             { return 0.0; }
    int getNumPrograms() override                            { return 1; }
    int getCurrentProgram() override                         { return 0; }
    void setCurrentProgram (int) override                    {}
    const juce::String getProgramName (int) override         { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& data) override
    {
        if (auto xml = state.copyState().createXml())
            copyXmlToBinary (*xml, data);
    }
    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
            if (xml->hasTagName (state.state.getType()))
                state.replaceState (juce::ValueTree::fromXml (*xml));
    }

    APVTS state;

private:
    float value (const juce::String& id) const { return state.getRawParameterValue (id)->load(); }

    duo::ChannelSettings channelSettings (const juce::String& s) const
    {
        return { value ("drive2" + s), value ("level2" + s) / 100.0,
                 value ("drive3" + s), value ("level3" + s) / 100.0,
                 value ("lowCut" + s), value ("highCut" + s), value ("shape" + s) };
    }

    duo::Engine engine;
    juce::dsp::Oversampling<float> oversampling { 2, 2, // stereo, 4x
        juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true };
};

class RackLook : public juce::LookAndFeel_V4
{
public:
    RackLook()
    {
        setColour (juce::Slider::textBoxTextColourId, juce::Colour (0xffeae6da));
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Label::textColourId, juce::Colour (0xffeae6da));
        setColour (juce::TextButton::buttonColourId, juce::Colour (0xff22252a));
        setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffc8742c));
        setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff22252a));
    }
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float start, float end, juce::Slider& slider) override
    {
        auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
        const float r = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 6.0f;
        const auto c = area.getCentre();
        const float angle = start + pos * (end - start);

        g.setColour (juce::Colour (0xffeae6da).withAlpha (0.6f));
        for (int i = 0; i <= 10; ++i)
        {
            const float t = start + (float) i / 10.0f * (end - start);
            g.drawLine ({ c.getPointOnCircumference (r + 2.0f, t), c.getPointOnCircumference (r + 5.0f, t) }, 1.0f);
        }
        const auto body = juce::Rectangle<float> (2 * r, 2 * r).withCentre (c);
        g.setGradientFill ({ juce::Colour (0xffd9dde2), body.getX(), body.getY(),
                             juce::Colour (0xff5d636b), body.getRight(), body.getBottom(), false });
        g.fillEllipse (body);
        g.setColour (juce::Colour (0xff16181b));
        g.fillEllipse (body.reduced (r * 0.22f));
        g.setColour (slider.isEnabled() ? juce::Colour (0xffffa24a) : juce::Colours::grey);
        g.drawLine ({ c.getPointOnCircumference (r * 0.25f, angle), c.getPointOnCircumference (r * 0.76f, angle) }, 3.0f);
    }
};

class DuotoneEditor : public juce::AudioProcessorEditor
{
public:
    explicit DuotoneEditor (DuotoneProcessor& p) : AudioProcessorEditor (p)
    {
        setLookAndFeel (&look);

        for (int row = 0; row < 2; ++row)
            for (int i = 0; i < 7; ++i)
                addKnob (p.state, juce::String (knobIds[i]) + (row == 0 ? "A" : "B"), knobNames[i]);
        addKnob (p.state, "mix", "Dry/Wet");
        addKnob (p.state, "output", "Output");

        const char* ids[]   = { "midSide", "serial", "delta", "link" };
        const char* names[] = { "M/S", "Serial", "Distortion Solo", "Link A/B" };
        for (int i = 0; i < 4; ++i)
        {
            auto* b = buttons.add (new juce::TextButton (names[i]));
            b->setClickingTogglesState (true);
            addAndMakeVisible (b);
            buttonLinks.add (new APVTS::ButtonAttachment (p.state, ids[i], *b));
        }
        solo.addItemList ({ "Solo: Off", "Solo L/M", "Solo R/S" }, 1);
        addAndMakeVisible (solo);
        soloLink = std::make_unique<APVTS::ComboBoxAttachment> (p.state, "solo", solo);

        buttons[3]->onStateChange = [this] { updateLink(); };
        updateLink();
        setSize (820, 440);
    }

    ~DuotoneEditor() override { setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) override
    {
        g.setGradientFill ({ juce::Colour (0xff3a4048), 0.0f, 0.0f,
                             juce::Colour (0xff1d2025), 0.0f, (float) getHeight(), false });
        g.fillAll();

        for (auto panel : { juce::Rectangle<int> (12, 54, 796, 134), juce::Rectangle<int> (12, 194, 796, 134),
                            juce::Rectangle<int> (12, 334, 796, 86) })
        {
            g.setColour (juce::Colours::black.withAlpha (0.25f));
            g.fillRoundedRectangle (panel.toFloat(), 6.0f);
            g.setColour (juce::Colours::white.withAlpha (0.18f));
            g.drawRoundedRectangle (panel.toFloat(), 6.0f, 1.0f);
        }
        for (int x : { 14, 794 })
            for (int y : { 14, 424 })
            {
                g.setColour (juce::Colour (0xffaab0b8));
                g.fillEllipse ((float) x, (float) y - 4.0f, 12.0f, 12.0f);
                g.setColour (juce::Colour (0xff30343a));
                g.drawLine ((float) x + 3.0f, (float) y + 5.0f, (float) x + 9.0f, (float) y - 1.0f, 2.0f);
            }

        g.setColour (juce::Colour (0xffeae6da));
        g.setFont (juce::Font (juce::FontOptions (24.0f, juce::Font::bold)));
        g.drawText ("DUOTONE", 40, 12, 200, 32, juce::Justification::centredLeft);
        g.setFont (juce::Font (juce::FontOptions (13.0f)));
        g.drawText ("DUAL HARMONIC SATURATOR", 500, 12, 280, 32, juce::Justification::centredRight);
        g.drawText ("A  (LEFT / MID)", 24, 60, 200, 18, juce::Justification::centredLeft);
        g.drawText ("B  (RIGHT / SIDE)", 24, 200, 200, 18, juce::Justification::centredLeft);
    }

    void resized() override
    {
        for (int row = 0; row < 2; ++row)
            for (int i = 0; i < 7; ++i)
                place (row * 7 + i, 20 + i * 112, 78 + row * 140);
        place (14, 575, 330);
        place (15, 687, 330);
        for (int i = 0; i < 4; ++i)
            buttons[i]->setBounds (20 + (i % 2) * 150, 343 + (i / 2) * 38, 140, 30);
        solo.setBounds (330, 343, 140, 30);
    }

private:
    void addKnob (APVTS& s, const juce::String& id, const juce::String& name)
    {
        auto* k = knobs.add (new juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow));
        auto* l = labels.add (new juce::Label ({}, name));
        l->setJustificationType (juce::Justification::centred);
        addAndMakeVisible (k);
        addAndMakeVisible (l);
        knobLinks.add (new APVTS::SliderAttachment (s, id, *k));
    }
    void place (int i, int x, int y)
    {
        labels[i]->setBounds (x, y, 105, 18);
        knobs[i]->setBounds (x, y + 18, 105, i < 7 * 2 ? 85 : 68);
    }
    void updateLink()
    {
        for (int i = 7; i < 14; ++i)
            knobs[i]->setEnabled (! buttons[3]->getToggleState());
    }

    RackLook look;
    juce::OwnedArray<juce::Slider> knobs;
    juce::OwnedArray<juce::Label> labels;
    juce::OwnedArray<juce::TextButton> buttons;
    juce::ComboBox solo;
    juce::OwnedArray<APVTS::SliderAttachment> knobLinks;
    juce::OwnedArray<APVTS::ButtonAttachment> buttonLinks;
    std::unique_ptr<APVTS::ComboBoxAttachment> soloLink;
};

juce::AudioProcessorEditor* DuotoneProcessor::createEditor() { return new DuotoneEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()     { return new DuotoneProcessor(); }
