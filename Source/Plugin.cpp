#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
using namespace juce;
using APVTS = AudioProcessorValueTreeState;

static const StringArray waves {"Sine","Saw","Square","Triangle","Noise"};

static APVTS::ParameterLayout layout() {
    APVTS::ParameterLayout l;
    auto f = [&](String id, String n, float lo, float hi, float def, float skew = 1.f) {
        l.add(std::make_unique<AudioParameterFloat>(ParameterID{id,1}, n, NormalisableRange<float>(lo,hi,0.f,skew), def)); };
    for (String p : {"a","b"}) {
        String n = p.toUpperCase() + " ";
        l.add(std::make_unique<AudioParameterBool>(ParameterID{p+"on",1}, n+"On", p=="a"));
        l.add(std::make_unique<AudioParameterChoice>(ParameterID{p+"wave",1}, n+"Wave", waves, 1));
        f(p+"level",n+"Level",0,1,0.6f); f(p+"pan",n+"Pan",-1,1,0);
        f(p+"oct",n+"Octave",-2,2,0);    f(p+"tune",n+"Tune",-12,12,0);
        f(p+"cut",n+"Cutoff",30,18000,6000,0.3f); f(p+"res",n+"Reso",0.3f,8,0.7f,0.5f);
    }
    f("att","Attack",0.002f,5,0.01f,0.35f); f("dec","Decay",0.01f,5,0.3f,0.35f);
    f("sus","Sustain",0,1,0.7f);            f("rel","Release",0.01f,8,0.4f,0.35f);
    f("l1rate","LFO1 Rate",0.05f,20,1,0.4f); f("l1depth","LFO1 Filter",0,1,0);
    f("l2rate","LFO2 Rate",0.05f,20,5,0.4f); f("l2depth","LFO2 Pitch",0,1,0);
    f("chorus","Chorus",0,1,0); f("delay","Delay",0,1,0); f("reverb","Reverb",0,1,0.2f);
    f("gain","Master",0,1,0.6f);
    return l;
}

struct Sound : SynthesiserSound {
    bool appliesToNote(int) override { return true; }
    bool appliesToChannel(int) override { return true; }
};

struct Voice : SynthesiserVoice {
    APVTS& s; ADSR env; Random rng;
    dsp::StateVariableTPTFilter<float> filt[2];
    double phase[2]{}, l1 = 0, l2 = 0;
    float vel = 0, bend = 0, wheel = 0; int note = 60;
    Voice(APVTS& v) : s(v) {}
    float get(const String& id) const { return s.getRawParameterValue(id)->load(); }
    void prepare(double sr) {
        for (auto& x : filt) x.prepare({sr, 512u, 1u});
        env.setSampleRate(sr);
    }
    bool canPlaySound(SynthesiserSound* x) override { return dynamic_cast<Sound*>(x) != nullptr; }
    void startNote(int n, float v, SynthesiserSound*, int pw) override {
        note = n; vel = v; pitchWheelMoved(pw);
        phase[0] = phase[1] = l1 = l2 = 0;
        for (auto& x : filt) x.reset();
        env.setParameters({get("att"), get("dec"), get("sus"), get("rel")});
        env.noteOn();
    }
    void stopNote(float, bool tail) override {
        if (tail) env.noteOff(); else { env.reset(); clearCurrentNote(); }
    }
    void pitchWheelMoved(int v) override { bend = (v - 8192) / 8192.f * 2.f; }
    void controllerMoved(int c, int v) override { if (c == 1) wheel = v / 127.f; }
    static double blep(double t, double dt) {
        if (t < dt) { t /= dt; return t + t - t * t - 1; }
        if (t > 1 - dt) { t = (t - 1) / dt; return t * t + t + t + 1; }
        return 0;
    }
    float osc(int w, double p, double dt) {
        switch (w) {
            case 0: return (float) std::sin(p * MathConstants<double>::twoPi);
            case 1: return (float) (2 * p - 1 - blep(p, dt));
            case 2: return (float) ((p < 0.5 ? 1 : -1) + blep(p, dt) - blep(std::fmod(p + 0.5, 1.0), dt));
            case 3: return (float) (1 - 4 * std::abs(p - 0.5));
            default: return rng.nextFloat() * 2 - 1;
        }
    }
    void renderNextBlock(AudioBuffer<float>& out, int start, int num) override {
        if (!isVoiceActive()) return;
        const double sr = getSampleRate();
        struct L { bool on; int w; float level, gl, gr, semi, cut; } ly[2];
        for (int i = 0; i < 2; ++i) {
            String p = i ? "b" : "a";
            float a = (get(p+"pan") + 1) * MathConstants<float>::pi / 4;
            ly[i] = { get(p+"on") > 0.5f, (int) get(p+"wave"), get(p+"level"), std::cos(a), std::sin(a),
                      12 * std::round(get(p+"oct")) + get(p+"tune"), get(p+"cut") };
            filt[i].setResonance(get(p+"res"));
        }
        env.setParameters({get("att"), get("dec"), get("sus"), get("rel")});
        const float r1 = get("l1rate"), d1 = get("l1depth"), r2 = get("l2rate"), d2 = get("l2depth");
        for (int n = start; n < start + num; ++n) {
            const float m1 = (float) std::sin(l1 * MathConstants<double>::twoPi);
            const float vib = (float) std::sin(l2 * MathConstants<double>::twoPi) * jmin(1.f, d2 + wheel);
            l1 = std::fmod(l1 + r1 / sr, 1.0); l2 = std::fmod(l2 + r2 / sr, 1.0);
            const float e = env.getNextSample() * vel * 0.25f;
            for (int i = 0; i < 2; ++i) {
                if (!ly[i].on) continue;
                const double hz = 440.0 * std::pow(2.0, (note - 69 + ly[i].semi + bend + vib) / 12.0);
                const double dt = jmin(0.45, hz / sr);
                filt[i].setCutoffFrequency(jlimit(20.f, (float) (sr * 0.45), ly[i].cut * std::pow(2.f, m1 * d1 * 3)));
                const float x = filt[i].processSample(0, osc(ly[i].w, phase[i], dt)) * e * ly[i].level;
                phase[i] = std::fmod(phase[i] + dt, 1.0);
                out.addSample(0, n, x * ly[i].gl);
                out.addSample(1, n, x * ly[i].gr);
            }
            if (!env.isActive()) { clearCurrentNote(); break; }
        }
    }
};

