#include "Engine.h"
#include "Pedals/Expression.h"
#include "Pedals/MidiKeyboard.h"
#include "PluginScanner.h"
#include "Paths.h"
#include "BuiltIns.h"
#include "NamProcessor.h"
#include "Pedals/PedalProcessor.h"

using namespace juce;

namespace
{
    constexpr const char* presetExtension = ".chainrig";
    constexpr const char* setlistExtension = ".chainset";

    const char* defaultButtonLabels[Engine::numChains][Engine::numButtons] = { { "BOOST", "DRIVE", "DELAY", "FX" },
                                                                               { "DOUBLE", "DELAY", "REVERB", "FX" } };

    /** Etichetta predefinita del pedale (indice globale). */
    const char* defaultButtonLabel (int index)
    {
        return defaultButtonLabels[Engine::chainOfButton (index)][index % Engine::numButtons];
    }
}

//==============================================================================
//==============================================================================
namespace
{
    constexpr double tailHoldSeconds = 9.0, tailFadeSeconds = 3.0;
    constexpr int maxTails = 4;   // cambi preset molto rapidi: le code più vecchie lasciano il posto
}

struct Engine::TailFader final : public AudioProcessor
{
    TailFader() : AudioProcessor (BusesProperties().withInput  ("In",  AudioChannelSet::stereo(), true)
                                                     .withOutput ("Out", AudioChannelSet::stereo(), true)) {}

    void prepareToPlay (double sr, int) override
    {
        holdSamples = (int64) (sr * tailHoldSeconds);
        fadeSamples = jmax ((int64) 1, (int64) (sr * tailFadeSeconds));
    }

    void processBlock (AudioBuffer<float>& buffer, MidiBuffer&) override
    {
        const int n = buffer.getNumSamples();

        // guadagno all'inizio e alla fine del blocco: piatto, poi rampa lineare fino a zero
        const auto gainAt = [this] (int64 pos)
        {
            if (pos <= holdSamples) return 1.0f;
            return jmax (0.0f, 1.0f - (float) (pos - holdSamples) / (float) fadeSamples);
        };

        const float g0 = gainAt (position), g1 = gainAt (position + n);
        position += n;

        if (exactlyEqual (g0, 1.0f) && exactlyEqual (g1, 1.0f))
            return;

        if (exactlyEqual (g0, 0.0f) && exactlyEqual (g1, 0.0f))
            buffer.clear();
        else
            buffer.applyGainRamp (0, n, g0, g1);
    }

    const String getName() const override                        { return "Tail fader"; }
    void releaseResources() override                             {}
    double getTailLengthSeconds() const override                 { return 0.0; }
    bool acceptsMidi() const override                            { return false; }
    bool producesMidi() const override                           { return false; }
    AudioProcessorEditor* createEditor() override                { return nullptr; }
    bool hasEditor() const override                              { return false; }
    int getNumPrograms() override                                { return 1; }
    int getCurrentProgram() override                             { return 0; }
    void setCurrentProgram (int) override                        {}
    const String getProgramName (int) override                   { return {}; }
    void changeProgramName (int, const String&) override         {}
    void getStateInformation (MemoryBlock&) override             {}
    void setStateInformation (const void*, int) override         {}

private:
    int64 position = 0, holdSamples = 0, fadeSamples = 1;   // solo thread audio (dopo prepareToPlay)
};

//==============================================================================
struct Engine::MonoBypassFix final : public AudioProcessor
{
    MonoBypassFix() : AudioProcessor (BusesProperties().withInput  ("In",  AudioChannelSet::stereo(), true)
                                                        .withOutput ("Out", AudioChannelSet::stereo(), true)) {}

    std::atomic<bool> slotBypassed { false };

    void processBlock (AudioBuffer<float>& buffer, MidiBuffer&) override
    {
        if (slotBypassed.load() && buffer.getNumChannels() >= 2)
            buffer.copyFrom (1, 0, buffer, 0, 0, buffer.getNumSamples());
    }

    const String getName() const override                        { return "Mono bypass fix"; }
    void prepareToPlay (double, int) override                    {}
    void releaseResources() override                             {}
    double getTailLengthSeconds() const override                 { return 0.0; }
    bool acceptsMidi() const override                            { return false; }
    bool producesMidi() const override                           { return false; }
    AudioProcessorEditor* createEditor() override                { return nullptr; }
    bool hasEditor() const override                              { return false; }
    int getNumPrograms() override                                { return 1; }
    int getCurrentProgram() override                             { return 0; }
    void setCurrentProgram (int) override                        {}
    const String getProgramName (int) override                   { return {}; }
    void changeProgramName (int, const String&) override         {}
    void getStateInformation (MemoryBlock&) override             {}
    void setStateInformation (const void*, int) override         {}
};

//==============================================================================
namespace
{
    constexpr double chainFadeOutMs = 8.0, chainFadeInMs = 30.0;
    constexpr int chainSilentBlocks = 2;   // dopo graph.rebuild(): il thread audio passa alla catena nuova al blocco dopo
}

struct Engine::ChainFader final : public AudioProcessor
{
    ChainFader() : AudioProcessor (BusesProperties().withInput  ("In",  AudioChannelSet::stereo(), true)
                                                     .withOutput ("Out", AudioChannelSet::stereo(), true)) {}

    /** Thread dell'interfaccia: abbassa; isSilent() dice quando è arrivato a zero. */
    void fadeOut()
    {
        silent = false;
        wantOut = true;
    }

    /** Thread dell'interfaccia, dopo lo scambio: resta muto per qualche blocco, poi rialza. */
    void fadeIn()
    {
        silentBlocks = chainSilentBlocks;
        wantOut = false;
    }

    bool isSilent() const   { return silent.load(); }

    /** Interfaccia: picco dall'ultima lettura (dopo la dissolvenza). */
    float takePeak()        { return peak.exchange (0.0f); }

    void prepareToPlay (double sr, int) override
    {
        outStep = (float) (1.0 / jmax (1.0, sr * chainFadeOutMs / 1000.0));
        inStep  = (float) (1.0 / jmax (1.0, sr * chainFadeInMs  / 1000.0));
    }

    void processBlock (AudioBuffer<float>& buffer, MidiBuffer&) override
    {
        const int n = buffer.getNumSamples();
        float target = 1.0f;

        if (wantOut.load())
            target = 0.0f;
        else if (silentBlocks.load() > 0)
        {
            --silentBlocks;
            target = 0.0f;
        }

        const float start = gain;

        if (target < gain)  gain = jmax (0.0f, gain - outStep * (float) n);
        else                gain = jmin (1.0f, gain + inStep  * (float) n);

        if (! (exactlyEqual (start, 1.0f) && exactlyEqual (gain, 1.0f)))
        {
            if (exactlyEqual (start, 0.0f) && exactlyEqual (gain, 0.0f))
                buffer.clear();
            else
                buffer.applyGainRamp (0, n, start, gain);
        }

        silent = wantOut.load() && exactlyEqual (gain, 0.0f);

        float blockPeak = 0.0f;
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            blockPeak = jmax (blockPeak, buffer.getMagnitude (ch, 0, n));

        float current = peak.load();
        while (blockPeak > current && ! peak.compare_exchange_weak (current, blockPeak)) {}
    }

    const String getName() const override                        { return "Chain fader"; }
    void releaseResources() override                             {}
    double getTailLengthSeconds() const override                 { return 0.0; }
    bool acceptsMidi() const override                            { return false; }
    bool producesMidi() const override                           { return false; }
    AudioProcessorEditor* createEditor() override                { return nullptr; }
    bool hasEditor() const override                              { return false; }
    int getNumPrograms() override                                { return 1; }
    int getCurrentProgram() override                             { return 0; }
    void setCurrentProgram (int) override                        {}
    const String getProgramName (int) override                   { return {}; }
    void changeProgramName (int, const String&) override         {}
    void getStateInformation (MemoryBlock&) override             {}
    void setStateInformation (const void*, int) override         {}

private:
    std::atomic<bool> wantOut { false }, silent { false };
    std::atomic<int> silentBlocks { 0 };
    std::atomic<float> peak { 0.0f };
    float gain = 1.0f, outStep = 0.01f, inStep = 0.001f;   // solo thread audio (dopo prepareToPlay)
};

Engine::Engine()
{
    PropertiesFile::Options options;
    options.applicationName     = "ChainRig";
    options.filenameSuffix      = ".settings";
    options.folderName          = "ChainRig";
    options.osxLibrarySubFolder = "Application Support";
    if (Paths::testHome() != File())
        options.folderName = Paths::settingsFolder().getFullPathName();   // prove: tutto nella cartella di prova
    appProperties.setStorageParameters (options);

    addDefaultFormatsToManager (formatManager);
    formatManager.addFormat (std::make_unique<BuiltInPluginFormat>());   // posti integrati (NAM, pedali)

    // la finestra dei file del posto NAM riparte dall'ultima cartella usata, anche dopo un riavvio
    NamProcessor::folderMemory.get = [this] (bool model)
    {
        const auto path = props().getValue (model ? "lastCaptureFolder" : "lastIrFolder");
        return File::isAbsolutePath (path) ? File (path) : File();
    };
    NamProcessor::folderMemory.set = [this] (bool model, const File& folder)
    {
        props().setValue (model ? "lastCaptureFolder" : "lastIrFolder", folder.getFullPathName());
        props().saveIfNeeded();
    };

    if (auto xml = props().getXmlValue ("pluginList"))
        knownPlugins.recreateFromXml (*xml);

    // i file tolti dall'utente restano esclusi anche se la lista è stata svuotata
    for (auto& file : getUnchosenPluginFiles())
        knownPlugins.addToBlacklist (file);

    knownPlugins.addChangeListener (this);

    // Ogni plugin viene esaminato in un processo separato: se si blocca o va in crash
    // finisce tra gli esclusi e ChainRig continua
    knownPlugins.setCustomScanner (std::make_unique<PluginScanner::OutOfProcessScanner>());

    inputChannel = props().getIntValue ("inputChannel", 0);
    voiceInputChannel = props().getIntValue ("voiceInputChannel", -1);   // spento finché l'utente non lo sceglie
    voiceOutput = props().getValue ("voiceOutput", "mix") == "separate" ? VoiceOutput::separate : VoiceOutput::mix;

    for (int i = 0; i < totalButtons; ++i)
        buttons[(size_t) i].label = defaultButtonLabel (i);

    // Grafo fisso: ingresso -> stadio d'ingresso (accordatore per la chitarra) -> [posti] -> dissolvenza -> uscita,
    // una volta per catena
    using IO = AudioProcessorGraph::AudioGraphIOProcessor;
    inputNode  = graph.addNode (std::make_unique<IO> (IO::audioInputNode))->nodeID;
    outputNode = graph.addNode (std::make_unique<IO> (IO::audioOutputNode))->nodeID;

    for (int c = 0; c < numChains; ++c)
    {
        auto stage = std::make_unique<TunerProcessor> (c);
        stages[(size_t) c] = stage.get();
        stageNodes[(size_t) c] = graph.addNode (std::move (stage))->nodeID;

        auto fader = std::make_unique<ChainFader>();
        chains[(size_t) c].fader = fader.get();
        chains[(size_t) c].faderNode = graph.addNode (std::move (fader))->nodeID;
    }

    graph.setPlayHead (&playHead);   // i nodi ricevono questo tempo (vedi TempoPlayHead)
    player.setProcessor (&graph);
    stages[guitarChain]->inputGainDb = (float) props().getDoubleValue ("inputGainDb", 0.0);
    stages[voiceChain]->inputGainDb  = (float) props().getDoubleValue ("voiceInputGainDb", 0.0);
    setOutputGainDb ((float) props().getDoubleValue ("outputGainDb", 0.0));

    // Scheda audio: ripristina l'ultima configurazione, altrimenti preferisci ASIO.
    // Prima di sentire qualcosa l'utente conferma la scheda (finestra all'avvio): fino ad allora le
    // uscite sono mute. Con il microfono e le casse del portatile la catena va subito in innesco.
    // prove (Tools/EngineTest.cpp): nessuna scheda vera, il programma di prova aggiunge la sua
    const bool noAudioDevice = SystemStats::getEnvironmentVariable ("CHAINRIG_NO_AUDIO_DEVICE", {}) == "1";
    // sviluppo: CHAINRIG_SHOW_AUDIO_SETUP=1 mostra sempre la finestra (anche senza scheda, per fotografarla);
    // con CHAINRIG_SNAPSHOT altrimenti non si chiede niente (le foto del sito usano la scheda salvata)
    const bool forceChoice = SystemStats::getEnvironmentVariable ("CHAINRIG_SHOW_AUDIO_SETUP", {}) == "1";
    const bool snapshot = SystemStats::getEnvironmentVariable ("CHAINRIG_SNAPSHOT", {}).isNotEmpty();
    auto savedDevice = props().getXmlValue ("audioDevice");

    if (noAudioDevice)
    {
        audioChoicePending = forceChoice;

        // solo per fotografare la finestra: l'uscita di sistema, senza ingressi (niente permesso del microfono)
        if (forceChoice)
        {
            requireAudioDeviceChoice();
            deviceManager.initialise (0, 2, nullptr, true);
        }
    }
    else
    {
        if (forceChoice || (! snapshot && (savedDevice == nullptr || getAskAudioDeviceAtStartup())))
            requireAudioDeviceChoice();   // prima di aprire la scheda

        // niente ripiego automatico sulla scheda di sistema: se quella salvata manca si chiede
        String error = "no saved device";
        if (savedDevice != nullptr)
            error = deviceManager.initialise (2, 2, savedDevice.get(), false);

        if (error.isNotEmpty() || deviceManager.getCurrentAudioDevice() == nullptr)
        {
            if (savedDevice != nullptr)
            {
                missingAudioDevice = savedDevice->getStringAttribute ("audioOutputDeviceName",
                                                                      savedDevice->getStringAttribute ("audioDeviceName"));
                PluginScanner::log ("AUDIO  saved device not available (" + error + "): asking");
            }

            if (! snapshot || forceChoice)
                requireAudioDeviceChoice();

            deviceManager.initialise (2, 2, nullptr, true);

            for (auto* type : deviceManager.getAvailableDeviceTypes())
            {
                if (type->getTypeName() == "ASIO")
                {
                    type->scanForDevices();
                    if (! type->getDeviceNames (true).isEmpty())
                        deviceManager.setCurrentAudioDeviceType ("ASIO", true);
                }
            }
        }

        // microfono e casse del computer insieme vanno in innesco: si chiede anche con "Don't ask again"
        const auto setup = deviceManager.getAudioDeviceSetup();
        if (! snapshot && isBuiltInAudioDevice (setup.inputDeviceName, true) && isBuiltInAudioDevice (setup.outputDeviceName, false))
            requireAudioDeviceChoice();
    }

    recorder.setTempoSync (&linkSync, &playHead.bpm);
    deviceManager.addAudioCallback (&recorder);
    lastAudioSetupKey = getAudioSetupKey();
    deviceManager.addChangeListener (this);

    expressionCC = appProperties.getUserSettings()->getIntValue ("cc_expression", 11);
    enableAllMidiInputs();
    deviceManager.addMidiInputDeviceCallback ({}, this);

    recorder.setVoiceOnSeparateOutputs (voiceOutput == VoiceOutput::separate);
    rewire();

    if (! restoreFromRecovery())
    {
        for (int c = 0; c < numChains; ++c)
        {
            const File lastPreset (props().getValue (c == guitarChain ? "lastPreset" : "lastVoicePreset"));
            if (lastPreset.existsAsFile())
            {
                String errors;
                loadPreset (c, lastPreset, errors);
            }
        }
    }

    // Scaletta della sessione precedente, sulla stessa canzone se il preset è ancora quello
    if (const File lastSetlist (props().getValue ("setlist")); lastSetlist.existsAsFile())
    {
        currentSetlistFile = lastSetlist;
        setlist = readSetlist (lastSetlist);
        setlistIndex = props().getIntValue ("setlistIndex", -1);
        syncSetlistIndex();
    }

    recorder.setInputChannel (inputChannel);
    updateDeviceInfo();

    if (props().getBoolValue ("linkEnabled", false))
        linkSync.setEnabled (true, getBpm());

    startTimer (500);    // diagnostica audio; ogni 2 s controlla nuove periferiche MIDI (es. pedaliera Bluetooth)
}

