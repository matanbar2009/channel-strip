#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

using APVTS  = juce::AudioProcessorValueTreeState;
using Coefs  = juce::dsp::IIR::ArrayCoefficients<float>;
using Filter = juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>>;

struct P { const char* id; const char* name; float lo, hi, def, centre; int col; };
static const P specs[] = {
    {"hpf","HPF Hz",16,350,16,80,0},        {"lpf","LPF Hz",3000,22000,22000,9000,0},
    {"highG","HF dB",-15,15,0,0,1},         {"highF","HF Hz",1500,16000,8000,6000,1},
    {"lowG","LF dB",-15,15,0,0,1},          {"lowF","LF Hz",30,450,100,120,1},
    {"hmG","HMF dB",-15,15,0,0,2},          {"hmF","HMF Hz",600,7000,3000,2500,2},  {"hmQ","HMF Q",0.5f,2.5f,1,0,2},
    {"midG","LMF dB",-15,15,0,0,3},         {"midF","LMF Hz",200,2500,600,700,3},   {"midQ","LMF Q",0.5f,2.5f,1,0,3},
    {"thr","Threshold",-40,10,0,0,4},       {"ratio","Ratio",1,20,4,4,4},           {"att","Attack ms",0.1f,30,10,5,4},
    {"rel","Release ms",100,4000,400,600,4},{"makeup","Makeup dB",0,20,0,0,4},
    {"drive","Drive dB",0,24,4,0,5},        {"tone","Tone Hz",4000,20000,18000,10000,5}, {"out","Output dB",-24,24,0,0,5}
};

static APVTS::ParameterLayout createLayout()
{
    APVTS::ParameterLayout l;
    for (auto& p : specs)
    {
        juce::NormalisableRange<float> r (p.lo, p.hi, 0.01f);
        if (p.centre > 0.0f) r.setSkewForCentre (p.centre);
        l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { p.id, 1 }, p.name, r, p.def));
    }
    return l;
}

// Original look: midnight blue panel with copper knobs
struct Look : juce::LookAndFeel_V4
{
    Look()
    {
        setColour (juce::Slider::textBoxTextColourId, juce::Colour (0xffe8e2d6));
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Label::textColourId, juce::Colour (0xffe8e2d6));
    }
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float start, float end, juce::Slider&) override
    {
        auto c = juce::Rectangle<int> (x, y, w, h).toFloat().getCentre();
        const float r = juce::jmin (w, h) * 0.4f, angle = start + pos * (end - start);
        g.setGradientFill ({ juce::Colour (0xffd99a6c), c.x - r, c.y - r, juce::Colour (0xff6e3f27), c.x + r, c.y + r, false });
        g.fillEllipse (c.x - r, c.y - r, 2 * r, 2 * r);
        g.setColour (juce::Colours::white);
        g.drawLine ({ c.getPointOnCircumference (r * 0.35f, angle), c.getPointOnCircumference (r * 0.95f, angle) }, 2.5f);
    }
};

class Editor : public juce::AudioProcessorEditor
{
public:
    Editor (juce::AudioProcessor& proc, APVTS& state) : AudioProcessorEditor (proc)
    {
        setLookAndFeel (&look);
        for (auto& p : specs)
        {
            auto* k = knobs.add (new juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow));
            auto* t = names.add (new juce::Label ({}, p.name));
            t->setJustificationType (juce::Justification::centred);
            addAndMakeVisible (k); addAndMakeVisible (t);
            links.add (new APVTS::SliderAttachment (state, p.id, *k));
            k->setDoubleClickReturnValue (true, p.def);
        }
        setSize (660, 570);
    }
    ~Editor() override { setLookAndFeel (nullptr); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff17212f));
        const char* heads[] = { "FILTERS", "HIGH / LOW", "HIGH MID", "LOW MID", "DYNAMICS", "TAPE" };
        for (int i = 0; i < 6; ++i)
        {
            g.setColour (juce::Colour (0xff223044));
            g.fillRoundedRectangle (i * 110 + 4.0f, 8.0f, 102.0f, 554.0f, 8.0f);
            g.setColour (juce::Colour (0xffd99a6c));
            g.drawText (heads[i], i * 110, 16, 110, 24, juce::Justification::centred);
        }
    }
    void resized() override
    {
        int row[6] = {};
        for (int i = 0; i < knobs.size(); ++i)
        {
            const int col = specs[i].col, y = 48 + 102 * row[col]++;
            names[i]->setBounds (col * 110 + 5, y, 100, 18);
            knobs[i]->setBounds (col * 110 + 15, y + 18, 80, 80);
        }
    }
private:
    Look look;
    juce::OwnedArray<juce::Slider> knobs;
    juce::OwnedArray<juce::Label> names;
    juce::OwnedArray<APVTS::SliderAttachment> links;
};