struct Preset { const char* name; std::vector<std::pair<const char*, float>> v; };
static const std::vector<Preset> factory {
    {"Init", {}},
    {"Dark Horizon", {{"bon",1},{"bwave",2},{"boct",-1},{"acut",1800},{"bcut",900},{"att",1.2f},{"rel",3},{"l1rate",0.15f},{"l1depth",0.3f},{"reverb",0.6f},{"chorus",0.4f}}},
    {"Deep Bass", {{"awave",2},{"aoct",-2},{"acut",400},{"ares",1.5f},{"sus",0.8f},{"rel",0.1f},{"reverb",0}}},
    {"Glass Pluck", {{"awave",3},{"sus",0},{"dec",0.4f},{"delay",0.45f},{"reverb",0.4f}}},
    {"Solar Lead", {{"bon",1},{"btune",0.12f},{"l2depth",0.15f},{"delay",0.3f}}},
    {"Orbit Pad", {{"bon",1},{"bwave",3},{"boct",1},{"att",2},{"rel",4},{"acut",2500},{"chorus",0.7f},{"reverb",0.7f}}},
    {"Cosmic Wind", {{"awave",4},{"acut",900},{"ares",5},{"att",1.5f},{"rel",3},{"l1rate",0.2f},{"l1depth",0.6f},{"reverb",0.8f}}}
};