Engine::~Engine()
{
    NamProcessor::folderMemory = {};
    stopTimer();
    saveSettings();
    getRecoveryFile().deleteFile();   // chiusura normale: niente da ripristinare

    deviceManager.removeMidiInputDeviceCallback ({}, this);
    recorder.stop();
    deviceManager.removeAudioCallback (&recorder);
    deviceManager.removeChangeListener (this);
    knownPlugins.removeChangeListener (this);

    player.setProcessor (nullptr);
    graph.clear();
    deviceManager.closeAudioDevice();
}

PropertiesFile& Engine::props()
{
    return *appProperties.getUserSettings();
}

File Engine::getDeadMansPedalFile() const
{
    return Paths::special (File::userApplicationDataDirectory)
               .getChildFile ("ChainRig").getChildFile ("ScanCrashList.txt");
}

StringArray Engine::getUnchosenPluginFiles()
{
    StringArray files;
    files.addLines (props().getValue ("unchosenPluginFiles"));
    files.removeEmptyStrings();
    return files;
}

void Engine::setUnchosenPluginFiles (const StringArray& files)
{
    for (auto& file : getUnchosenPluginFiles())
        if (! files.contains (file))
            knownPlugins.removeFromBlacklist (file);

    for (auto& file : files)
        knownPlugins.addToBlacklist (file);

    props().setValue ("unchosenPluginFiles", files.joinIntoString ("\n"));
    props().saveIfNeeded();
}

File Engine::getPresetFolder (int chain) const
{
    auto folder = Paths::special (File::userDocumentsDirectory)
                      .getChildFile ("ChainRig").getChildFile (chain == voiceChain ? "Voice Presets" : "Preset");
    folder.createDirectory();
    return folder;
}

void Engine::saveSettings()
{
    // una scheda non confermata (per esempio quella di sistema al posto di una mancante) non sostituisce quella salvata
    if (! audioChoicePending)
        if (auto xml = deviceManager.createStateXml())
            props().setValue ("audioDevice", xml.get());

    if (auto xml = knownPlugins.createXml())
        props().setValue ("pluginList", xml.get());

    props().setValue ("inputChannel", inputChannel);
    props().setValue ("voiceInputChannel", voiceInputChannel);
    props().setValue ("lastPreset", chains[guitarChain].presetFile.getFullPathName());
    props().setValue ("lastVoicePreset", chains[voiceChain].presetFile.getFullPathName());
    props().saveIfNeeded();
}

//==============================================================================
void Engine::changeListenerCallback (ChangeBroadcaster* source)
{
    if (source == &deviceManager)
    {
        // Lo stesso messaggio arriva anche quando si collega o scollega una periferica MIDI:
        // in quel caso la scheda audio è la stessa e non serve ricostruire né fermare REC
        if (const auto key = getAudioSetupKey(); key == lastAudioSetupKey)
        {
            enableAllMidiInputs();
            sendChangeMessage();
            return;
        }
        else
        {
            lastAudioSetupKey = key;
        }

        // La scheda audio è cambiata: i canali di ingresso/uscita del grafo potrebbero essere diversi
        rewire();

        // Frequenza o buffer possono essere cambiati: chiudi il file per non mescolare formati
        recorder.stop();
        updateDeviceInfo();

        if (! audioChoicePending)
            if (auto xml = deviceManager.createStateXml())
                props().setValue ("audioDevice", xml.get());
        props().saveIfNeeded();
    }
    else if (source == &knownPlugins)
    {
        if (auto xml = knownPlugins.createXml())
            props().setValue ("pluginList", xml.get());
        props().saveIfNeeded();
    }

    sendChangeMessage();
}

//==============================================================================
std::unique_ptr<AudioPluginInstance> Engine::createInstance (const PluginDescription& desc, String& error,
                                                            PluginDescription& usedDescription)
{
    auto* device = deviceManager.getCurrentAudioDevice();
    const double sampleRate = device != nullptr ? device->getCurrentSampleRate() : 48000.0;
    const int blockSize     = device != nullptr ? device->getCurrentBufferSizeSamples() : 256;

    // Se il plugin è nella lista scansionata usa quella descrizione (percorso aggiornato)
    PluginDescription toLoad = desc;
    if (auto known = knownPlugins.getTypeForIdentifierString (desc.createIdentifierString()))
        toLoad = *known;

    usedDescription = toLoad;
    auto instance = formatManager.createPluginInstance (toLoad, sampleRate, blockSize, error);

    if (instance != nullptr)
        configureBusLayout (*instance);

    return instance;
}

void Engine::configureBusLayout (AudioPluginInstance& p)
{
    p.disableNonMainBuses();

    using CS = AudioChannelSet;
    const std::pair<CS, CS> candidates[] = { { CS::stereo(), CS::stereo() },
                                             { CS::mono(),   CS::stereo() },
                                             { CS::mono(),   CS::mono()   } };

    for (const auto& [in, out] : candidates)
    {
        auto layout = p.getBusesLayout();

        if (layout.outputBuses.isEmpty())
            return;

        if (! layout.inputBuses.isEmpty())
            layout.inputBuses.getReference (0) = in;

        layout.outputBuses.getReference (0) = out;

        if (p.setBusesLayout (layout))
            return;
    }
    // Nessuna delle configurazioni è accettata: resta quella predefinita del plugin.
}

bool Engine::loadPluginIntoSlot (int slot, const PluginDescription& desc, String& error)
{
    if (! isPositiveAndBelow (slot, totalSlots))
        return false;

    PluginDescription used;
    auto instance = createInstance (desc, error, used);
    if (instance == nullptr)
        return false;

    installInSlot (slot, std::move (instance), used, UpdateKind::none);
    rewire();
    markDirty (chainOfSlot (slot));
    sendChangeMessage();
    return true;
}

// Nel registro: utile per capire i problemi di canali (mono/stereo)
static void logPluginChannels (const String& name, const AudioProcessor& p)
{
    PluginScanner::log ("PLUGIN " + name + ": " + String (p.getTotalNumInputChannels()) + " in, "
                        + String (p.getTotalNumOutputChannels()) + " out");
}

void Engine::installInSlot (int slot, std::unique_ptr<AudioPluginInstance> instance,
                            const PluginDescription& description, UpdateKind kind)
{
    removeSlotNode (slot, kind);

    if (auto node = graph.addNode (std::move (instance), std::nullopt, kind))
    {
        slots[(size_t) slot].node = node->nodeID;
        slots[(size_t) slot].description = description;

        logPluginChannels (description.name, *node->getProcessor());
        slots[(size_t) slot].userBypassed = false;
        listenTo (chainOfSlot (slot), node->nodeID);
        slots[(size_t) slot].customName.clear();
        slots[(size_t) slot].kind = SlotKind::automatic;
    }
}

void Engine::removeSlotNode (int slot, UpdateKind kind)
{
    auto& s = slots[(size_t) slot];

    if (! s.node.has_value())
        return;

    if (auto* node = graph.getNodeForId (*s.node))
    {
        stopListening (chainOfSlot (slot), *node->getProcessor());

        if (onProcessorAboutToBeDeleted != nullptr)
            onProcessorAboutToBeDeleted (node->getProcessor());
    }

    // Il grafo tiene vivo il nodo finché il thread audio lo sta ancora usando
    graph.removeNode (*s.node, kind);
    s.node.reset();
    s.userBypassed = false;
    s.customName.clear();
    s.kind = SlotKind::automatic;
}

void Engine::clearSlot (int slot)
{
    if (! isPositiveAndBelow (slot, totalSlots))
        return;

    removeSlotNode (slot, UpdateKind::none);
    rewire();
    markDirty (chainOfSlot (slot));
    sendChangeMessage();
}

void Engine::swapSlots (int a, int b)
{
    if (! isPositiveAndBelow (a, totalSlots) || ! isPositiveAndBelow (b, totalSlots) || a == b || ! sameChain (a, b))
        return;

    std::swap (slots[(size_t) a], slots[(size_t) b]);

    // Anche le assegnazioni dei pulsanti seguono il plugin
    for (auto& button : buttons)
    {
        for (auto* list : { &button.slots, &button.sceneOn })
        {
            const bool hasA = list->contains (a);
            const bool hasB = list->contains (b);
            list->removeAllInstancesOf (a);
            list->removeAllInstancesOf (b);
            if (hasA) list->add (b);
            if (hasB) list->add (a);
        }
    }

    rewire();
    markDirty (chainOfSlot (a));
    sendChangeMessage();
}

