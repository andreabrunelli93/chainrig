// Un pedale integrato di ChainRig come plugin AU/VST3 (per Logic e gli altri DAW).
// Il pedale è lo stesso PedalProcessor del programma; qui intorno ci sono solo le cose da studio:
// trim d'ingresso e d'uscita, mono/stereo, latenza dichiarata e una copia con più oversampling
// per i bounce offline. CHAINRIG_PEDAL_CLASS e CHAINRIG_PEDAL_HEADER (definiti da CMake) scelgono il
// pedale: ogni plugin compila solo il suo.

#if ! defined (CHAINRIG_PEDAL_CLASS) || ! defined (CHAINRIG_PEDAL_HEADER)
 #error "Pedale non definito: usa chainrig_add_pedal_plugin in CMakeLists.txt"
#endif

#include CHAINRIG_PEDAL_HEADER

using namespace juce;

namespace
{
    std::unique_ptr<PedalProcessor> createPedal()   { return std::make_unique<CHAINRIG_PEDAL_CLASS>(); }

    /** Ritardo intero per allineare le due copie (dal vivo e HQ) alla stessa latenza dichiarata. */
    struct DelayLine
    {
        void prepare (int samples)
        {
            delay = samples;
            buffer.setSize (2, jmax (1, samples), false, true, false);
            buffer.clear();
            pos = 0;
        }

        void process (AudioBuffer<float>& b, int n)
        {
            if (delay == 0)
                return;
            for (int i = 0; i < n; ++i)
            {
                for (int c = 0; c < 2; ++c)
                {
                    auto* d = buffer.getWritePointer (c);
                    auto* s = b.getWritePointer (c);
                    std::swap (d[pos], s[i]);
                }
                pos = (pos + 1) % delay;
            }
        }

        AudioBuffer<float> buffer;
        int delay = 0, pos = 0;
    };
}

//==============================================================================
/** Parametro del plugin che rimanda a una manopola/interruttore/selettore del pedale. Il valore
    vero sta nella copia "dal vivo"; la copia HQ riceve lo stesso valore. */
class PedalParameter final : public AudioProcessorParameterWithID,
                             private AudioProcessorParameter::Listener
{
public:
    PedalParameter (BuiltInParameter& liveParam, BuiltInParameter* hqParam)
        : AudioProcessorParameterWithID (ParameterID { liveParam.getParameterID(), 1 }, liveParam.getName (64)),
          live (liveParam), hq (hqParam)
    {
        live.addListener (this);
    }

    ~PedalParameter() override   { live.removeListener (this); }

    float getValue() const override                         { return live.getValue(); }
    void setValue (float v) override
    {
        live.setValue (v);
        if (hq != nullptr)
            hq->setValue (v);
    }
    float getDefaultValue() const override                  { return live.getDefaultValue(); }
    String getLabel() const override                        { return live.getLabel(); }
    String getText (float v, int length) const override     { return live.getText (v, length); }
    float getValueForText (const String& t) const override  { return live.getValueForText (t); }
    bool isBoolean() const override                         { return live.isBoolean(); }
    bool isDiscrete() const override                        { return live.isDiscrete(); }
    int getNumSteps() const override                        { return live.getNumSteps(); }

private:
    // la finestra del pedale muove la copia dal vivo: lo diciamo al DAW (automazione) e alla copia HQ
    void parameterValueChanged (int, float v) override
    {
        if (hq != nullptr)
            hq->setValue (v);
        sendValueChangedMessageToListeners (v);
    }

    void parameterGestureChanged (int, bool starting) override
    {
        if (starting) beginChangeGesture();
        else          endChangeGesture();
    }

    BuiltInParameter& live;
    BuiltInParameter* hq;
};

//==============================================================================
class PedalPlugin final : public AudioProcessor
{
public:
    PedalPlugin()
        : AudioProcessor (BusesProperties().withInput  ("Input",  AudioChannelSet::mono(),   true)
                                           .withOutput ("Output", AudioChannelSet::stereo(), true)),
          live (createPedal())
    {
        // bounce offline: un ordine di oversampling in più (fino a 8x), solo per i pedali che lo usano
        const int order = live->getInfo().oversamplingOrder;
        if (order >= 1 && order < 3)
        {
            hq = createPedal();
            hq->setOversamplingOrder (order + 1);
        }

        inputTrim = new AudioParameterFloat (ParameterID { "plugin_input", 1 }, "Input Trim",
                                             NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
                                             AudioParameterFloatAttributes().withLabel ("dB"));
        outputTrim = new AudioParameterFloat (ParameterID { "plugin_output", 1 }, "Output Trim",
                                              NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
                                              AudioParameterFloatAttributes().withLabel ("dB"));
        addParameter (inputTrim);

        const auto liveControls = live->getControls();
        const auto hqControls = hq != nullptr ? hq->getControls() : Array<BuiltInParameter*>();
        for (int i = 0; i < liveControls.size(); ++i)
            addParameter (new PedalParameter (*liveControls[i], hq != nullptr ? hqControls[i] : nullptr));

        addParameter (outputTrim);
    }