class Proc : public AudioProcessor {
public:
    APVTS s; MidiKeyboardState keys; Synthesiser synth;
    dsp::Chorus<float> chorus; dsp::Reverb reverb;
    dsp::DelayLine<float> delay {384000}; int dlen = 1;
    Proc() : AudioProcessor(BusesProperties().withOutput("Out", AudioChannelSet::stereo())), s(*this, nullptr, "STATE", layout()) {
        for (int i = 0; i < 16; ++i) synth.addVoice(new Voice(s));
        synth.addSound(new Sound());
    }
    float get(const char* id) const { return s.getRawParameterValue(id)->load(); }
    void set(const String& id, float v) {
        if (auto* p = s.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(v));
    }
    void reset0() { for (auto* p : getParameters()) p->setValueNotifyingHost(p->getDefaultValue()); }
    void loadFactory(int i) { reset0(); for (auto& kv : factory[(size_t) i].v) set(kv.first, kv.second); }
    void randomise() {
        auto& r = Random::getSystemRandom();
        for (auto* p : getParameters())
            if (auto* rp = dynamic_cast<RangedAudioParameter*>(p))
                if (rp->paramID != "gain") rp->setValueNotifyingHost(r.nextFloat());
        set("aon", 1); set("att", r.nextFloat()); set("sus", 0.3f + 0.7f * r.nextFloat());
        set("acut", 500.f + r.nextFloat() * 8000.f); set("bcut", 500.f + r.nextFloat() * 8000.f);
        set("alevel", 0.6f); set("atune", 0); set("btune", r.nextFloat() * 0.2f);
    }
    void prepareToPlay(double sr, int block) override {
        synth.setCurrentPlaybackSampleRate(sr);
        for (int i = 0; i < synth.getNumVoices(); ++i) static_cast<Voice*>(synth.getVoice(i))->prepare(sr);
        dsp::ProcessSpec spec {sr, (uint32) block, 2u};
        chorus.prepare(spec); reverb.prepare(spec); delay.prepare(spec);
        dlen = jmin(383999, (int) (sr * 0.375)); delay.setDelay((float) dlen);
    }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& b) const override { return b.getMainOutputChannelSet() == AudioChannelSet::stereo(); }
    void processBlock(AudioBuffer<float>& b, MidiBuffer& midi) override {
        ScopedNoDenormals nd; b.clear();
        keys.processNextMidiBuffer(midi, 0, b.getNumSamples(), true);
        synth.renderNextBlock(b, midi, 0, b.getNumSamples());
        dsp::AudioBlock<float> block(b); dsp::ProcessContextReplacing<float> ctx(block);
        chorus.setMix(get("chorus") * 0.5f); chorus.setRate(0.8f); chorus.setDepth(0.3f);
        chorus.process(ctx);
        const float dm = get("delay");
        for (int c = 0; c < 2; ++c) {
            auto* d = b.getWritePointer(c);
            for (int n = 0; n < b.getNumSamples(); ++n) {
                const float y = delay.popSample(c);
                delay.pushSample(c, d[n] + y * 0.45f);
                d[n] += y * dm;
            }
        }
        Reverb::Parameters rp; rp.roomSize = 0.8f; rp.wetLevel = get("reverb") * 0.4f; rp.dryLevel = 0.7f;
        reverb.setParameters(rp); reverb.process(ctx);
        b.applyGain(get("gain"));
        for (int c = 0; c < 2; ++c) FloatVectorOperations::clip(b.getWritePointer(c), b.getReadPointer(c), -1.f, 1.f, b.getNumSamples());
    }
    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 8; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override { return {}; }
    void changeProgramName(int, const String&) override {}
    void getStateInformation(MemoryBlock& m) override { if (auto x = s.copyState().createXml()) copyXmlToBinary(*x, m); }
    void setStateInformation(const void* d, int n) override {
        if (auto x = getXmlFromBinary(d, n)) if (x->hasTagName("STATE")) s.replaceState(ValueTree::fromXml(*x));
    }
};