String Engine::getButtonDisplayName (int index) const
{
    if (! isPositiveAndBelow (index, totalButtons))
        return {};

    const auto& button = buttons[(size_t) index];

    if (button.mode != ButtonMode::toggle && button.mode != ButtonMode::hold)
        return button.label;

    auto sorted = button.slots;
    sorted.sort();

    StringArray names;
    for (auto s : sorted)
        if (! isSlotEmpty (s))
            names.add (getSlotName (s));

    if (names.isEmpty())   return button.label;
    if (names.size() <= 2) return names.joinIntoString (" + ");
    return names[0] + " + " + String (names.size() - 1);
}

void Engine::moveSlot (int from, int to)
{
    if (! isPositiveAndBelow (from, totalSlots) || ! isPositiveAndBelow (to, totalSlots) || from == to
         || ! sameChain (from, to) || isSlotEmpty (from))
        return;

    // solo i posti di questa catena; order[nuovo indice] = vecchio indice (globali)
    const int base = firstSlot (chainOfSlot (from));
    std::vector<int> order;
    for (int i = 0; i < numSlots; ++i)
        order.push_back (base + i);

    const int localFrom = from - base, localTo = to - base;

    if (isSlotEmpty (to))
    {
        std::swap (order[(size_t) localFrom], order[(size_t) localTo]);
    }
    else
    {
        order.erase (order.begin() + localFrom);
        order.insert (order.begin() + localTo, from);
    }

    std::array<Slot, numSlots> moved;
    std::array<int, totalSlots> oldToNew {};
    for (int i = 0; i < totalSlots; ++i)
        oldToNew[(size_t) i] = i;   // l'altra catena non cambia

    for (int i = 0; i < numSlots; ++i)
    {
        moved[(size_t) i] = slots[(size_t) order[(size_t) i]];
        oldToNew[(size_t) order[(size_t) i]] = base + i;
    }

    for (int i = 0; i < numSlots; ++i)
        slots[(size_t) (base + i)] = moved[(size_t) i];

    for (auto& button : buttons)
        for (auto* list : { &button.slots, &button.sceneOn })
            for (auto& s : *list)
                s = oldToNew[(size_t) s];

    rewire();
    markDirty (chainOfSlot (from));
    sendChangeMessage();
}

//==============================================================================
void Engine::connectNodes (NodeID from, NodeID to, int maxDestChannels)
{
    auto* src = graph.getNodeForId (from);
    auto* dst = graph.getNodeForId (to);

    if (src == nullptr || dst == nullptr)
        return;

    const int outs = src->getProcessor()->getTotalNumOutputChannels();
    const int ins  = jmin (dst->getProcessor()->getTotalNumInputChannels(), maxDestChannels);

    if (outs <= 0 || ins <= 0)
        return;

    // mono -> stereo: duplica il canale; stereo -> mono: usa il sinistro
    for (int c = 0; c < ins; ++c)
        graph.addConnection ({ { from, jmin (c, outs - 1) }, { to, c } }, UpdateKind::none);
}

String Engine::getAudioSetupKey() const
{
    auto* device = deviceManager.getCurrentAudioDevice();

    if (device == nullptr)
        return {};

    const auto setup = deviceManager.getAudioDeviceSetup();
    return device->getTypeName() + "|" + device->getName() + "|" + String (setup.sampleRate) + "|" + String (setup.bufferSize)
         + "|" + setup.inputChannels.toString (2) + "|" + setup.outputChannels.toString (2)
         + "|" + String (device->getActiveInputChannels().countNumberOfSetBits())
         + "|" + String (device->getActiveOutputChannels().countNumberOfSetBits());
}

bool Engine::fadeOutChains (const std::array<bool, numChains>& which)
{
    auto* device = deviceManager.getCurrentAudioDevice();

    if (device == nullptr || ! device->isPlaying() || std::none_of (which.begin(), which.end(), [] (bool b) { return b; }))
        return false;

    const double blockMs = 1000.0 * device->getCurrentBufferSizeSamples() / jmax (1.0, device->getCurrentSampleRate());
    const auto deadline = Time::getMillisecondCounterHiRes() + chainFadeOutMs + 4.0 * blockMs + 20.0;

    for (int c = 0; c < numChains; ++c)
        if (which[(size_t) c])
            chains[(size_t) c].fader->fadeOut();

    // pochi millisecondi: il thread audio abbassa le catene vecchie mentre questo aspetta
    for (int c = 0; c < numChains; ++c)
    {
        while (which[(size_t) c] && ! chains[(size_t) c].fader->isSilent())
        {
            if (Time::getMillisecondCounterHiRes() > deadline)
                return true;   // la scheda non chiama più il callback: si va avanti comunque

            Thread::sleep (1);
        }
    }

    return true;
}

void Engine::connectToOutput (NodeID from, int firstOutputChannel)
{
    auto* src = graph.getNodeForId (from);
    auto* dst = graph.getNodeForId (outputNode);

    if (src == nullptr || dst == nullptr)
        return;

    const int outs = src->getProcessor()->getTotalNumOutputChannels();
    const int deviceOuts = dst->getProcessor()->getTotalNumInputChannels();

    if (outs <= 0)
        return;

    for (int c = 0; c < 2 && firstOutputChannel + c < deviceOuts; ++c)
        graph.addConnection ({ { from, jmin (c, outs - 1) }, { outputNode, firstOutputChannel + c } }, UpdateKind::none);
}

bool Engine::isVoiceConnected() const
{
    return voiceInputChannel >= 0 && voiceInputChannel < getNumDeviceInputs();
}

bool Engine::isVoiceOutputSeparate() const
{
    if (voiceOutput != VoiceOutput::separate)
        return false;

    if (auto* node = graph.getNodeForId (outputNode))
        return node->getProcessor()->getTotalNumInputChannels() >= 4;

    return false;
}

bool Engine::alignLatencies()
{
    // Il grafo di JUCE ritarda i percorsi che arrivano allo stesso nodo con meno latenza (qui l'uscita).
    // Così un pedale con oversampling sulla chitarra ritarderebbe anche la voce, e una coda con latenza
    // ritarderebbe la chitarra. I percorsi sono indipendenti: ogni nodo finale dichiara la latenza che gli
    // manca per arrivare alla massima, senza ritardare davvero il suono, e il grafo non aggiunge nulla.
    std::array<int, numChains> pathLatency {};

    for (int i = 0; i < totalSlots; ++i)
        if (auto* p = getSlotProcessor (i))
            pathLatency[(size_t) chainOfSlot (i)] += jmax (0, p->getLatencySamples());

    const auto tailLatency = [this] (const Tail& tail)
    {
        auto* node = graph.getNodeForId (tail.plugin);
        return node != nullptr ? jmax (0, node->getProcessor()->getLatencySamples()) : 0;
    };

    int maxLatency = 0;
    for (int c = 0; c < numChains; ++c)
        maxLatency = jmax (maxLatency, pathLatency[(size_t) c]);
    for (const auto& tail : tails)
        maxLatency = jmax (maxLatency, tailLatency (tail));

    bool changed = false;
    const auto declare = [&changed] (AudioProcessor& p, int latency)
    {
        if (p.getLatencySamples() != latency)
        {
            p.setLatencySamples (latency);
            changed = true;
        }
    };

    for (int c = 0; c < numChains; ++c)
        declare (*chains[(size_t) c].fader, maxLatency - pathLatency[(size_t) c]);

    for (const auto& tail : tails)
        if (auto* fader = graph.getNodeForId (tail.fader))
            declare (*fader->getProcessor(), maxLatency - tailLatency (tail));

    return changed;
}

void Engine::rewire()
{
    std::array<Array<NodeID>, numChains> chainNodes;
    std::array<bool, numChains> changed {};

    for (int i = 0; i < totalSlots; ++i)
        if (const auto& s = slots[(size_t) i]; s.node.has_value())
            chainNodes[(size_t) chainOfSlot (i)].add (*s.node);

    for (int c = 0; c < numChains; ++c)
        changed[(size_t) c] = chainNodes[(size_t) c] != chains[(size_t) c].lastNodes;

    // cambia l'ordine o l'insieme dei plugin: abbassa prima dello scambio, così non scatta
    // (solo la catena che cambia: un posto della voce non abbassa la chitarra)
    const auto startMs = Time::getMillisecondCounterHiRes();
    const bool faded = fadeOutChains (changed);
    const auto silentAtMs = Time::getMillisecondCounterHiRes();

    for (int c = 0; c < numChains; ++c)
        chains[(size_t) c].lastNodes = chainNodes[(size_t) c];

    for (const auto& c : graph.getConnections())
        graph.removeConnection (c, UpdateKind::none);

    for (auto id : monoFixNodes)
        graph.removeNode (id, UpdateKind::none);

    monoFixNodes.clear();
    monoFix.fill (nullptr);

    const int numIns = getNumDeviceInputs();
    std::array<bool, numChains> playing {};

    for (int c = 0; c < numChains; ++c)
    {
        // Ingresso (mono) -> entrambi i canali dello stadio d'ingresso. La voce resta scollegata finché
        // non si sceglie il suo ingresso: un ingresso libero non deve finire nelle uscite.
        const int channel = c == guitarChain ? jlimit (0, jmax (0, numIns - 1), inputChannel) : voiceInputChannel;
        playing[(size_t) c] = c == guitarChain || isVoiceConnected();

        if (numIns > 0 && playing[(size_t) c])
        {
            graph.addConnection ({ { inputNode, channel }, { stageNodes[(size_t) c], 0 } }, UpdateKind::none);
            graph.addConnection ({ { inputNode, channel }, { stageNodes[(size_t) c], 1 } }, UpdateKind::none);
        }

        NodeID previous = stageNodes[(size_t) c];

        for (int i = firstSlot (c); i < firstSlot (c) + numSlots; ++i)
        {
            const auto& s = slots[(size_t) i];

            if (! s.node.has_value())
                continue;

            connectNodes (previous, *s.node, 2);
            previous = *s.node;

            if (auto* node = graph.getNodeForId (*s.node))
            {
                auto* p = node->getProcessor();

                // il noise gate (e chi usa la chiave) ascolta l'ingresso della sua catena
                if (auto* pedal = dynamic_cast<PedalProcessor*> (p))
                    pedal->setInputKeySource (c);

                // mono in, stereo out: in bypass il destro resterebbe muto (vedi MonoBypassFix)
                if (p->getTotalNumInputChannels() == 1 && p->getTotalNumOutputChannels() >= 2)
                {
                    auto fix = std::make_unique<MonoBypassFix>();
                    monoFix[(size_t) i] = fix.get();
                    const auto fixId = graph.addNode (std::move (fix), {}, UpdateKind::none)->nodeID;
                    monoFixNodes.add (fixId);
                    connectNodes (previous, fixId, 2);
                    previous = fixId;
                }
            }
        }

        connectNodes (previous, chains[(size_t) c].faderNode, 2);
    }

    // uscite: la chitarra su 1-2; la voce su 1-2 (sommata) oppure su 3-4
    const auto firstOutputOf = [this] (int c) { return c == voiceChain && isVoiceOutputSeparate() ? 2 : 0; };

    for (int c = 0; c < numChains; ++c)
        if (playing[(size_t) c])
            connectToOutput (chains[(size_t) c].faderNode, firstOutputOf (c));

    // code del preset precedente: plugin (senza ingresso) -> sfumatura -> uscita della sua catena
    for (const auto& tail : tails)
    {
        connectNodes (tail.plugin, tail.fader, 2);
        connectToOutput (tail.fader, firstOutputOf (tail.chain));
    }

    alignLatencies();

    updateBypassStates();
    graph.rebuild();   // prepara i plugin nuovi (prepareToPlay) e consegna la catena al thread audio

    // i pedali conoscono la loro latenza (oversampling) solo dopo prepareToPlay, cioè dentro rebuild()
    if (alignLatencies())
        graph.rebuild();

    if (faded)
    {
        for (int c = 0; c < numChains; ++c)
            if (changed[(size_t) c])
                chains[(size_t) c].fader->fadeIn();

        const auto endMs = Time::getMillisecondCounterHiRes();
        PluginScanner::log ("FADE fade-out " + String (silentAtMs - startMs, 1) + " ms, rebuild "
                            + String (endMs - silentAtMs, 1) + " ms");
    }
}