    PedalProcessor& getLivePedal()   { return *live; }
    AudioParameterFloat& getInputTrim()  { return *inputTrim; }
    AudioParameterFloat& getOutputTrim() { return *outputTrim; }

    //==============================================================================
    const String getName() const override   { return live->getInfo().name; }

    bool isBusesLayoutSupported (const BusesLayout& layout) const override
    {
        const auto in = layout.getMainInputChannelSet(), out = layout.getMainOutputChannelSet();
        const bool inOk  = in  == AudioChannelSet::mono() || in  == AudioChannelSet::stereo();
        const bool outOk = out == AudioChannelSet::mono() || out == AudioChannelSet::stereo();
        return inOk && outOk && in.size() <= out.size();   // mono, mono -> stereo, stereo
    }

    void prepareToPlay (double sampleRate, int maximumBlockSize) override
    {
        blockSize = jmax (1, maximumBlockSize);
        scratch.setSize (2, blockSize, false, true, false);

        live->setPlayConfigDetails (2, 2, sampleRate, blockSize);
        live->prepareToPlay (sampleRate, blockSize);
        int latency = live->getLatencySamples();

        if (hq != nullptr)
        {
            hq->setPlayConfigDetails (2, 2, sampleRate, blockSize);
            hq->prepareToPlay (sampleRate, blockSize);
            latency = jmax (latency, hq->getLatencySamples());
            hqDelay.prepare (latency - hq->getLatencySamples());
        }

        liveDelay.prepare (latency - live->getLatencySamples());
        setLatencySamples (latency);

        inGain.reset (sampleRate, 0.02);
        outGain.reset (sampleRate, 0.02);
        inGain.setCurrentAndTargetValue (Decibels::decibelsToGain (inputTrim->get()));
        outGain.setCurrentAndTargetValue (Decibels::decibelsToGain (outputTrim->get()));
    }

    void releaseResources() override
    {
        live->releaseResources();
        if (hq != nullptr)
            hq->releaseResources();
    }

    void processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi) override
    {
        ScopedNoDenormals noDenormals;

        const bool offline = isNonRealtime() && hq != nullptr;

        // inizio di un bounce: la copia HQ riparte da zero, senza la coda del bounce precedente
        // (fuori dal tempo reale: allocare qui va bene)
        if (offline && ! wasOffline)
        {
            hq->prepareToPlay (getSampleRate(), blockSize);
            hqDelay.buffer.clear();
        }
        wasOffline = offline;

        auto& pedal = offline ? *hq : *live;
        auto& delay = offline ? hqDelay : liveDelay;
        pedal.setPlayHead (getPlayHead());   // DD-3 prende il tempo dal DAW

        const int numIn = getTotalNumInputChannels(), numOut = getTotalNumOutputChannels();
        inGain.setTargetValue (Decibels::decibelsToGain (inputTrim->get()));
        outGain.setTargetValue (Decibels::decibelsToGain (outputTrim->get()));

        for (int start = 0; start < buffer.getNumSamples(); start += blockSize)
        {
            const int n = jmin (blockSize, buffer.getNumSamples() - start);

            // il pedale è mono: un ingresso stereo viene sommato
            auto* in = scratch.getWritePointer (0);
            if (numIn > 1)
            {
                FloatVectorOperations::copy (in, buffer.getReadPointer (0, start), n);
                FloatVectorOperations::add (in, buffer.getReadPointer (1, start), n);
                FloatVectorOperations::multiply (in, 0.5f, n);
            }
            else
            {
                FloatVectorOperations::copy (in, buffer.getReadPointer (0, start), n);
            }
            for (int i = 0; i < n; ++i)
                in[i] *= inGain.getNextValue();
            scratch.copyFrom (1, 0, scratch, 0, 0, n);

            AudioBuffer<float> view (scratch.getArrayOfWritePointers(), 2, n);
            pedal.processBlock (view, midi);
            delay.process (view, n);

            // uscita mono: solo il sinistro (nei pedali stereo L+R annullerebbe il bagnato)
            for (int i = 0; i < n; ++i)
            {
                const float g = outGain.getNextValue();
                for (int c = 0; c < numOut; ++c)
                    buffer.setSample (c, start + i, view.getSample (c, i) * g);
            }
        }
    }
    using AudioProcessor::processBlock;

    double getTailLengthSeconds() const override
    {
        const auto& category = live->getInfo().category;
        return category.containsIgnoreCase ("reverb") || category.containsIgnoreCase ("delay")
                   || category.containsIgnoreCase ("tape") ? 15.0 : 0.0;
    }

    bool acceptsMidi() const override    { return live->acceptsMidi(); }
    bool producesMidi() const override   { return false; }
    bool hasEditor() const override      { return true; }
    AudioProcessorEditor* createEditor() override;

    // preset di fabbrica del pedale (elemento PRESET): la copia dal vivo li applica, i parametri li
    // passano al DAW e alla copia HQ
    int getNumPrograms() override                               { return live->getNumPrograms(); }
    int getCurrentProgram() override                            { return live->getCurrentProgram(); }
    void setCurrentProgram (int index) override                 { live->setCurrentProgram (index); }
    const String getProgramName (int index) override            { return live->getProgramName (index); }
    void changeProgramName (int, const String&) override        {}

    // stato: quello del pedale (stesso formato dei preset di ChainRig) più i due trim
    void getStateInformation (MemoryBlock& dest) override
    {
        MemoryBlock pedalState;
        live->getStateInformation (pedalState);

        XmlElement xml ("CHAINRIG_PEDAL_PLUGIN");
        xml.setAttribute ("version", 1);
        xml.setAttribute ("input", (double) inputTrim->get());
        xml.setAttribute ("output", (double) outputTrim->get());
        xml.setAttribute ("pedal", pedalState.toBase64Encoding());
        copyXmlToBinary (xml, dest);
    }

    void setStateInformation (const void* data, int size) override
    {
        const auto xml = getXmlFromBinary (data, size);
        if (xml == nullptr || ! xml->hasTagName ("CHAINRIG_PEDAL_PLUGIN"))
            return;

        *inputTrim  = (float) xml->getDoubleAttribute ("input", 0.0);
        *outputTrim = (float) xml->getDoubleAttribute ("output", 0.0);

        MemoryBlock pedalState;
        if (pedalState.fromBase64Encoding (xml->getStringAttribute ("pedal")))
        {
            live->setStateInformation (pedalState.getData(), (int) pedalState.getSize());
            if (hq != nullptr)
                hq->setStateInformation (pedalState.getData(), (int) pedalState.getSize());
        }
        updateHostDisplay (ChangeDetails().withParameterInfoChanged (true));
    }