class Editor : public AudioProcessorEditor {
    Proc& proc;
    OwnedArray<Slider> knobs; OwnedArray<Label> names; OwnedArray<ComboBox> combos; OwnedArray<ToggleButton> toggles;
    OwnedArray<APVTS::SliderAttachment> sa; OwnedArray<APVTS::ComboBoxAttachment> ca; OwnedArray<APVTS::ButtonAttachment> ba;
    ComboBox presets; TextButton random {"Generar"}, save {"Guardar"}, load {"Cargar"};
    MidiKeyboardComponent kb; std::unique_ptr<FileChooser> fc;
    void knob(const String& id, const String& text, int x, int y) {
        auto* k = knobs.add(new Slider(Slider::RotaryHorizontalVerticalDrag, Slider::NoTextBox));
        k->setColour(Slider::rotarySliderFillColourId, Colour(0xff1fa8ff));
        k->setColour(Slider::thumbColourId, Colours::white);
        k->setPopupDisplayEnabled(true, true, this);
        addAndMakeVisible(k); k->setBounds(x, y, 60, 55);
        sa.add(new APVTS::SliderAttachment(proc.s, id, *k));
        auto* l = names.add(new Label({}, text)); l->setJustificationType(Justification::centred);
        addAndMakeVisible(l); l->setBounds(x - 5, y + 55, 70, 18);
    }
public:
    Editor(Proc& p) : AudioProcessorEditor(p), proc(p), kb(p.keys, MidiKeyboardComponent::horizontalKeyboard) {
        setSize(960, 640);
        for (int i = 0; i < 2; ++i) {
            String id = i ? "b" : "a"; int y = 70 + i * 180;
            auto* t = toggles.add(new ToggleButton("LAYER " + id.toUpperCase()));
            addAndMakeVisible(t); t->setBounds(20, y, 100, 24);
            ba.add(new APVTS::ButtonAttachment(proc.s, id + "on", *t));
            auto* c = combos.add(new ComboBox()); c->addItemList(waves, 1);
            addAndMakeVisible(c); c->setBounds(125, y, 120, 24);
            ca.add(new APVTS::ComboBoxAttachment(proc.s, id + "wave", *c));
            const char* ids[] {"level","pan","oct","tune","cut","res"};
            const char* tx[] {"Volumen","Pan","Octava","Tono","Filtro","Reso"};
            for (int k = 0; k < 6; ++k) knob(id + ids[k], tx[k], 20 + (k % 3) * 80, y + 30 + (k / 3) * 72);
        }
        const char* ids[] {"att","dec","sus","rel","l1rate","l1depth","l2rate","l2depth","chorus","delay","reverb","gain"};
        const char* tx[] {"Attack","Decay","Sustain","Release","LFO1 vel.","Filtro","LFO2 vel.","Vibrato","Chorus","Delay","Reverb","Master"};
        for (int k = 0; k < 12; ++k) knob(ids[k], tx[k], 290 + (k % 8) * 82, 380 + (k / 8) * 76);
        for (int i = 0; i < (int) factory.size(); ++i) presets.addItem(factory[(size_t) i].name, i + 1);
        presets.setTextWhenNothingSelected("Presets");
        presets.onChange = [this] { if (presets.getSelectedId() > 0) proc.loadFactory(presets.getSelectedId() - 1); };
        random.onClick = [this] { proc.randomise(); };
        save.onClick = [this] {
            fc = std::make_unique<FileChooser>("Guardar preset", File(), "*.nhp");
            fc->launchAsync(FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting, [this](const FileChooser& c) {
                auto f = c.getResult(); if (f == File()) return;
                if (auto x = proc.s.copyState().createXml()) x->writeTo(f.withFileExtension("nhp"));
            });
        };
        load.onClick = [this] {
            fc = std::make_unique<FileChooser>("Cargar preset", File(), "*.nhp");
            fc->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this](const FileChooser& c) {
                if (auto x = parseXML(c.getResult())) if (x->hasTagName("STATE")) proc.s.replaceState(ValueTree::fromXml(*x));
            });
        };
        Component* top[] {&presets, &random, &save, &load, &kb};
        for (auto* c : top) addAndMakeVisible(c);
        presets.setBounds(380, 20, 220, 28); random.setBounds(610, 20, 90, 28);
        save.setBounds(710, 20, 90, 28); load.setBounds(810, 20, 90, 28);
        kb.setBounds(20, 540, 920, 90); kb.setAvailableRange(24, 96);
    }
    void paint(Graphics& g) override {
        g.fillAll(Colour(0xff05080f));
        g.setColour(Colours::white); g.setFont(FontOptions(28.f));
        g.drawText("NOVA HORIZON", 20, 15, 320, 36, Justification::centredLeft);
        Graphics::ScopedSaveState save_(g); g.reduceClipRegion(285, 65, 655, 300);
        g.setGradientFill(ColourGradient(Colour(0xff1fa8ff), 612, 120, Colour(0xff05080f), 612, 340, false));
        g.fillEllipse(312, 120, 600, 600);
        g.setColour(Colour(0xff0a1428)); g.fillEllipse(315, 128, 594, 594);
        Random r(7); g.setColour(Colours::white.withAlpha(0.5f));
        for (int i = 0; i < 90; ++i) g.fillEllipse(285 + r.nextFloat() * 655, 65 + r.nextFloat() * 150, 1.5f, 1.5f);
    }
};
AudioProcessorEditor* Proc::createEditor() { return new Editor(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