void Engine::updateBypassStates()
{
    for (int i = 0; i < totalSlots; ++i)
        if (const auto& s = slots[(size_t) i]; s.node.has_value())
            if (auto* node = graph.getNodeForId (*s.node))
            {
                // HOLD su un pedale che sa farlo: mai in bypass, il pedale riceve premuto/rilasciato
                auto* pedal = dynamic_cast<PedalProcessor*> (node->getProcessor());
                bool onHold = false;
                for (const auto& b : buttons)
                    onHold = onHold || (b.mode == ButtonMode::hold && b.slots.contains (i));
                const bool soft = pedal != nullptr && pedal->supportsHold() && onHold && ! s.userBypassed;
                if (pedal != nullptr)
                    pedal->holdState = soft ? (isSlotActive (i) ? 2 : 1) : 0;

                const bool shouldBypass = soft ? false : ! isSlotActive (i);
                if (node->userRequestedBypass() != shouldBypass)
                    node->setBypassed (shouldBypass);

                if (auto* fix = monoFix[(size_t) i])
                    fix->slotBypassed = shouldBypass;
            }
}

//==============================================================================
bool Engine::isSlotEmpty (int slot) const
{
    return ! isPositiveAndBelow (slot, totalSlots) || ! slots[(size_t) slot].node.has_value();
}

AudioProcessor* Engine::getSlotProcessor (int slot) const
{
    if (isSlotEmpty (slot))
        return nullptr;

    if (auto* node = graph.getNodeForId (*slots[(size_t) slot].node))
        return node->getProcessor();

    return nullptr;
}

String Engine::getSlotName (int slot) const
{
    if (isSlotEmpty (slot))
        return {};

    const auto& custom = slots[(size_t) slot].customName;
    return custom.isNotEmpty() ? custom : getSlotPluginName (slot);
}

String Engine::getSlotPluginName (int slot) const
{
    if (auto* p = getSlotProcessor (slot))
        return p->getName();
    return {};
}

String Engine::getSlotManufacturer (int slot) const
{
    return isSlotEmpty (slot) ? String() : slots[(size_t) slot].description.manufacturerName;
}

String Engine::getSlotCustomName (int slot) const
{
    return isPositiveAndBelow (slot, totalSlots) ? slots[(size_t) slot].customName : String();
}

void Engine::setSlotCustomName (int slot, const String& name)
{
    if (isSlotEmpty (slot))
        return;

    slots[(size_t) slot].customName = name.trim();
    markDirty (chainOfSlot (slot));
    sendChangeMessage();
}

Engine::SlotKind Engine::getSlotKindSetting (int slot) const
{
    return isPositiveAndBelow (slot, totalSlots) ? slots[(size_t) slot].kind : SlotKind::automatic;
}

Engine::SlotKind Engine::getSlotKind (int slot) const
{
    const auto kind = getSlotKindSetting (slot);
    return kind == SlotKind::automatic ? guessSlotKind (slot) : kind;
}

void Engine::setSlotKind (int slot, SlotKind kind)
{
    if (isSlotEmpty (slot))
        return;

    slots[(size_t) slot].kind = kind;
    markDirty (chainOfSlot (slot));
    sendChangeMessage();
}

Engine::SlotKind Engine::guessSlotKind (int slot) const
{
    if (isSlotEmpty (slot))
        return SlotKind::fx;

    const auto& d = slots[(size_t) slot].description;
    const auto text = (d.category + " " + d.name + " " + d.descriptiveName).toLowerCase();

    const auto has = [&text] (std::initializer_list<const char*> words)
    {
        for (auto* w : words)
            if (text.contains (w))
                return true;
        return false;
    };

    // L'ordine conta: prima i nomi più specifici
    if (has ({ "neural amp", " nam", "amp sim", "amplifier" }))  return SlotKind::amp;
    if (has ({ "impulse", "cab", " ir ", "ir loader", "speaker" }))         return SlotKind::ir;
    if (has ({ "reverb", "verb", "plate", "room", "hall", "shimmer" }))
        return SlotKind::reverb;
    if (d.category.equalsIgnoreCase ("tape") || has ({ "tape machine", "tape sat" })) return SlotKind::tape;
    if (has ({ "delay", "echo" }))                                          return SlotKind::delay;
    if (has ({ "dynamics", "compress", "limit" }))                          return SlotKind::compressor;
    if (has ({ "eq", "equal", "filter" }))                                  return SlotKind::eq;
    if (has ({ "distort", "drive", "fuzz", "saturat", "overdrive" }))       return SlotKind::drive;
    if (has ({ "modulat", "chorus", "flang", "phaser", "tremolo", "vibrato" })) return SlotKind::modulation;
    if (has ({ "amp" }))                                                    return SlotKind::amp;
    return SlotKind::fx;
}

String Engine::getSlotKindTag (SlotKind k)
{
    switch (k)
    {
        case SlotKind::amp:        return "AMP";
        case SlotKind::ir:         return String::fromUTF8 ("CAB · IR");
        case SlotKind::drive:      return "DRIVE";
        case SlotKind::compressor: return "COMP";
        case SlotKind::eq:         return "EQ";
        case SlotKind::modulation: return "MOD";
        case SlotKind::delay:      return "DELAY";
        case SlotKind::reverb:     return "REVERB";
        case SlotKind::tape:       return "TAPE";
        case SlotKind::fx:
        case SlotKind::automatic:  break;
    }
    return "FX";
}

String Engine::getSlotKindName (SlotKind k)
{
    switch (k)
    {
        case SlotKind::automatic:  return "Automatic";
        case SlotKind::amp:        return "Amp";
        case SlotKind::ir:         return "Cab / IR";
        case SlotKind::drive:      return "Drive / distortion";
        case SlotKind::compressor: return "Compressor";
        case SlotKind::eq:         return "EQ";
        case SlotKind::modulation: return "Modulation";
        case SlotKind::delay:      return "Delay";
        case SlotKind::reverb:     return "Reverb";
        case SlotKind::tape:       return "Tape";
        case SlotKind::fx:         break;
    }
    return "Other effect";
}

String Engine::getSlotKindId (SlotKind k)
{
    switch (k)
    {
        case SlotKind::amp:        return "amp";
        case SlotKind::ir:         return "ir";
        case SlotKind::drive:      return "drive";
        case SlotKind::compressor: return "compressor";
        case SlotKind::eq:         return "eq";
        case SlotKind::modulation: return "modulation";
        case SlotKind::delay:      return "delay";
        case SlotKind::reverb:     return "reverb";
        case SlotKind::tape:       return "tape";
        case SlotKind::fx:         return "fx";
        case SlotKind::automatic:  break;
    }
    return "auto";
}

Engine::SlotKind Engine::getSlotKindFromId (const String& id)
{
    for (auto k : allSlotKinds)
        if (getSlotKindId (k) == id)
            return k;

    return SlotKind::automatic;
}

bool Engine::getSlotUserBypass (int slot) const
{
    return ! isSlotEmpty (slot) && slots[(size_t) slot].userBypassed;
}

void Engine::setSlotUserBypass (int slot, bool bypassed)
{
    if (isSlotEmpty (slot))
        return;

    slots[(size_t) slot].userBypassed = bypassed;
    updateBypassStates();
    markDirty (chainOfSlot (slot));
    sendChangeMessage();
}

bool Engine::isSlotControlledByButton (int slot) const
{
    for (const auto& b : buttons)
        if ((b.mode == ButtonMode::toggle || b.mode == ButtonMode::hold) && b.slots.contains (slot))
            return true;
    return false;
}

bool Engine::isSlotActive (int slot) const
{
    if (isSlotEmpty (slot) || slots[(size_t) slot].userBypassed)
        return false;

    if (! isSlotControlledByButton (slot))
        return true;

    // Controllato da uno o più pulsanti: suona se almeno uno è acceso
    for (const auto& b : buttons)
        if ((b.mode == ButtonMode::toggle || b.mode == ButtonMode::hold) && b.active && b.slots.contains (slot))
            return true;

    return false;
}

//==============================================================================
const Engine::TouchButton& Engine::getButton (int index) const
{
    return buttons[(size_t) jlimit (0, totalButtons - 1, index)];
}

void Engine::toggleButton (int index)
{
    if (! isPositiveAndBelow (index, totalButtons))
        return;

    if (buttons[(size_t) index].mode == ButtonMode::kill || buttons[(size_t) index].mode == ButtonMode::hold)
        return;                // kill e hold si comandano solo con pressione e rilascio: un tocco non deve restare acceso
    if (buttons[(size_t) index].mode == ButtonMode::scene)
        recallScene (index);   // una scena si richiama sempre, non si "spegne"
    else
        setButtonActive (index, ! buttons[(size_t) index].active);
}

void Engine::setButtonActive (int index, bool active)
{
    if (! isPositiveAndBelow (index, totalButtons))
        return;

    if (buttons[(size_t) index].mode == ButtonMode::scene)
    {
        if (active)
            recallScene (index);
        return;
    }

    if (buttons[(size_t) index].mode == ButtonMode::kill)
    {
        buttons[(size_t) index].active = active;
        refreshKillState();
        sendChangeMessage();
        return;
    }

    buttons[(size_t) index].active = active;
    updateBypassStates();
    if (buttons[(size_t) index].mode != ButtonMode::hold)
        recoveryPending = true;   // un pedale tenuto premuto non è uno stato da recuperare
    sendChangeMessage();
}

void Engine::setButtonLabel (int index, const String& label)
{
    if (! isPositiveAndBelow (index, totalButtons))
        return;

    buttons[(size_t) index].label = label.trim().toUpperCase();
    markDirty (chainOfButton (index));
    sendChangeMessage();
}

void Engine::setButtonMode (int index, ButtonMode mode)
{
    if (! isPositiveAndBelow (index, totalButtons) || buttons[(size_t) index].mode == mode)
        return;

    // il kill taglia la chitarra all'ingresso: solo i pedali della chitarra
    if (mode == ButtonMode::kill && chainOfButton (index) != guitarChain)
        return;

    auto& b = buttons[(size_t) index];
    b.mode = mode;
    b.active = false;

    // le etichette automatiche del modo precedente tornano quella predefinita del pedale
    if (b.label.startsWith ("SCENE ") || b.label == "KILL" || b.label == "HOLD")
        b.label = defaultButtonLabel (index);

    if (mode == ButtonMode::scene)
    {
        b.slots.clear();   // una scena non "possiede" posti: li accende o spegne tutti
        if (b.label == defaultButtonLabel (index))
            b.label = "SCENE " + String::charToString ((juce_wchar) ('A' + index % numButtons));
        storeScene (index);   // parte dallo stato attuale, così non è vuota
    }
    else if (mode == ButtonMode::kill)
    {
        b.slots.clear();   // non accende né spegne posti
        if (b.label == defaultButtonLabel (index))
            b.label = "KILL";
    }
    else if (mode == ButtonMode::hold)
    {
        if (b.label == defaultButtonLabel (index))
            b.label = "HOLD";   // i posti restano: un pedale HOLD li suona finché è premuto
    }

    refreshKillState();
    updateBypassStates();
    markDirty (chainOfButton (index));
    sendChangeMessage();
}

void Engine::storeScene (int index)
{
    if (! isPositiveAndBelow (index, totalButtons))
        return;

    auto& b = buttons[(size_t) index];
    b.sceneOn.clear();
    const int chain = chainOfButton (index);

    for (int s = firstSlot (chain); s < firstSlot (chain) + numSlots; ++s)
        if (! isSlotEmpty (s) && ! slots[(size_t) s].userBypassed)
            b.sceneOn.add (s);

    // salvare lo stato attuale lo rende la scena attiva (tra le scene della stessa catena)
    for (int i = firstButton (chain); i < firstButton (chain) + numButtons; ++i)
        if (buttons[(size_t) i].mode == ButtonMode::scene)
            buttons[(size_t) i].active = (i == index);

    markDirty (chain);
    sendChangeMessage();
}

void Engine::recallScene (int index)
{
    if (! isPositiveAndBelow (index, totalButtons) || buttons[(size_t) index].mode != ButtonMode::scene)
        return;

    const auto& scene = buttons[(size_t) index].sceneOn;
    const int chain = chainOfButton (index);

    for (int s = firstSlot (chain); s < firstSlot (chain) + numSlots; ++s)
        if (! isSlotEmpty (s))
            slots[(size_t) s].userBypassed = ! scene.contains (s);

    for (int i = firstButton (chain); i < firstButton (chain) + numButtons; ++i)
        if (buttons[(size_t) i].mode == ButtonMode::scene)
            buttons[(size_t) i].active = (i == index);

    updateBypassStates();
    recoveryPending = true;   // come i pedali: è uso dal vivo, non una modifica del preset
    sendChangeMessage();
}