private:
    std::unique_ptr<PedalProcessor> live, hq;
    AudioParameterFloat* inputTrim = nullptr;
    AudioParameterFloat* outputTrim = nullptr;
    AudioBuffer<float> scratch;
    DelayLine liveDelay, hqDelay;
    SmoothedValue<float, ValueSmoothingTypes::Multiplicative> inGain { 1.0f }, outGain { 1.0f };
    int blockSize = 512;
    bool wasOffline = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PedalPlugin)
};

//==============================================================================
/** La finestra del pedale (la stessa di ChainRig) con sopra una striscia con i trim. */
class PedalPluginEditor final : public AudioProcessorEditor
{
public:
    explicit PedalPluginEditor (PedalPlugin& p)
        : AudioProcessorEditor (p), plugin (p),
          inAttachment (p.getInputTrim(), inSlider),
          outAttachment (p.getOutputTrim(), outSlider)
    {
        pedalEditor.reset (p.getLivePedal().createEditorAndMakeActive());
        addAndMakeVisible (*pedalEditor);

        for (auto* s : { &inSlider, &outSlider })
        {
            s->setSliderStyle (Slider::LinearHorizontal);
            s->setTextBoxStyle (Slider::TextBoxRight, false, 64, 20);
            s->setTextValueSuffix (" dB");
            s->setDoubleClickReturnValue (true, 0.0);
            s->setColour (Slider::trackColourId, Colour (0xffe0a040));
            s->setColour (Slider::thumbColourId, Colour (0xfff0ece2));
            s->setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
            addAndMakeVisible (*s);
        }
        for (auto* l : { &inLabel, &outLabel })
        {
            l->setFont (FontOptions (13.0f, Font::bold));
            l->setColour (Label::textColourId, Colour (0xffb8b4ab));
            addAndMakeVisible (*l);
        }
        inLabel.setText ("IN", dontSendNotification);
        outLabel.setText ("OUT", dontSendNotification);

        setSize (pedalEditor->getWidth(), pedalEditor->getHeight() + stripHeight);
    }

    ~PedalPluginEditor() override
    {
        // JUCE vuole che chi ospita l'editor lo dica al processore prima di cancellarlo
        plugin.getLivePedal().editorBeingDeleted (pedalEditor.get());
        pedalEditor.reset();
    }

    void paint (Graphics& g) override
    {
        g.fillAll (Colour (0xff1c1d20));
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto strip = r.removeFromTop (stripHeight).reduced (8, 6);
        pedalEditor->setBounds (r);

        auto left = strip.removeFromLeft (strip.getWidth() / 2).withTrimmedRight (6);
        inLabel.setBounds (left.removeFromLeft (34));
        inSlider.setBounds (left);
        strip.removeFromLeft (6);
        outLabel.setBounds (strip.removeFromLeft (40));
        outSlider.setBounds (strip);
    }

private:
    static constexpr int stripHeight = 40;

    PedalPlugin& plugin;
    std::unique_ptr<AudioProcessorEditor> pedalEditor;
    Slider inSlider, outSlider;
    Label inLabel, outLabel;
    SliderParameterAttachment inAttachment, outAttachment;
};

AudioProcessorEditor* PedalPlugin::createEditor()   { return new PedalPluginEditor (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter()   { return new PedalPlugin(); }