class ChannelStrip : public juce::AudioProcessor
{
public:
    ChannelStrip() : AudioProcessor (BusesProperties()
                         .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                         .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
                     params (*this, nullptr, "PARAMS", createLayout()) {}

    void prepareToPlay (double sampleRate, int blockSize) override
    {
        sr = sampleRate;
        juce::dsp::ProcessSpec spec { sr, (juce::uint32) blockSize, 2 };
        for (auto* f : { &hp1, &hp2, &lp, &low, &mid, &hm, &high, &tone, &dc }) f->prepare (spec);
        os.initProcessing ((size_t) blockSize);
        os.reset();
        setLatencySamples (juce::roundToInt (os.getLatencyInSamples()));
        env = ms = 0.0f;
        updateFilters();
    }
    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& b) const override
    {
        auto out = b.getMainOutputChannelSet();
        return out == b.getMainInputChannelSet()
            && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        updateFilters();

        juce::dsp::AudioBlock<float> block (buffer);
        juce::dsp::ProcessContextReplacing<float> ctx (block);

        // 1. EQ
        hp1.process (ctx); hp2.process (ctx); lp.process (ctx);
        low.process (ctx); mid.process (ctx); hm.process (ctx); high.process (ctx);

        // 2. Compressor (stereo linked, peak detector)
        const float thr = get ("thr"), slope = 1.0f - 1.0f / get ("ratio"), makeup = get ("makeup");
        const float att = std::exp (-1.0f / (0.001f * get ("att") * (float) sr));
        const float rel = std::exp (-1.0f / (0.001f * get ("rel") * (float) sr));
        const int channels = buffer.getNumChannels();
        const float rms = std::exp (-1.0f / (0.005f * (float) sr));

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            float power = 0.0f;
            for (int c = 0; c < channels; ++c)
                power = juce::jmax (power, juce::square (buffer.getSample (c, i)));
            ms = rms * ms + (1.0f - rms) * power;

            const float x = 10.0f * std::log10 (ms + 1.0e-12f) - thr;
            const float over = x > 3.0f ? x : (x < -3.0f ? 0.0f : (x + 3.0f) * (x + 3.0f) / 12.0f);
            const float target = over * slope;                     // gain reduction in dB
            const float k = target > env ? att : rel;
            env = k * env + (1.0f - k) * target;

            const float g = juce::Decibels::decibelsToGain (makeup - env);
            for (int c = 0; c < channels; ++c)
                buffer.setSample (c, i, buffer.getSample (c, i) * g);
        }

        // 3. Tape saturation, 4x oversampled, slightly asymmetric
        const float drive = juce::Decibels::decibelsToGain (get ("drive"));
        const float bias = 0.1f, offset = std::tanh (bias);
        const float norm = 1.0f / (drive * (1.0f - offset * offset)); // unity gain at low levels

        auto up = os.processSamplesUp (block);
        for (size_t c = 0; c < up.getNumChannels(); ++c)
        {
            auto* d = up.getChannelPointer (c);
            for (size_t i = 0; i < up.getNumSamples(); ++i)
                d[i] = (std::tanh (drive * d[i] + bias) - offset) * norm;
        }
        os.processSamplesDown (block);

        dc.process (ctx);
        tone.process (ctx);
        buffer.applyGain (juce::Decibels::decibelsToGain (get ("out")));
    }

    juce::AudioProcessorEditor* createEditor() override { return new Editor (*this, params); }
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Channel Strip"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& data) override
    {
        if (auto xml = params.copyState().createXml()) copyXmlToBinary (*xml, data);
    }
    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size)) params.replaceState (juce::ValueTree::fromXml (*xml));
    }

private:
    float get (const char* id) const { return params.getRawParameterValue (id)->load(); }

    void updateFilters()
    {
        const float top = (float) sr * 0.45f;
        auto gain = [this] (const char* id) { return juce::Decibels::decibelsToGain (get (id)); };
        *low.state  = Coefs::makeLowShelf   (sr, get ("lowF"), 0.707f, gain ("lowG"));
        // bells get narrower as boost or cut increases
        auto q = [this] (const char* qid, const char* gid) { return get (qid) * (1.0f + std::abs (get (gid)) / 15.0f); };
        *mid.state  = Coefs::makePeakFilter (sr, get ("midF"), q ("midQ", "midG"), gain ("midG"));
        *hm.state   = Coefs::makePeakFilter (sr, get ("hmF"), q ("hmQ", "hmG"), gain ("hmG"));
        *hp1.state  = Coefs::makeFirstOrderHighPass (sr, get ("hpf"));
        *hp2.state  = Coefs::makeHighPass   (sr, get ("hpf"), 1.0f);
        *lp.state   = Coefs::makeLowPass    (sr, juce::jmin (get ("lpf"), top));
        *high.state = Coefs::makeHighShelf  (sr, juce::jmin (get ("highF"), top), 0.707f, gain ("highG"));
        *tone.state = Coefs::makeLowPass    (sr, juce::jmin (get ("tone"), top));
        *dc.state   = Coefs::makeHighPass   (sr, 10.0f);
    }

    APVTS params;
    Filter hp1, hp2, lp, low, mid, hm, high, tone, dc;
    juce::dsp::Oversampling<float> os { 2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true };
    double sr = 44100.0;
    float env = 0.0f, ms = 0.0f;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ChannelStrip(); }