void Engine::setButtonControlsSlot (int index, int slot, bool controls)
{
    if (! isPositiveAndBelow (index, totalButtons) || ! isPositiveAndBelow (slot, totalSlots)
         || chainOfButton (index) != chainOfSlot (slot))
        return;

    auto& b = buttons[(size_t) index];
    b.slots.removeAllInstancesOf (slot);
    if (controls)
        b.slots.add (slot);

    updateBypassStates();
    markDirty (chainOfButton (index));
    sendChangeMessage();
}

//==============================================================================
// MIDI: numeri CC modificabili nel file di impostazioni (ChainRig.settings)
// I comandi della voce non hanno un CC predefinito (-1): non devono scontrarsi con una pedaliera già impostata.
int Engine::getButtonCC (int index) const
{
    const auto* settings = appProperties.getUserSettings();
    const int local = index % numButtons;
    return chainOfButton (index) == guitarChain ? settings->getIntValue ("cc_button" + String (local + 1), 80 + local)
                                                : settings->getIntValue ("cc_voiceButton" + String (local + 1), -1);
}

int Engine::getTapTempoCC() const           { return appProperties.getUserSettings()->getIntValue ("cc_tapTempo", 87); }
int Engine::getTunerCC() const              { return appProperties.getUserSettings()->getIntValue ("cc_tuner", 84); }
int Engine::getVoiceMuteCC() const          { return appProperties.getUserSettings()->getIntValue ("cc_voiceMute", -1); }

int Engine::getNextPresetCC (int chain) const
{
    return chain == guitarChain ? appProperties.getUserSettings()->getIntValue ("cc_nextPreset", 85)
                                : appProperties.getUserSettings()->getIntValue ("cc_voiceNextPreset", -1);
}

int Engine::getPrevPresetCC (int chain) const
{
    return chain == guitarChain ? appProperties.getUserSettings()->getIntValue ("cc_prevPreset", 86)
                                : appProperties.getUserSettings()->getIntValue ("cc_voicePrevPreset", -1);
}

Engine::MidiMode Engine::getMidiMode() const
{
    return appProperties.getUserSettings()->getValue ("midiMode", "momentary") == "absolute" ? MidiMode::absolute
                                                                                             : MidiMode::momentary;
}

void Engine::setMidiMode (MidiMode mode)
{
    props().setValue ("midiMode", mode == MidiMode::absolute ? "absolute" : "momentary");
    props().saveIfNeeded();
    sendChangeMessage();
}

void Engine::enableAllMidiInputs()
{
    knownMidiInputs.clear();

    for (const auto& device : MidiInput::getAvailableDevices())
    {
        knownMidiInputs.add (device.identifier);
        if (! deviceManager.isMidiInputDeviceEnabled (device.identifier))
            deviceManager.setMidiInputDeviceEnabled (device.identifier, true);
    }
}

void Engine::timerCallback()
{
    checkAudioHealth();
    pollLink();

    // un plugin ha cambiato parametri o stato (manopole nella sua finestra)
    for (int c = 0; c < numChains; ++c)
        if (chains[(size_t) c].pluginChanges.changed.exchange (false)
             && Time::getMillisecondCounter() > chains[(size_t) c].ignorePluginChangesUntil)
            markDirty (c);

    writeRecoveryIfNeeded();
    removeExpiredTails();

    if (++timerTicks % 4 != 0)
        return;

    StringArray current;
    for (const auto& device : MidiInput::getAvailableDevices())
        current.add (device.identifier);

    if (current != knownMidiInputs)
    {
        // una porta sparita (tastiera staccata con un tasto giù): niente note appese nel Vocoder
        for (const auto& id : knownMidiInputs)
            if (! current.contains (id))
                MidiKeyboard::shared.allNotesOff();
        enableAllMidiInputs();
    }
}

// Ritardo tra l'arrivo di un messaggio MIDI e il thread dell'interfaccia (App Nap, interfaccia occupata).
// Sempre nel registro sopra 50 ms; tutti con CHAINRIG_MIDI_DELAY_LOG=1 (per le prove).
static void noteMidiDelay (double receivedAtMs)
{
    static const bool logAll = SystemStats::getEnvironmentVariable ("CHAINRIG_MIDI_DELAY_LOG", {}) == "1";
    const double delayMs = Time::getMillisecondCounterHiRes() - receivedAtMs;

    if (logAll || delayMs > 50.0)
        PluginScanner::log ("MIDI  delay " + String (delayMs, 2) + " ms");
}

void Engine::handleIncomingMidiMessage (MidiInput*, const MidiMessage& message)
{
    // Thread MIDI: non toccare nulla qui, passa al thread dell'interfaccia
    WeakReference<Engine> weakThis (this);
    const double receivedAtMs = Time::getMillisecondCounterHiRes();

    // tasti di una tastiera (Vocoder): note di qualunque porta e canale, lette dai pedali integrati
    if (message.isNoteOnOrOff())
    {
        MidiKeyboard::shared.handle (message);
        return;
    }

    if (message.isController())
    {
        MidiKeyboard::shared.handle (message);   // sustain (CC 64) e All Notes Off; poi come gli altri CC

        const int cc = message.getControllerNumber();
        const int value = message.getControllerValue();

        // kill switch: subito, dal thread MIDI (solo un atomico); il resto (spia del pedale) dopo
        for (const auto& k : killCCs)
            if (k.load() == cc)
                stages[guitarChain]->killed = value >= 64;

        // pedale d'espressione: valore continuo letto direttamente dai pedali integrati (Expression.h)
        if (cc == expressionCC.load())
        {
            ExpressionPedal::value = (float) value / 127.0f;
            return;
        }

        MessageManager::callAsync ([weakThis, cc, value, receivedAtMs]
        {
            noteMidiDelay (receivedAtMs);

            if (auto* self = weakThis.get())
                self->handleControllerOnMessageThread (cc, value);
        });
    }
    else if (message.isProgramChange())
    {
        const int program = message.getProgramChangeNumber();

        MessageManager::callAsync ([weakThis, program, receivedAtMs]
        {
            noteMidiDelay (receivedAtMs);

            if (auto* self = weakThis.get())
            {
                if (self->isSetlistActive())   // in scaletta: Program Change = numero della canzone
                {
                    String errors;
                    if (isPositiveAndBelow (program, self->setlist.size()))
                        self->loadSetlistEntry (program, errors);
                    return;
                }

                const auto files = self->getPresetFiles (guitarChain);   // Program Change: preset della chitarra
                if (isPositiveAndBelow (program, files.size()))
                {
                    String errors;
                    self->loadPreset (guitarChain, files[program], errors);
                }
            }
        });
    }
}

void Engine::handleControllerOnMessageThread (int cc, int value)
{
    const bool pressed = value >= 64;
    const bool momentary = getMidiMode() == MidiMode::momentary;

    // momentary: ogni pressione (valore >= 64) alterna lo stato, il rilascio si ignora
    // absolute: il valore stesso decide acceso (>= 64) o spento (< 64)
    auto apply = [&] (bool current, auto&& setter)
    {
        if (momentary) { if (pressed) setter (! current); }
        else           { setter (pressed); }
    };

    for (int i = 0; i < totalButtons; ++i)
        if (cc == getButtonCC (i))
        {
            if (buttons[(size_t) i].mode == ButtonMode::kill || buttons[(size_t) i].mode == ButtonMode::hold)
                setButtonActive (i, pressed);   // sempre momentaneo: muto (kill) o acceso (hold) finché il pedale è giù
            else
                apply (buttons[(size_t) i].active, [this, i] (bool on) { setButtonActive (i, on); });
        }

    if (cc == getTunerCC())
        apply (tunerActive, [this] (bool on) { setTunerActive (on); });

    if (pressed && cc == getTapTempoCC())
        tapTempo();

    if (cc == getVoiceMuteCC())
        apply (isInputMuted (voiceChain), [this] (bool on) { setInputMuted (voiceChain, on); });

    for (int c = 0; c < numChains; ++c)
    {
        if (pressed && cc == getNextPresetCC (c)) loadAdjacentPreset (c, 1);
        if (pressed && cc == getPrevPresetCC (c)) loadAdjacentPreset (c, -1);
    }
}

//==============================================================================
void Engine::setTunerActive (bool active)
{
    tunerActive = active;
    stages[guitarChain]->capturing = active;
    stages[guitarChain]->muted = active;     // chitarra muta mentre accordi (la voce continua)
    sendChangeMessage();
}

//==============================================================================
void Engine::setInputChannel (int channelIndex)
{
    inputChannel = jmax (0, channelIndex);
    recorder.setInputChannel (inputChannel);
    props().setValue ("inputChannel", inputChannel);
    rewire();
    sendChangeMessage();
}

void Engine::setVoiceInputChannel (int channelIndex)
{
    voiceInputChannel = jmax (-1, channelIndex);
    props().setValue ("voiceInputChannel", voiceInputChannel);
    rewire();
    sendChangeMessage();
}

bool Engine::getAskAudioDeviceAtStartup()
{
    return props().getBoolValue ("askAudioDevice", true);
}

void Engine::setAskAudioDeviceAtStartup (bool ask)
{
    props().setValue ("askAudioDevice", ask);
    props().saveIfNeeded();
}

bool Engine::isBuiltInAudioDevice (const String& name, bool input)
{
    if (name.isEmpty())
        return false;

    // nomi di macOS (anche tradotti: "Microfono MacBook Pro") e di Windows
    for (auto* model : { "MacBook", "iMac", "Mac mini", "Mac Studio", "Built-in", "Realtek" })
        if (name.containsIgnoreCase (model))
            return true;

    return input ? name.containsIgnoreCase ("Microphone Array") || name.startsWithIgnoreCase ("Microphone")
                 : name.startsWithIgnoreCase ("Speakers") || name.containsIgnoreCase ("Internal Speakers");
}

void Engine::requireAudioDeviceChoice()
{
    audioChoicePending = true;
    recorder.setOutputsHeld (true);
}

void Engine::confirmAudioDevice (bool askAgainAtStartup)
{
    audioChoicePending = false;
    setAskAudioDeviceAtStartup (askAgainAtStartup);

    // Si salva la scheda che suona adesso. createStateXml() non basta: è vuoto se la scheda è quella aperta
    // all'avvio senza toccare niente (JUCE lo scrive solo per una scelta esplicita), e dopo una scheda
    // mancante conterrebbe ancora quella vecchia. Stessi attributi di AudioDeviceManager::updateXml.
    const auto setup = deviceManager.getAudioDeviceSetup();
    XmlElement xml ("DEVICESETUP");
    xml.setAttribute ("deviceType", deviceManager.getCurrentAudioDeviceType());
    xml.setAttribute ("audioOutputDeviceName", setup.outputDeviceName);
    xml.setAttribute ("audioInputDeviceName", setup.inputDeviceName);

    if (auto* device = deviceManager.getCurrentAudioDevice())
    {
        xml.setAttribute ("audioDeviceRate", device->getCurrentSampleRate());
        xml.setAttribute ("audioDeviceBufferSize", device->getCurrentBufferSizeSamples());

        if (! setup.useDefaultInputChannels)
            xml.setAttribute ("audioDeviceInChans", setup.inputChannels.toString (2));

        if (! setup.useDefaultOutputChannels)
            xml.setAttribute ("audioDeviceOutChans", setup.outputChannels.toString (2));
    }

    props().setValue ("audioDevice", &xml);
    props().saveIfNeeded();

    const auto* device = deviceManager.getCurrentAudioDevice();
    PluginScanner::log ("AUDIO  device confirmed: " + (device != nullptr ? device->getName() : String ("none"))
                        + (askAgainAtStartup ? String() : String (" (don't ask again)")));

    recorder.setOutputsHeld (false);
    sendChangeMessage();
}

int Engine::getNumDeviceOutputs() const
{
    if (auto* device = deviceManager.getCurrentAudioDevice())
        return device->getOutputChannelNames().size();
    return 0;
}

void Engine::setVoiceOutput (VoiceOutput mode)
{
    voiceOutput = mode;
    props().setValue ("voiceOutput", mode == VoiceOutput::separate ? "separate" : "mix");
    recorder.setVoiceOnSeparateOutputs (mode == VoiceOutput::separate);

    // le uscite 3-4 devono essere attive sulla scheda: se non lo sono, si attivano
    // (la scheda si riavvia, il change message ricollega il grafo)
    if (mode == VoiceOutput::separate && getNumDeviceOutputs() >= 4)
    {
        auto setup = deviceManager.getAudioDeviceSetup();
        if (setup.useDefaultOutputChannels || setup.outputChannels.countNumberOfSetBits() < 4)
        {
            setup.useDefaultOutputChannels = false;
            setup.outputChannels.setRange (0, 4, true);
            const auto error = deviceManager.setAudioDeviceSetup (setup, true);
            if (error.isNotEmpty())
                PluginScanner::log ("AUDIO  could not enable outputs 3-4: " + error);
        }
    }

    rewire();
    sendChangeMessage();
}

