#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <functional>
#include <optional>
#include "Tuner.h"
#include "Recorder.h"
#include "LinkSync.h"

//==============================================================================
/** Il motore: scheda audio, catena di plugin, pulsanti, MIDI, preset.

    Tutti i metodi pubblici vanno chiamati dal thread dell'interfaccia
    (message thread). Il thread audio vede solo l'AudioProcessorGraph. */
class Engine final : public juce::ChangeBroadcaster,
                     private juce::ChangeListener,
                     private juce::MidiInputCallback,
                     private juce::Timer
{
public:
    /** Due catene nello stesso grafo: la chitarra e la voce (microfono). Ognuna ha i suoi 10 posti, i suoi
        4 pedali e i suoi preset. Posti e pedali hanno un indice globale: 0-9 / 0-3 chitarra, 10-19 / 4-7 voce. */
    static constexpr int numChains   = 2, guitarChain = 0, voiceChain = 1;
    static constexpr int numSlots    = 10;                       // per catena
    static constexpr int numButtons  = 4;                        // per catena
    static constexpr int totalSlots   = numSlots * numChains;
    static constexpr int totalButtons = numButtons * numChains;

    static constexpr int chainOfSlot (int slot)       { return slot / numSlots; }
    static constexpr int chainOfButton (int button)   { return button / numButtons; }
    static constexpr int firstSlot (int chain)        { return chain * numSlots; }
    static constexpr int firstButton (int chain)      { return chain * numButtons; }

    /** switch: accende e spegne i posti assegnati.
        scene: richiama un'istantanea di quali posti sono accesi (una sola scena attiva alla volta).
        kill: finché è premuto (touch o MIDI, valore >= 64) taglia la chitarra all'ingresso, come il kill switch
              sulla chitarra: le code di delay e riverbero continuano.
        hold: i posti assegnati suonano solo finché è premuto (touch o MIDI, valore >= 64). I pedali che lo
              sanno fare (PedalProcessor::supportsHold, es. Rainbow Console) restano accesi e sfumano da soli;
              gli altri vengono tolti dal bypass mentre è premuto. */
    enum class ButtonMode { toggle, scene, kill, hold };

    struct TouchButton
    {
        juce::String label;
        bool active = false;          // switch: acceso; scena: è la scena attiva
        ButtonMode mode = ButtonMode::toggle;
        juce::Array<int> slots;       // switch: posti controllati (accesi solo se il pulsante è attivo)
        juce::Array<int> sceneOn;     // scena: posti accesi; gli altri posti pieni vanno in bypass
    };

    enum class MidiMode { momentary, absolute };

    /** Che cosa fa un posto: decide l'icona e l'etichetta. "automatic" lo ricava dal plugin. */
    enum class SlotKind { automatic, amp, ir, drive, compressor, eq, modulation, delay, reverb, tape, fx };   // fx sempre l'ultimo
    static constexpr SlotKind allSlotKinds[] = { SlotKind::amp, SlotKind::ir, SlotKind::drive, SlotKind::compressor,
                                                 SlotKind::eq, SlotKind::modulation, SlotKind::delay,
                                                 SlotKind::reverb, SlotKind::tape, SlotKind::fx };

    static juce::String getSlotKindTag (SlotKind);    // breve, per l'etichetta: "AMP", "CAB · IR"...
    static juce::String getSlotKindName (SlotKind);   // per i menu: "Amplificatore"...
    static juce::String getSlotKindId (SlotKind);     // nei preset: "amp", "ir"...
    static SlotKind getSlotKindFromId (const juce::String&);

    Engine();
    ~Engine() override;

    //==============================================================================
    juce::AudioDeviceManager deviceManager;
    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;

    juce::PropertiesFile& props();
    juce::File getDeadMansPedalFile() const;

    /** File VST3 lasciati senza spunta nella finestra "Choose plugin" (impostazione
        `unchosenPluginFiles`). Stanno anche tra gli esclusi di KnownPluginList, così una
        ricerca completa (lista avanzata di JUCE) non li riesamina e non li rimette in lista. */
    juce::StringArray getUnchosenPluginFiles();
    void setUnchosenPluginFiles (const juce::StringArray&);
    juce::File getPresetFolder (int chain) const;   // Documents/ChainRig/Preset e .../Voice Presets

    /** Chiamata prima di distruggere un plugin (per chiudere la sua finestra). */
    std::function<void (juce::AudioProcessor*)> onProcessorAboutToBeDeleted;

    //==============================================================================
    // Posti della catena
    bool loadPluginIntoSlot (int slot, const juce::PluginDescription&, juce::String& error);
    void clearSlot (int slot);
    void swapSlots (int a, int b);

    /** Sposta un posto: su un posto vuoto ci va e basta; su uno occupato si inserisce lì
        e quelli in mezzo scorrono di uno. Le assegnazioni dei pedali seguono i plugin.
        Solo dentro la stessa catena (come swapSlots). */
    void moveSlot (int from, int to);

    bool isSlotEmpty (int slot) const;
    juce::AudioProcessor* getSlotProcessor (int slot) const;
    juce::String getSlotName (int slot) const;            // nome scelto dall'utente, altrimenti quello del plugin
    juce::String getSlotPluginName (int slot) const;
    juce::String getSlotManufacturer (int slot) const;
    juce::String getSlotCustomName (int slot) const;
    void setSlotCustomName (int slot, const juce::String& name);
    SlotKind getSlotKind (int slot) const;                // risolto: mai "automatic"
    SlotKind getSlotKindSetting (int slot) const;         // come l'ha scelto l'utente (anche "automatic")
    SlotKind guessSlotKind (int slot) const;              // ricavato da categoria e nome del plugin
    void setSlotKind (int slot, SlotKind);
    bool getSlotUserBypass (int slot) const;
    void setSlotUserBypass (int slot, bool bypassed);
    bool isSlotActive (int slot) const;          // suona davvero (né bypass né pulsante spento)
    bool isSlotControlledByButton (int slot) const;

    //==============================================================================
    // Pulsanti touch / MIDI
    const TouchButton& getButton (int index) const;

    /** Nome mostrato sul pedale: quello dei posti che controlla ("Drive", "Drive + Delay",
        "Drive + 2"); se non controlla posti pieni, la sua etichetta (BOOST, DRIVE...). */
    juce::String getButtonDisplayName (int index) const;
    void toggleButton (int index);
    void setButtonActive (int index, bool active);
    void setButtonLabel (int index, const juce::String& label);
    void setButtonControlsSlot (int index, int slot, bool controls);
    void setButtonMode (int index, ButtonMode mode);
    void storeScene (int index);      // salva nella scena lo stato on/off attuale dei posti
    void recallScene (int index);     // applica la scena (istantaneo, nessun plugin ricaricato)

    int getButtonCC (int index) const;      // -1 = nessuno (i pedali della voce non hanno un CC predefinito)
    int getTunerCC() const;
    int getTapTempoCC() const;
    int getNextPresetCC (int chain) const;
    int getPrevPresetCC (int chain) const;
    int getVoiceMuteCC() const;
    int getExpressionCC() const   { return expressionCC.load(); }   // pedale d'espressione (Whammy)
    MidiMode getMidiMode() const;
    void setMidiMode (MidiMode);

    //==============================================================================
    // Accordatore (solo la chitarra: muta solo la catena della chitarra)
    TunerProcessor& getTuner()                    { return *stages[guitarChain]; }
    bool isTunerActive() const                    { return tunerActive; }
    void setTunerActive (bool);

    //==============================================================================
    // Preset: uno per catena, indipendenti (lo stesso preset della voce resta con più preset della chitarra)
    juce::Array<juce::File> getPresetFiles (int chain) const;
    bool savePreset (int chain, const juce::File&);
    bool loadPreset (int chain, const juce::File&, juce::String& errors);
    void loadAdjacentPreset (int chain, int delta);
    void newEmptyPreset (int chain);
    juce::File getCurrentPresetFile (int chain) const   { return chains[(size_t) chain].presetFile; }
    juce::File getPresetFileByName (int chain, const juce::String& name) const;

    /** Rinomina il file del preset attuale (modifiche non salvate comprese: restano da salvare).
        Le scalette che lo usano (preset o voicePreset) e lastPreset seguono il nome nuovo. */
    bool renamePreset (int chain, const juce::String& newName, juce::String& error);
    /** Copia il file salvato del preset attuale con un altro nome; si resta sul preset attuale. */
    bool duplicatePreset (int chain, const juce::String& newName, juce::String& error);

    //==============================================================================
    // Scaletta: elenco ordinato di canzoni, ognuna con il suo preset. Quando è attiva,
    // < >, i CC avanti/indietro e il Program Change seguono la scaletta (senza ricominciare
    // dall'inizio alla fine). File .chainset (JSON) in Documents/ChainRig/Setlists.
    struct SetlistEntry
    {
        juce::String song;      // può essere vuoto: si mostra il nome del preset
        juce::String preset;    // nome del preset (file senza estensione): vale su Mac e Windows
        juce::String voicePreset;   // facoltativo: preset della voce per questa canzone (vuoto = la voce non cambia)
    };

    juce::File getSetlistFolder() const;
    juce::Array<juce::File> getSetlistFiles() const;
    bool isSetlistActive() const                  { return currentSetlistFile != juce::File(); }
    juce::File getCurrentSetlistFile() const      { return currentSetlistFile; }
    const juce::Array<SetlistEntry>& getSetlist() const { return setlist; }
    int getSetlistIndex() const                   { return setlistIndex; }   // -1: preset fuori scaletta
    juce::String getCurrentSongName() const;

    static juce::Array<SetlistEntry> readSetlist (const juce::File&);
    bool saveSetlist (const juce::File&, const juce::Array<SetlistEntry>&);   // la rende anche attiva
    static bool writeSetlistFile (const juce::File&, const juce::Array<SetlistEntry>&);   // scrive soltanto
    bool openSetlist (const juce::File&);
    void closeSetlist();
    bool loadSetlistEntry (int index, juce::String& errors);

    /** Vero se la catena è cambiata dall'ultimo salvataggio o caricamento
        (accendere/spegnere i pedali non conta: è l'uso normale dal vivo). */
    bool hasUnsavedChanges (int chain) const      { return chains[(size_t) chain].dirty; }

    /** Messaggio da mostrare all'avvio (ripristino dopo una chiusura inattesa), poi si svuota. */
    juce::String takeStartupMessage()             { return std::exchange (startupMessage, {}); }

    /** Tempo comunicato ai plugin di entrambe le catene (delay e riverberi sincronizzati).
        Salvato nel preset della chitarra: è il tempo della canzone. */
    double getBpm() const                         { return playHead.bpm.load(); }
    void setBpm (double bpm);

    /** Tap tempo (touch o pedale MIDI): la media degli ultimi intervalli diventa il BPM.
        Come i pedali, non conta come modifica non salvata. */
    void tapTempo();

    /** Ableton Link: tempo condiviso con altri programmi (impostazione "linkEnabled", spenta di base).
        TAP, BPM a mano e BPM dei preset si pubblicano; un tempo che arriva da Link diventa il BPM
        (come il TAP, non segna il preset come modificato) e non viene ripubblicato. */
    static bool isLinkAvailable()                 { return LinkSync::isAvailable(); }
    bool isLinkEnabled() const                    { return linkSync.isEnabled(); }
    void setLinkEnabled (bool);
    int getLinkPeers() const                      { return linkPeers; }

    /** Thread dell'interfaccia (dal timer; pubblico per le prove): un tempo arrivato da Link, i peer. */
    void pollLink();
    juce::String getCurrentPresetName (int chain) const;

    //==============================================================================
    // Varie
    int getInputChannel() const                   { return inputChannel; }
    void setInputChannel (int channelIndex);

    /** Ingresso del microfono: -1 = spento (predefinito: la catena della voce non suona). */
    int getVoiceInputChannel() const              { return voiceInputChannel; }
    void setVoiceInputChannel (int channelIndex);
    bool isVoiceConnected() const;                // ingresso impostato ed esistente sulla scheda

    /** Uscita della voce: sommata alla chitarra su 1-2, oppure separata su 3-4 (per il fonico). */
    enum class VoiceOutput { mix, separate };
    VoiceOutput getVoiceOutput() const            { return voiceOutput; }
    void setVoiceOutput (VoiceOutput);
    bool isVoiceOutputSeparate() const;           // separata e la scheda ha davvero le uscite 3-4
    /** Scelta della scheda all'avvio: finché non è confermata le uscite restano mute e la scheda
        scelta non viene salvata. Si chiede a ogni avvio (salvo "Don't ask again") e sempre se la scheda
        salvata manca o non si apre, o se sono il microfono e le casse del computer. */
    bool isAudioDeviceChoicePending() const       { return audioChoicePending; }
    /** Microfono o casse del computer (portatile, iMac, scheda integrata di Windows). */
    static bool isBuiltInAudioDevice (const juce::String& name, bool input);
    void requireAudioDeviceChoice();              // uscite mute finché non si chiama confirmAudioDevice
    void confirmAudioDevice (bool askAgainAtStartup);
    juce::String getMissingAudioDeviceName() const { return missingAudioDevice; }   // scheda salvata che non c'era
    bool getAskAudioDeviceAtStartup();
    void setAskAudioDeviceAtStartup (bool ask);

    int getNumDeviceOutputs() const;              // uscite che la scheda ha (non solo quelle attive)

    // Stadio d'ingresso di ogni catena: gain (salvato nelle impostazioni, non nel preset) e MUTE
    TunerProcessor& getInputStage (int chain)     { return *stages[(size_t) chain]; }
    float getInputGainDb (int chain) const        { return stages[(size_t) chain]->inputGainDb.load(); }
    void setInputGainDb (int chain, float db);
    bool isInputMuted (int chain) const           { return stages[(size_t) chain]->inputMuted.load(); }
    void setInputMuted (int chain, bool);

    /** Interfaccia: picco (lineare) all'uscita della catena dall'ultima lettura, poi azzera. */
    float takeChainPeak (int chain);

    /** Code di delay e riverberi al cambio preset: quelli che suonavano continuano
        (con le impostazioni vecchie, senza ingresso) e sfumano, mentre il preset nuovo è già attivo. */
    bool isSpilloverEnabled() const;
    void setSpilloverEnabled (bool);

    // Volume d'uscita generale (salvato nelle impostazioni). minOutputGainDb = muto.
    static constexpr float minOutputGainDb = -60.0f, maxOutputGainDb = 12.0f;
    float getOutputGainDb() const                 { return outputGainDb; }
    void setOutputGainDb (float db);
    int getNumDeviceInputs() const;
    juce::String getStatusText() const;

    /** Registratore dell'uscita: salva un WAV nella cartella Download. */
    Recorder& getRecorder()             { return recorder; }
    void saveSettings();

    /** Un messaggio come se arrivasse da una porta MIDI (prove: engine_test). */
    void injectMidi (const juce::MidiMessage& m)   { handleIncomingMidiMessage (nullptr, m); }

private:
    struct Slot
    {
        std::optional<juce::AudioProcessorGraph::NodeID> node;
        juce::PluginDescription description;   // quella usata per crearlo (salvata nei preset)
        bool userBypassed = false;
        juce::String customName;               // vuoto = nome del plugin
        SlotKind kind = SlotKind::automatic;
    };

    using NodeID = juce::AudioProcessorGraph::NodeID;
    using UpdateKind = juce::AudioProcessorGraph::UpdateKind;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void timerCallback() override;

    void handleControllerOnMessageThread (int cc, int value);
    static bool sameChain (int slotA, int slotB)  { return chainOfSlot (slotA) == chainOfSlot (slotB); }
    void installInSlot (int slot, std::unique_ptr<juce::AudioPluginInstance>, const juce::PluginDescription&, UpdateKind);
    void removeSlotNode (int slot, UpdateKind);
    void rewire();
    bool alignLatencies();   // vero se una latenza dichiarata è cambiata (serve un altro rebuild)
    void connectNodes (NodeID from, NodeID to, int maxDestChannels);
    void connectToOutput (NodeID from, int firstOutputChannel);
    void updateBypassStates();

    /** Un plugin con ingresso mono e uscita stereo, in bypass, lascia muto il canale destro
        (il bypass di JUCE copia solo i canali che hanno un ingresso). Dopo questi plugin c'è
        un piccolo nodo che, solo quando il posto è in bypass, copia il sinistro nel destro. */
    struct MonoBypassFix;

    /** Coda di un delay/riverbero del preset precedente: il plugin resta nel grafo senza
        ingresso, passa per un TailFader e va dritto all'uscita finché non è sfumato. */
    struct TailFader;
    struct Tail
    {
        NodeID plugin, fader;
        int chain = guitarChain;     // esce dove usciva la sua catena
        juce::uint32 removeAtMs = 0;
    };
    juce::Array<Tail> tails;
    void keepAsTail (int slot);
    void removeTail (int index, UpdateKind);
    void removeExpiredTails();
    std::array<MonoBypassFix*, totalSlots> monoFix {};
    juce::Array<NodeID> monoFixNodes;

    /** In fondo alla catena (prima dell'uscita, le code restano fuori): quando cambia l'ordine
        dei plugin, rewire() abbassa la catena, scambia il grafo e la rialza. Niente scatti.
        Misura anche il picco della catena e dichiara la latenza che allinea le catene (vedi rewire). */
    struct ChainFader;

    /** Riceve i cambi di parametro dei plugin di una catena (da qualsiasi thread: solo un flag). */
    struct PluginChangeFlag final : public juce::AudioProcessorListener
    {
        std::atomic<bool> changed { false };
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override   { changed = true; }
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override
        {
            if (d.parameterInfoChanged || d.programChanged || d.nonParameterStateChanged)
                changed = true;
        }
    };

    /** Lo stato di ogni catena che non sta nei posti e nei pedali. */
    struct ChainState
    {
        ChainFader* fader = nullptr;
        NodeID faderNode;
        juce::Array<NodeID> lastNodes;           // i nodi della catena all'ultimo rewire()
        juce::File presetFile;
        bool dirty = false;
        juce::uint32 ignorePluginChangesUntil = 0;
        PluginChangeFlag pluginChanges;
    };
    std::array<ChainState, numChains> chains;
    bool fadeOutChains (const std::array<bool, numChains>& which);
    void enableAllMidiInputs();
    static void configureBusLayout (juce::AudioPluginInstance&);
    std::unique_ptr<juce::AudioPluginInstance> createInstance (const juce::PluginDescription&, juce::String& error,
                                                               juce::PluginDescription& usedDescription);

    /** Senza un BPM i plugin VST3 ricevono "tempo non valido" (0): alcuni delay sincronizzati
        allora portano il tempo al massimo e sembrano un looper di 10-20 secondi. */
    struct TempoPlayHead final : public juce::AudioPlayHead
    {
        std::atomic<double> bpm { 120.0 };

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (bpm.load());
            info.setTimeSignature (TimeSignature { 4, 4 });
            info.setIsPlaying (false);
            return info;
        }
    };

    mutable juce::ApplicationProperties appProperties;
    TempoPlayHead playHead;                     // deve vivere più a lungo del grafo
    LinkSync linkSync;                          // e più a lungo del callback (Recorder)
    int linkPeers = 0;
    juce::AudioProcessorGraph graph;
    juce::AudioProcessorPlayer player;
    Recorder recorder { player };   // avvolge il player: è lui il callback della scheda audio

    NodeID inputNode, outputNode;
    std::array<TunerProcessor*, numChains> stages {};   // stadio d'ingresso: gain, MUTE, chiave; quello della chitarra è anche l'accordatore
    std::array<NodeID, numChains> stageNodes;

    // CC dei pedali in modo kill (-1 = nessuno), letti dal thread MIDI per tagliare subito senza passare
    // dal thread dell'interfaccia (che può essere occupato, per esempio mentre carica un preset)
    std::array<std::atomic<int>, numButtons> killCCs { -1, -1, -1, -1 };
    void refreshKillState();
    std::atomic<int> expressionCC { 11 };

    std::array<Slot, totalSlots> slots;
    std::array<TouchButton, totalButtons> buttons;
    bool tunerActive = false;
    int inputChannel = 0;
    int voiceInputChannel = -1;
    VoiceOutput voiceOutput = VoiceOutput::mix;

    juce::File currentSetlistFile;
    juce::Array<SetlistEntry> setlist;
    int setlistIndex = -1;
    void syncSetlistIndex();
    void saveSetlistPosition();

    juce::StringArray knownMidiInputs;
    juce::String missingAudioDevice;
    bool audioChoicePending = false;         // finestra della scheda aperta all'avvio, uscite mute
    juce::String lastAudioSetupKey;          // per riconoscere i change message dovuti solo al MIDI
    juce::String getAudioSetupKey() const;
    float outputGainDb = 0.0f;
    juce::Array<juce::uint32> tapTimes;

    // Preset come dati (usati sia per i file .chainrig sia per il recupero). Nel file gli indici dei posti
    // e dei pedali sono quelli della catena (0-9, 0-3), uguali per chitarra e voce.
    juce::var createPresetState (int chain) const;
    bool loadPresetState (int chain, const juce::var& root, juce::String& errors, const juce::String& nameForLog);

    // Modifiche non salvate e recupero dopo una chiusura inattesa
    void markDirty (int chain);
    void markClean (int chain);
    void listenTo (int chain, juce::AudioProcessorGraph::NodeID);
    void stopListening (int chain, juce::AudioProcessor&);
    juce::File getRecoveryFile() const;
    void writeRecoveryIfNeeded();
    bool restoreFromRecovery();

    bool recoveryPending = false;
    juce::uint32 lastRecoveryWrite = 0;
    juce::String startupMessage;

    // Stato della scheda letto solo quando cambia: interrogare CoreAudio/ASIO di continuo
    // dal thread dell'interfaccia può disturbare il thread audio
    void updateDeviceInfo();
    void checkAudioHealth();
    juce::String deviceName;
    double deviceSampleRate = 0.0, deviceLatencyMs = 0.0;
    int deviceBufferSize = 0;

    float recentPeakLoad = 0.0f;              // carico massimo negli ultimi 2 s
    juce::Array<float> loadWindow;            // ultime letture (ogni 500 ms)
    int loggedXruns = 0, loggedOverloads = 0, loggedLate = 0;
    int timerTicks = 0;

    JUCE_DECLARE_WEAK_REFERENCEABLE (Engine)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Engine)
};