bool Engine::isSpilloverEnabled() const   { return appProperties.getUserSettings()->getBoolValue ("spillover", true); }

void Engine::setSpilloverEnabled (bool enabled)
{
    props().setValue ("spillover", enabled);
    props().saveIfNeeded();
    sendChangeMessage();
}

//==============================================================================
void Engine::keepAsTail (int slot)
{
    auto& s = slots[(size_t) slot];

    if (! s.node.has_value())
        return;

    while (tails.size() >= maxTails)
        removeTail (0, UpdateKind::none);

    if (auto* node = graph.getNodeForId (*s.node))
    {
        stopListening (chainOfSlot (slot), *node->getProcessor());   // non è più parte del preset

        if (onProcessorAboutToBeDeleted != nullptr)    // chiude la sua finestra, se aperta
            onProcessorAboutToBeDeleted (node->getProcessor());
    }

    Tail tail;
    tail.plugin = *s.node;
    tail.chain = chainOfSlot (slot);
    tail.fader = graph.addNode (std::make_unique<TailFader>(), std::nullopt, UpdateKind::none)->nodeID;
    tail.removeAtMs = Time::getMillisecondCounter() + (uint32) ((tailHoldSeconds + tailFadeSeconds) * 1000.0) + 500;
    tails.add (tail);

    s.node.reset();
    s.userBypassed = false;
    s.customName.clear();
    s.kind = SlotKind::automatic;
}

void Engine::removeTail (int index, UpdateKind kind)
{
    const auto tail = tails[index];
    tails.remove (index);

    if (auto* node = graph.getNodeForId (tail.plugin); node != nullptr && onProcessorAboutToBeDeleted != nullptr)
        onProcessorAboutToBeDeleted (node->getProcessor());

    graph.removeNode (tail.fader, UpdateKind::none);
    graph.removeNode (tail.plugin, kind);
}

void Engine::removeExpiredTails()
{
    const auto now = Time::getMillisecondCounter();
    bool removed = false;

    for (int i = tails.size(); --i >= 0;)
        if (now >= tails.getReference (i).removeAtMs)
        {
            removeTail (i, UpdateKind::none);
            removed = true;
        }

    if (removed)
    {
        graph.rebuild();
        PluginScanner::log ("TAILS faded out, " + String (tails.size()) + " still playing");
    }
}

void Engine::setOutputGainDb (float db)
{
    outputGainDb = jlimit (minOutputGainDb, maxOutputGainDb, db);
    recorder.setOutputGain (outputGainDb <= minOutputGainDb ? 0.0f : Decibels::decibelsToGain (outputGainDb));
    props().setValue ("outputGainDb", (double) outputGainDb);
}

void Engine::setInputGainDb (int chain, float db)
{
    auto& stage = *stages[(size_t) chain];
    stage.inputGainDb = jlimit (-24.0f, 24.0f, db);
    props().setValue (chain == guitarChain ? "inputGainDb" : "voiceInputGainDb", (double) stage.inputGainDb.load());
    sendChangeMessage();
}

float Engine::takeChainPeak (int chain)
{
    return chains[(size_t) chain].fader->takePeak();
}

void Engine::refreshKillState()
{
    // solo i pedali della chitarra possono essere kill (setButtonMode)
    bool anyActive = false;
    for (int i = 0; i < numButtons; ++i)
    {
        const bool isKill = buttons[(size_t) i].mode == ButtonMode::kill;
        killCCs[(size_t) i] = isKill ? getButtonCC (i) : -1;
        anyActive = anyActive || (isKill && buttons[(size_t) i].active);
    }
    stages[guitarChain]->killed = anyActive;
}

void Engine::setInputMuted (int chain, bool shouldMute)
{
    stages[(size_t) chain]->inputMuted = shouldMute;
    sendChangeMessage();
}

int Engine::getNumDeviceInputs() const
{
    if (auto* node = graph.getNodeForId (inputNode))
        return node->getProcessor()->getTotalNumOutputChannels();
    return 0;
}

String Engine::getStatusText() const
{
    if (deviceName.isEmpty())
        return "No audio device";

    // due righe: scheda e formato; latenza, carico e buchi
    return deviceName + String::fromUTF8 ("  ·  ") + String (deviceSampleRate / 1000.0, 1)
         + String::fromUTF8 (" kHz  ·  buffer ") + String (deviceBufferSize)
         + "\nlatency " + String (deviceLatencyMs, 1) + String::fromUTF8 (" ms  ·  CPU ")
         + String (roundToInt (deviceManager.getCpuUsage() * 100.0)) + String::fromUTF8 ("%  ·  peak ")
         + String (roundToInt (recentPeakLoad * 100.0f)) + String::fromUTF8 ("%  ·  xrun ")
         + String (loggedXruns + loggedOverloads);
}

void Engine::updateDeviceInfo()
{
    auto* device = deviceManager.getCurrentAudioDevice();

    if (device == nullptr)
    {
        deviceName.clear();
        return;
    }

    deviceName = device->getName();
    deviceSampleRate = device->getCurrentSampleRate();
    deviceBufferSize = device->getCurrentBufferSizeSamples();

    const int totalLatency = deviceBufferSize * 2 + device->getInputLatencyInSamples() + device->getOutputLatencyInSamples();
    deviceLatencyMs = deviceSampleRate > 0 ? 1000.0 * totalLatency / deviceSampleRate : 0.0;

    // canali attivi della scheda e del grafo: se non coincidono, la catena non arriva alle uscite
    const auto graphIns  = [this] { auto* n = graph.getNodeForId (inputNode);  return n != nullptr ? n->getProcessor()->getTotalNumOutputChannels() : -1; }();
    const auto graphOuts = [this] { auto* n = graph.getNodeForId (outputNode); return n != nullptr ? n->getProcessor()->getTotalNumInputChannels()  : -1; }();

    PluginScanner::log ("AUDIO  start: " + deviceName + ", " + String (deviceSampleRate, 0) + " Hz, buffer "
                        + String (deviceBufferSize) + ", latency " + String (deviceLatencyMs, 1) + " ms, in "
                        + device->getActiveInputChannels().toString (2) + " out " + device->getActiveOutputChannels().toString (2)
                        + ", graph " + String (graphIns) + " in " + String (graphOuts) + " out");
}

void Engine::checkAudioHealth()
{
    // carico massimo degli ultimi 2 s (4 letture)
    loadWindow.add (recorder.takeMaxLoad());
    while (loadWindow.size() > 4)
        loadWindow.remove (0);

    recentPeakLoad = 0.0f;
    for (auto l : loadWindow)
        recentPeakLoad = jmax (recentPeakLoad, l);

    // Livelli (solo con CHAINRIG_LEVEL_LOG=1): per capire da dove arriva un suono a riposo
    {
        const float in = recorder.takeInputPeak(), out = recorder.takeOutputPeak();
        static const bool levelLog = SystemStats::getEnvironmentVariable ("CHAINRIG_LEVEL_LOG", {}) == "1";
        if (levelLog)
            PluginScanner::log ("LEVELS  input " + String (Decibels::gainToDecibels (in, -120.0f), 1)
                                + " dB  output " + String (Decibels::gainToDecibels (out, -120.0f), 1) + " dB");
    }

    auto* device = deviceManager.getCurrentAudioDevice();
    const int xruns = device != nullptr ? jmax (0, device->getXRunCount()) : 0;
    const int overloads = recorder.getOverloads();
    const int late = recorder.getLateCallbacks();

    if (xruns != loggedXruns || overloads != loggedOverloads || late != loggedLate)
    {
        PluginScanner::log ("AUDIO  device xruns " + String (xruns) + " (+" + String (xruns - loggedXruns) + ")"
                            + ", chain over budget " + String (overloads) + " (+" + String (overloads - loggedOverloads) + ")"
                            + ", late blocks " + String (late) + " (+" + String (late - loggedLate) + ")"
                            + ", max load " + String (roundToInt (recentPeakLoad * 100.0f)) + "%"
                            + ", CPU " + String (roundToInt (deviceManager.getCpuUsage() * 100.0)) + "%");
        loggedXruns = xruns;
        loggedOverloads = overloads;
        loggedLate = late;
    }
}

//==============================================================================
// Modifiche non salvate e recupero
void Engine::listenTo (int chain, NodeID id)
{
    if (auto* node = graph.getNodeForId (id))
        node->getProcessor()->addListener (&chains[(size_t) chain].pluginChanges);
}

void Engine::stopListening (int chain, AudioProcessor& p)
{
    p.removeListener (&chains[(size_t) chain].pluginChanges);
}

void Engine::markDirty (int chain)
{
    recoveryPending = true;
    auto& state = chains[(size_t) chain];

    if (! state.dirty)
    {
        state.dirty = true;
        sendChangeMessage();
    }
}

void Engine::markClean (int chain)
{
    auto& state = chains[(size_t) chain];
    state.dirty = false;
    recoveryPending = true;
    state.pluginChanges.changed = false;
    // dopo un caricamento alcuni plugin segnalano parametri cambiati: non sono modifiche dell'utente
    state.ignorePluginChangesUntil = Time::getMillisecondCounter() + 1500;
}

File Engine::getRecoveryFile() const
{
    return appProperties.getUserSettings()->getFile().getSiblingFile ("recovery.chainrig");
}

namespace
{
    const char* recoveryKeys[Engine::numChains] = { "guitar", "voice" };
}

void Engine::writeRecoveryIfNeeded()
{
    const auto now = Time::getMillisecondCounter();

    if (! recoveryPending || now - lastRecoveryWrite < 10000)
        return;

    // versione 2: una voce per catena (la versione 1 era solo la chitarra, alla radice)
    auto root = std::make_unique<DynamicObject>();
    root->setProperty ("version", 2);

    for (int c = 0; c < numChains; ++c)
    {
        auto state = createPresetState (c);
        if (auto* obj = state.getDynamicObject())
        {
            obj->setProperty ("recoveryOf", chains[(size_t) c].presetFile.getFullPathName());
            obj->setProperty ("dirty", chains[(size_t) c].dirty);
        }
        root->setProperty (recoveryKeys[c], state);
    }

    getRecoveryFile().replaceWithText (JSON::toString (var (root.release())));
    recoveryPending = false;
    lastRecoveryWrite = now;
}

bool Engine::restoreFromRecovery()
{
    const auto recovery = getRecoveryFile();
    const auto loading = recovery.withFileExtension ("loading");

    // Il ripristino precedente ha fatto chiudere ChainRig (un plugin va in crash): non riprovare
    if (loading.existsAsFile())
    {
        loading.deleteFile();
        recovery.deleteFile();
        startupMessage = "Restoring the previous session made ChainRig close, so it was skipped this time. "
                         "A plugin in the chain probably crashes: check your last preset.";
        PluginScanner::log ("RECOVERY skipped: the previous attempt crashed");
        return false;
    }

    if (! recovery.existsAsFile())
        return false;

    // Se il ripristino si blocca, al prossimo avvio resta "loading" e lo saltiamo
    const auto savedAt = recovery.getLastModificationTime();
    recovery.moveFileTo (loading);

    const var root = JSON::parse (loading);
    if (! root.isObject())
    {
        loading.deleteFile();
        return false;
    }

    String errors;
    bool anyDirty = false;

    for (int c = 0; c < numChains; ++c)
    {
        // file della versione 1 (solo chitarra, alla radice)
        const var state = root.hasProperty (recoveryKeys[c]) ? root[recoveryKeys[c]]
                                                             : (c == guitarChain && root.hasProperty ("slots") ? root : var());

        if (! state.isObject())
        {
            // non c'era: questa catena riparte dal suo ultimo preset
            if (const File last (props().getValue (c == guitarChain ? "lastPreset" : "lastVoicePreset")); last.existsAsFile())
            {
                String presetErrors;
                loadPreset (c, last, presetErrors);
            }
            continue;
        }

        String chainErrors;
        loadPresetState (c, state, chainErrors, String ("recovery ") + recoveryKeys[c]);
        errors << chainErrors;

        chains[(size_t) c].presetFile = File (state["recoveryOf"].toString());
        markClean (c);
        chains[(size_t) c].dirty = (bool) state["dirty"];
        anyDirty = anyDirty || chains[(size_t) c].dirty;
    }

    loading.deleteFile();

    startupMessage = "ChainRig closed unexpectedly. The chain was restored as it was at "
                   + savedAt.formatted ("%H:%M:%S") + ".";
    if (anyDirty)
        startupMessage << " There were unsaved changes: they are back, remember to save.";
    if (errors.isNotEmpty())
        startupMessage << "\n\n" << errors;

    PluginScanner::log ("RECOVERY restored the session saved at " + savedAt.formatted ("%H:%M:%S"));
    return true;
}

//==============================================================================
// Preset: file JSON leggibili, uno per preset, in Documenti/ChainRig/Preset (chitarra) e .../Voice Presets
Array<File> Engine::getPresetFiles (int chain) const
{
    auto files = getPresetFolder (chain).findChildFiles (File::findFiles, false, String ("*") + presetExtension);
    files.sort();
    return files;
}

File Engine::getPresetFileByName (int chain, const String& name) const
{
    return getPresetFolder (chain).getChildFile (File::createLegalFileName (name) + presetExtension);
}

namespace
{
    // nome valido per un file di preset nella cartella della catena, o un errore
    bool checkPresetName (const File& folder, const String& newName, const char* extension, File& target, String& error,
                          const File& renaming = {})
    {
        const auto legal = File::createLegalFileName (newName.trim());
        if (legal.isEmpty())
        {
            error = "The name is empty.";
            return false;
        }

        target = folder.getChildFile (legal + extension);
        // cambiare solo maiuscole e minuscole: su macOS e Windows il file "esiste già" (è lui)
        const bool sameFile = renaming != File() && target.getFullPathName().equalsIgnoreCase (renaming.getFullPathName());
        if (renaming != File() && target.getFullPathName() == renaming.getFullPathName())
        {
            error = "The name is the same.";
            return false;
        }
        if (target.exists() && ! sameFile)
        {
            error = "A preset called \"" + legal + "\" already exists.";
            return false;
        }
        return true;
    }
}

bool Engine::renamePreset (int chain, const String& newName, String& error)
{
    auto& state = chains[(size_t) chain];
    const auto oldFile = state.presetFile;

    if (! oldFile.existsAsFile())
    {
        error = "This preset has not been saved yet: use Save as.";
        return false;
    }

    File target;
    if (! checkPresetName (oldFile.getParentDirectory(), newName, presetExtension, target, error, oldFile))
        return false;

    if (! oldFile.moveFileTo (target))
    {
        error = "Could not rename " + oldFile.getFileName() + ".";
        return false;
    }

    const auto oldName = oldFile.getFileNameWithoutExtension();
    const auto name = target.getFileNameWithoutExtension();
    state.presetFile = target;
    props().setValue (chain == guitarChain ? "lastPreset" : "lastVoicePreset", target.getFullPathName());
    props().saveIfNeeded();
    recoveryPending = true;   // il recupero deve puntare al file nuovo

    // le scalette riferiscono i preset per nome: tutte, anche quelle non aperte
    for (const auto& file : getSetlistFiles())
    {
        auto entries = readSetlist (file);
        bool changed = false;

        for (auto& e : entries)
        {
            auto& field = chain == guitarChain ? e.preset : e.voicePreset;
            if (field == oldName)
            {
                field = name;
                changed = true;
            }
        }

        if (changed)
        {
            writeSetlistFile (file, entries);
            if (file == currentSetlistFile)
                setlist = entries;   // stessa posizione: cambia solo il nome
        }
    }

    PluginScanner::log ("PRESET renamed: " + oldName + " -> " + name);
    sendChangeMessage();
    return true;
}

bool Engine::duplicatePreset (int chain, const String& newName, String& error)
{
    const auto source = chains[(size_t) chain].presetFile;

    if (! source.existsAsFile())
    {
        error = "This preset has not been saved yet: use Save as.";
        return false;
    }

    File target;
    if (! checkPresetName (source.getParentDirectory(), newName, presetExtension, target, error))
        return false;

    if (! source.copyFileTo (target))
    {
        error = "Could not copy " + source.getFileName() + ".";
        return false;
    }

    PluginScanner::log ("PRESET duplicated: " + source.getFileNameWithoutExtension() + " -> " + target.getFileNameWithoutExtension());
    sendChangeMessage();
    return true;
}

//==============================================================================
File Engine::getSetlistFolder() const
{
    auto folder = Paths::special (File::userDocumentsDirectory)
                      .getChildFile ("ChainRig").getChildFile ("Setlists");
    folder.createDirectory();
    return folder;
}

Array<File> Engine::getSetlistFiles() const
{
    auto files = getSetlistFolder().findChildFiles (File::findFiles, false, String ("*") + setlistExtension);
    files.sort();
    return files;
}

Array<Engine::SetlistEntry> Engine::readSetlist (const File& file)
{
    Array<SetlistEntry> entries;
    const var root = JSON::parse (file);

    if (auto* songs = root["songs"].getArray())
        for (const auto& s : *songs)
            entries.add ({ s["song"].toString(), s["preset"].toString(), s["voicePreset"].toString() });

    return entries;
}

bool Engine::writeSetlistFile (const File& file, const Array<SetlistEntry>& entries)
{
    Array<var> songs;
    for (const auto& e : entries)
    {
        DynamicObject::Ptr o = new DynamicObject();
        o->setProperty ("song", e.song);
        o->setProperty ("preset", e.preset);
        if (e.voicePreset.isNotEmpty())
            o->setProperty ("voicePreset", e.voicePreset);
        songs.add (var (o.get()));
    }

    DynamicObject::Ptr root = new DynamicObject();
    root->setProperty ("version", 1);
    root->setProperty ("songs", songs);

    return file.replaceWithText (JSON::toString (var (root.get())));
}

bool Engine::saveSetlist (const File& fileIn, const Array<SetlistEntry>& entries)
{
    const auto file = fileIn.withFileExtension (setlistExtension);

    if (! writeSetlistFile (file, entries))
        return false;

    // se è la scaletta in uso (o una nuova), diventa quella attiva restando sulla canzone attuale
    const auto previousSong = isPositiveAndBelow (setlistIndex, setlist.size()) ? setlist[setlistIndex] : SetlistEntry {};
    currentSetlistFile = file;
    setlist = entries;
    setlistIndex = -1;

    for (int i = 0; i < setlist.size(); ++i)
        if (setlist[i].song == previousSong.song && setlist[i].preset == previousSong.preset)
            setlistIndex = i;

    syncSetlistIndex();
    sendChangeMessage();
    return true;
}

bool Engine::openSetlist (const File& file)
{
    if (! file.existsAsFile())
        return false;

    currentSetlistFile = file;
    setlist = readSetlist (file);
    setlistIndex = -1;
    syncSetlistIndex();
    sendChangeMessage();
    return true;
}

void Engine::closeSetlist()
{
    currentSetlistFile = File();
    setlist.clear();
    setlistIndex = -1;
    saveSetlistPosition();
    sendChangeMessage();
}

bool Engine::loadSetlistEntry (int index, String& errors)
{
    if (! isPositiveAndBelow (index, setlist.size()))
        return false;

    const auto& entry = setlist.getReference (index);
    const auto file = getPresetFileByName (guitarChain, entry.preset);

    if (! file.existsAsFile())   // resta sulla canzone attuale
    {
        errors = "Preset not found: " + entry.preset;
        return false;
    }

    setlistIndex = index;   // prima del caricamento: syncSetlistIndex la tiene se il preset è giusto
    bool ok = loadPreset (guitarChain, file, errors);

    // la voce cambia solo se la canzone lo chiede (e se è già quel preset non si ricarica)
    if (entry.voicePreset.isNotEmpty())
    {
        const auto voiceFile = getPresetFileByName (voiceChain, entry.voicePreset);

        if (! voiceFile.existsAsFile())
        {
            errors << "Voice preset not found: " << entry.voicePreset << "\n";
            ok = false;
        }
        else if (voiceFile != chains[voiceChain].presetFile || chains[voiceChain].dirty)
        {
            String voiceErrors;
            ok = loadPreset (voiceChain, voiceFile, voiceErrors) && ok;
            errors << voiceErrors;
        }
    }

    return ok;
}

String Engine::getCurrentSongName() const
{
    if (! isPositiveAndBelow (setlistIndex, setlist.size()))
        return {};

    const auto& e = setlist[setlistIndex];
    return e.song.isNotEmpty() ? e.song : e.preset;
}

void Engine::syncSetlistIndex()
{
    if (! isSetlistActive())
        return;

    const auto presetName = chains[guitarChain].presetFile.getFileNameWithoutExtension();

    // la canzone attuale va bene se usa il preset caricato; altrimenti la prima che lo usa
    if (! (isPositiveAndBelow (setlistIndex, setlist.size()) && setlist[setlistIndex].preset == presetName))
    {
        setlistIndex = -1;
        for (int i = 0; i < setlist.size(); ++i)
            if (setlist[i].preset == presetName) { setlistIndex = i; break; }
    }

    saveSetlistPosition();
}

void Engine::saveSetlistPosition()
{
    props().setValue ("setlist", currentSetlistFile == File() ? String() : currentSetlistFile.getFullPathName());
    props().setValue ("setlistIndex", setlistIndex);
}

String Engine::getCurrentPresetName (int chain) const
{
    const auto& file = chains[(size_t) chain].presetFile;
    return file == File() ? String ("(new preset)") : file.getFileNameWithoutExtension();
}

var Engine::createPresetState (int chain) const
{
    const int base = firstSlot (chain);
    auto root = std::make_unique<DynamicObject>();
    root->setProperty ("version", 1);

    if (chain == guitarChain)
        root->setProperty ("bpm", getBpm());
    else
        root->setProperty ("chain", "voice");   // per riconoscerlo; il tempo resta quello della chitarra

    Array<var> slotList;
    for (int i = 0; i < numSlots; ++i)
    {
        const int slot = base + i;
        auto slotObj = std::make_unique<DynamicObject>();

        if (auto* p = getSlotProcessor (slot))
        {
            if (auto xml = slots[(size_t) slot].description.createXml())
                slotObj->setProperty ("plugin", xml->toString (XmlElement::TextFormat().singleLine()));

            MemoryBlock state;
            p->getStateInformation (state);
            slotObj->setProperty ("name", p->getName());
            slotObj->setProperty ("state", state.toBase64Encoding());
            slotObj->setProperty ("bypassed", slots[(size_t) slot].userBypassed);
            slotObj->setProperty ("label", slots[(size_t) slot].customName);
            slotObj->setProperty ("kind", getSlotKindId (slots[(size_t) slot].kind));
        }
        else
        {
            slotObj->setProperty ("empty", true);
        }

        slotList.add (var (slotObj.release()));
    }
    root->setProperty ("slots", slotList);

    Array<var> buttonList;
    for (int i = firstButton (chain); i < firstButton (chain) + numButtons; ++i)
    {
        const auto& b = buttons[(size_t) i];
        auto buttonObj = std::make_unique<DynamicObject>();
        buttonObj->setProperty ("label", b.label);
        buttonObj->setProperty ("active", b.active);

        Array<var> controlled;
        for (auto s : b.slots)
            controlled.add (s - base);
        buttonObj->setProperty ("slots", controlled);
        buttonObj->setProperty ("mode", b.mode == ButtonMode::scene ? "scene" : (b.mode == ButtonMode::kill ? "kill"
                                      : (b.mode == ButtonMode::hold ? "hold" : "switch")));

        Array<var> sceneOn;
        for (auto s : b.sceneOn)
            sceneOn.add (s - base);
        buttonObj->setProperty ("sceneOn", sceneOn);

        buttonList.add (var (buttonObj.release()));
    }
    root->setProperty ("buttons", buttonList);

    return var (root.release());
}

bool Engine::savePreset (int chain, const File& fileIn)
{
    const auto file = fileIn.withFileExtension (presetExtension);

    if (! file.replaceWithText (JSON::toString (createPresetState (chain))))
        return false;

    chains[(size_t) chain].presetFile = file;
    if (chain == guitarChain)
        syncSetlistIndex();
    props().setValue (chain == guitarChain ? "lastPreset" : "lastVoicePreset", file.getFullPathName());
    props().saveIfNeeded();
    markClean (chain);
    sendChangeMessage();
    return true;
}

bool Engine::loadPreset (int chain, const File& file, String& errors)
{
    const var root = JSON::parse (file);

    if (! root.isObject())
    {
        errors = "Invalid preset file: " + file.getFileName();
        return false;
    }

    const bool ok = loadPresetState (chain, root, errors, file.getFileNameWithoutExtension());

    chains[(size_t) chain].presetFile = file;
    if (chain == guitarChain)
        syncSetlistIndex();
    props().setValue (chain == guitarChain ? "lastPreset" : "lastVoicePreset", file.getFullPathName());
    props().saveIfNeeded();
    markClean (chain);
    sendChangeMessage();
    return ok;
}

bool Engine::loadPresetState (int chain, const var& root, String& errors, const String& nameForLog)
{
    const auto startMs = Time::getMillisecondCounterHiRes();
    const int base = firstSlot (chain);

    // il preset della voce non ha tempo: resta quello della chitarra. Con Link acceso, un preset senza
    // tempo tiene quello della sessione invece di tornare a 120
    if (chain == guitarChain && (root.hasProperty ("bpm") || ! isLinkEnabled()))
        setBpm (root.hasProperty ("bpm") ? (double) root["bpm"] : 120.0);

    // Cambio preset senza buco (solo i posti di questa catena; indici locali 0-9, posto globale = base + i):
    //  1. i plugin già caricati e uguali vengono riusati (anche se cambiano posto) e ricevono solo il nuovo stato;
    //  2. quelli nuovi si creano prima, mentre la catena vecchia continua a suonare;
    //  3. solo alla fine la catena cambia, con un'unica ricostruzione del grafo.
    struct Planned
    {
        bool used = false;
        int reuseFrom = -1;                                   // posto attuale da riusare (locale)
        std::unique_ptr<AudioPluginInstance> instance;        // oppure plugin nuovo
        PluginDescription description;
        MemoryBlock state;
        bool bypassed = false;
        String label;
        SlotKind kind = SlotKind::automatic;
    };

    std::array<Planned, numSlots> plan;
    std::array<bool, numSlots> reused {};
    int numReused = 0, numCreated = 0;

    const auto samePlugin = [] (const PluginDescription& a, const PluginDescription& b)
    {
        return a.pluginFormatName == b.pluginFormatName && a.uniqueId == b.uniqueId && a.name == b.name;
    };

    // Stato attuale dei plugin caricati, letto una volta sola e solo se serve:
    // con lo stesso stato il plugin si riusa così com'è (niente ricaricamento, la coda continua)
    std::array<std::optional<MemoryBlock>, numSlots> currentStates;
    const auto currentState = [&] (int j) -> const MemoryBlock&
    {
        auto& cached = currentStates[(size_t) j];
        if (! cached.has_value())
        {
            cached.emplace();
            if (auto* proc = getSlotProcessor (base + j))
                proc->getStateInformation (*cached);
        }
        return *cached;
    };

    // delay e riverberi che suonavano: diventano code invece di essere riusati con un'altra impostazione
    const bool spillover = isSpilloverEnabled();
    std::array<bool, numSlots> tailCandidate {};
    for (int j = 0; j < numSlots; ++j)
        tailCandidate[(size_t) j] = spillover && ! isSlotEmpty (base + j) && isSlotActive (base + j)
                                    && (getSlotKind (base + j) == SlotKind::delay || getSlotKind (base + j) == SlotKind::reverb);

    if (const auto* slotList = root["slots"].getArray())
    {
        for (int i = 0; i < jmin (numSlots, slotList->size()); ++i)
        {
            const var& s = slotList->getReference (i);
            const String pluginXml = s["plugin"].toString();

            if (pluginXml.isEmpty())
                continue;

            auto& p = plan[(size_t) i];

            if (auto xml = parseXML (pluginXml); xml == nullptr || ! p.description.loadFromXml (*xml))
            {
                errors << "Slot " << (i + 1) << ": unreadable plugin description\n";
                continue;
            }

            p.state.fromBase64Encoding (s["state"].toString());
            p.bypassed = (bool) s["bypassed"];
            p.label    = s["label"].toString();
            p.kind     = getSlotKindFromId (s["kind"].toString());

            // stesso plugin già caricato? prima nello stesso posto, poi in qualsiasi altro della catena
            const auto canReuse = [&] (int j)
            {
                return ! reused[(size_t) j] && slots[(size_t) (base + j)].node.has_value()
                        && samePlugin (slots[(size_t) (base + j)].description, p.description)
                        && (! tailCandidate[(size_t) j] || currentState (j) == p.state);
            };

            int from = canReuse (i) ? i : -1;
            for (int j = 0; j < numSlots && from < 0; ++j)
                if (canReuse (j))
                    from = j;

            if (from >= 0)
            {
                reused[(size_t) from] = true;
                p.reuseFrom = from;
                p.used = true;
                ++numReused;
                continue;
            }

            String error;
            PluginDescription usedDescription;
            p.instance = createInstance (p.description, error, usedDescription);

            if (p.instance == nullptr)
            {
                errors << "Slot " << (i + 1) << ": could not load " << p.description.name
                       << (error.isNotEmpty() ? " (" + error + ")" : String()) << "\n";
                continue;
            }

            p.description = usedDescription;
            if (p.state.getSize() > 0)
                p.instance->setStateInformation (p.state.getData(), (int) p.state.getSize());

            p.used = true;
            ++numCreated;
        }
    }

    // Da qui la catena cambia: tutto quello che era lento è già stato fatto
    std::array<Slot, numSlots> newSlots;

    for (int i = 0; i < numSlots; ++i)
        if (const auto& p = plan[(size_t) i]; p.used && p.reuseFrom >= 0)
            newSlots[(size_t) i] = slots[(size_t) (base + p.reuseFrom)];

    int numTails = 0;
    for (int j = 0; j < numSlots; ++j)
    {
        if (reused[(size_t) j])
            continue;

        if (tailCandidate[(size_t) j]) { keepAsTail (base + j); ++numTails; }
        else                           removeSlotNode (base + j, UpdateKind::none);
    }

    for (int i = 0; i < numSlots; ++i)
    {
        auto& p = plan[(size_t) i];
        auto& slot = newSlots[(size_t) i];

        if (! p.used)
            continue;

        if (p.reuseFrom >= 0)
        {
            // stesso plugin: basta applicare le impostazioni del preset (se sono diverse)
            if (auto* node = graph.getNodeForId (*slot.node);
                node != nullptr && p.state.getSize() > 0 && currentState (p.reuseFrom) != p.state)
                node->getProcessor()->setStateInformation (p.state.getData(), (int) p.state.getSize());
        }
        else if (auto node = graph.addNode (std::move (p.instance), std::nullopt, UpdateKind::none))
        {
            slot.node = node->nodeID;
            slot.description = p.description;
            listenTo (chain, node->nodeID);
            logPluginChannels (p.description.name, *node->getProcessor());
        }
        else
        {
            continue;
        }

        slot.userBypassed = p.bypassed;
        slot.customName   = p.label;
        slot.kind         = p.kind;
    }

    for (int i = 0; i < numSlots; ++i)
        slots[(size_t) (base + i)] = newSlots[(size_t) i];

    if (const auto* buttonList = root["buttons"].getArray())
    {
        for (int i = 0; i < jmin (numButtons, buttonList->size()); ++i)
        {
            const var& b = buttonList->getReference (i);
            auto& button = buttons[(size_t) (firstButton (chain) + i)];

            button.label  = b["label"].toString();
            button.active = (bool) b["active"];
            button.slots.clear();
            button.sceneOn.clear();
            const auto mode = b["mode"].toString();
            button.mode = mode == "scene" ? ButtonMode::scene : (mode == "kill" ? ButtonMode::kill
                        : (mode == "hold" ? ButtonMode::hold : ButtonMode::toggle));
            if (button.mode == ButtonMode::kill && chain != guitarChain)
                button.mode = ButtonMode::toggle;   // il kill è solo della chitarra
            if (button.mode == ButtonMode::kill || button.mode == ButtonMode::hold)
                button.active = false;   // un preset non parte mai muto né con un pedale HOLD premuto

            if (const auto* controlled = b["slots"].getArray())
                for (const auto& s : *controlled)
                    if (isPositiveAndBelow ((int) s, numSlots))
                        button.slots.addIfNotAlreadyThere (base + (int) s);

            if (const auto* on = b["sceneOn"].getArray())
                for (const auto& s : *on)
                    if (isPositiveAndBelow ((int) s, numSlots))
                        button.sceneOn.addIfNotAlreadyThere (base + (int) s);
        }
    }

    refreshKillState();
    rewire();

    PluginScanner::log ("PRESET " + nameForLog + ": " + String (numReused) + " plugins reused, "
                        + String (numCreated) + " new, " + String (numTails) + " tails, " + String (Time::getMillisecondCounterHiRes() - startMs, 0) + " ms");
    return errors.isEmpty();
}

void Engine::tapTempo()
{
    const auto now = Time::getMillisecondCounter();

    // dopo una pausa lunga si ricomincia a contare
    if (! tapTimes.isEmpty() && now - tapTimes.getLast() > 2000)
        tapTimes.clearQuick();

    tapTimes.add (now);

    while (tapTimes.size() > 5)   // media sugli ultimi 4 intervalli
        tapTimes.remove (0);

    if (tapTimes.size() < 2)
        return;

    const double interval = (double) (tapTimes.getLast() - tapTimes.getFirst()) / (double) (tapTimes.size() - 1);
    const double bpm = jlimit (30.0, 300.0, 60000.0 / interval);

    playHead.bpm = std::round (bpm);   // a tempo intero: è quello che si legge e si ricorda
    linkSync.publishTempo (playHead.bpm.load());
    recoveryPending = true;      // come i pedali: niente "modifiche non salvate"
    sendChangeMessage();
}

void Engine::setBpm (double bpm)
{
    const double newBpm = jlimit (30.0, 300.0, bpm);

    if (! approximatelyEqual (newBpm, playHead.bpm.load()))
    {
        playHead.bpm = newBpm;
        markDirty (guitarChain);   // il tempo è nel preset della chitarra; durante un caricamento markClean() lo annulla
    }

    linkSync.publishTempo (newBpm);   // anche se uguale: Link potrebbe avere un tempo diverso
    sendChangeMessage();
}

void Engine::setLinkEnabled (bool on)
{
    linkSync.setEnabled (on, getBpm());
    props().setValue ("linkEnabled", on);
    props().saveIfNeeded();
    pollLink();
    sendChangeMessage();
}

void Engine::pollLink()
{
    bool changed = false;

    if (linkSync.takeReceivedTempo())
    {
        recoveryPending = true;   // come il TAP: niente "modifiche non salvate"
        changed = true;
    }

    if (const int peers = linkSync.numPeers(); peers != linkPeers)
    {
        PluginScanner::log ("LINK  " + String (peers) + " peers");
        linkPeers = peers;
        changed = true;
    }

    if (changed)
        sendChangeMessage();
}

void Engine::loadAdjacentPreset (int chain, int delta)
{
    if (chain == guitarChain && isSetlistActive())
    {
        if (setlist.isEmpty())
            return;

        // in scaletta niente giro dalla fine all'inizio: sul palco è più sicuro fermarsi.
        // Le canzoni il cui preset non esiste più vengono saltate.
        const int step = delta < 0 ? -1 : 1;
        int index = setlistIndex < 0 ? (step > 0 ? 0 : setlist.size() - 1) : setlistIndex + step;

        for (; isPositiveAndBelow (index, setlist.size()); index += step)
        {
            if (getPresetFileByName (guitarChain, setlist[index].preset).existsAsFile())
            {
                String errors;
                loadSetlistEntry (index, errors);
                return;
            }

            PluginScanner::log ("SETLIST song " + String (index + 1) + " skipped: preset not found: " + setlist[index].preset);
        }
        return;
    }

    const auto files = getPresetFiles (chain);
    if (files.isEmpty())
        return;

    int index = files.indexOf (chains[(size_t) chain].presetFile);
    index = index < 0 ? 0 : (index + delta + files.size()) % files.size();

    String errors;
    loadPreset (chain, files[index], errors);
}

void Engine::newEmptyPreset (int chain)
{
    for (int i = firstSlot (chain); i < firstSlot (chain) + numSlots; ++i)
        removeSlotNode (i, UpdateKind::none);

    for (int i = firstButton (chain); i < firstButton (chain) + numButtons; ++i)
    {
        buttons[(size_t) i].label = defaultButtonLabel (i);
        buttons[(size_t) i].active = false;
        buttons[(size_t) i].mode = ButtonMode::toggle;
        buttons[(size_t) i].slots.clear();
        buttons[(size_t) i].sceneOn.clear();
    }
    refreshKillState();

    chains[(size_t) chain].presetFile = File();
    rewire();
    markClean (chain);
    sendChangeMessage();
}
