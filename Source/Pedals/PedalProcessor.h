#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "../BuiltInParameter.h"
#include "Artwork.h"
#include "InputKey.h"

//==============================================================================
/** Base dei pedali integrati (modelli di circuiti analogici). Fa il lavoro ripetitivo di
    AudioPluginInstance: descrizione, manopole come parametri, stato XML, oversampling.
    Suona il canale sinistro (la chitarra) e lo manda su entrambe le uscite, come il posto NAM.

    Ogni pedale scrive solo prepareCircuit() e processCircuit(), che lavorano alla frequenza
    sovracampionata, in volt: 1.0 digitale = 1 V di picco all'ingresso del pedale. */
class PedalProcessor : public juce::AudioPluginInstance
{
public:
    /** Aspetto della finestra del pedale: il corpo, l'inchiostro delle scritte, le manopole. */
    struct Look
    {
        juce::Colour enclosureTop    { 0xff3a3d42 }, enclosureBottom { 0xff26282c };
        juce::Colour ink             { 0xffd8d4cb };   // scritte incise sul corpo
        juce::Colour knob            { 0xff141414 }, pointer { 0xfff0ece2 };
        juce::Colour led             { 0xffff3b2f };
        bool brushed = false;                         // righe orizzontali da metallo spazzolato
        juce::String subtitle;                        // riga piccola sotto il nome
        Artwork::Drawing emblem;                      // disegno inciso tra i comandi e il nome
        float wear = 0.0f;                            // 0 nuovo ... 1 molto consumato

        // pedale verticale (PedalArt): manopole per fila dall'alto (vuoto = automatico, al massimo 4
        // per fila) e grandezza di ogni manopola rispetto alle altre della fila (vuoto = tutte 1)
        std::vector<int> knobRows;
        std::vector<float> knobScale;

        // un colore per ogni manopola, nell'ordine dei parametri (vuoto o mancante = `knob`); la linea di
        // riferimento resta `pointer`
        std::vector<juce::Colour> knobColours;

        juce::Colour knobColour (int index) const
        {
            return index >= 0 && index < (int) knobColours.size() ? knobColours[(size_t) index] : knob;
        }
    };

    /** Selettore a più posizioni (es. RATIO 2:1 / 4:1 / 10:1): parametro 0 … n-1. */
    struct Selector
    {
        BuiltInParameter* parameter = nullptr;
        juce::StringArray choices;
        int getIndex() const   { return juce::roundToInt (parameter->get()); }
    };

    /** Comando del pannello laterale (es. le voci del Vocal Harmonizer): troppi per il corpo del pedale,
        non disegnati da PedalArt né nella miniatura del posto. `group` = colonna del pannello (una per voce),
        `choices` vuoto = manopola 0-10, altrimenti selettore; `group` -1 = in cima al pannello, accanto alla
        riga di stato (es. MODE e LEARN). Salvati nello stato come gli altri. */
    struct PanelControl
    {
        BuiltInParameter* parameter = nullptr;
        juce::StringArray choices;
        int group = 0;
        bool isSelector() const   { return ! choices.isEmpty(); }
        int getIndex() const      { return juce::roundToInt (parameter->get()); }
    };

    struct Info
    {
        juce::String identifier;       // non cambiarlo mai dopo un rilascio: i preset lo usano
        juce::String name;             // compare nel posto
        juce::String descriptiveName;  // decide anche il tipo del posto (Engine::guessSlotKind)
        juce::String category;
        juce::String menuCategory;     // sottomenu "Built-in effects"
        int uniqueId = 0;              // 4 caratteri; mai cambiarlo dopo un rilascio
        int oversamplingOrder = 2;     // 2^order: 2 = 4x
        bool stereoOutput = false;     // true: processCircuitStereo (ingresso mono, due uscite)
        bool acceptsMidi = false;      // true: riceve le note del MidiBuffer (handleMidi), es. il Vocoder nei plugin
        Look look;
    };

    explicit PedalProcessor (Info);

    static juce::PluginDescription describe (const Info&);
    const Info& getInfo() const                               { return info; }

    /** Cambia l'oversampling (2^order) dal prossimo prepareToPlay. Per i plugin AU/VST3: la copia
        usata nei bounce offline gira con un ordine in più. */
    void setOversamplingOrder (int order)                     { info.oversamplingOrder = order; }

    /** Da quale ingresso leggere la chiave (InputKey): la catena in cui sta il posto (0 chitarra, 1 voce). */
    void setInputKeySource (int source)                       { inputKeySource = juce::jlimit (0, InputKey::numSources - 1, source); }
    int getInputKeySource() const                             { return inputKeySource.load(); }
    const juce::Array<BuiltInParameter*>& getKnobs() const   { return knobs; }
    const juce::Array<BuiltInParameter*>& getSwitches() const { return switches; }
    const std::vector<Selector>& getSelectors() const         { return selectors; }
    const juce::Array<BuiltInParameter*>& getFaders() const   { return faders; }
    const std::vector<PanelControl>& getPanelControls() const { return panel; }
    /** Titoli delle colonne del pannello laterale (es. "VOICE 1"). */
    virtual juce::String getPanelGroupName (int group) const  { return juce::String (group + 1); }
    /** Riga di stato mostrata in cima al pannello laterale (es. tonalità e accordo). Thread dell'interfaccia. */
    virtual juce::String getPanelStatus() const               { return {}; }
    /** Chiamata 10 volte al secondo dalla finestra aperta (thread dell'interfaccia): azioni che cambiano
        parametri dopo un'analisi, es. LEARN del Vocal Harmonizer. */
    virtual void editorTick()                                 {}
    /** Chiamata quando la finestra del pedale si chiude (thread dell'interfaccia). */
    virtual void editorClosed()                               {}
    /** Testo del valore di un comando del pannello laterale (es. "+12 c", "L 40"). */
    virtual juce::String getPanelValueText (const PanelControl& c) const
    {
        return c.isSelector() ? c.choices[c.getIndex()] : juce::String (c.parameter->get(), 1);
    }

    /** Preset di fabbrica del pedale (elemento PRESET nella finestra, al posto dell'interruttore a pedale
        disegnato, e programmi nei plugin AU/VST3). Valori veri (manopole 0-10, selettori = indice) per ID;
        i comandi non elencati tornano al predefinito, tranne quelli che il pedale tiene (keepsOnPreset). */
    struct FactoryPreset
    {
        juce::String name;
        std::vector<std::pair<juce::String, float>> values;
    };

    virtual const std::vector<FactoryPreset>& getFactoryPresets() const
    {
        static const std::vector<FactoryPreset> none;
        return none;
    }
    /** Comandi che un preset non tocca (es. KEY e SCALE dell'armonizzatore: sono della canzone). */
    virtual bool keepsOnPreset (const juce::String& /*parameterID*/) const { return false; }
    /** Imposta i comandi del preset, con i gesti (thread dell'interfaccia). */
    void applyFactoryPreset (int index);
    /** Il preset i cui valori coincidono con i comandi attuali, -1 = nessuno (modificato a mano). */
    int findFactoryPreset() const;

    /** Tutti i comandi (manopole, interruttori, selettori): per gli strumenti di prova. */
    juce::Array<BuiltInParameter*> getControls() const;

    /** Per le prove offline (pedal_lab_render): statistiche del modello, es. iterazioni del solutore. */
    virtual juce::String getDiagnostics() const               { return {}; }

    /** Pedali che sanno lavorare "tieni premuto" (pedale grande in modo HOLD): non vengono messi in bypass,
        ricevono `holdState` e fanno da soli la dissolvenza (es. Rainbow Console). Gli altri vengono accesi
        e spenti dal bypass mentre il pedale grande è premuto. */
    virtual bool supportsHold() const                         { return false; }

    /** Scritto da Engine::updateBypassStates (thread dell'interfaccia), letto dal thread audio una volta per
        blocco: 0 = non su un pedale HOLD, 1 = su un pedale HOLD rilasciato, 2 = premuto. */
    std::atomic<int> holdState { 0 };

    /** Valore mostrato dalla manopola nella finestra (0-10). Di solito il parametro; un pedale può
        mostrare altro (es. il pedale d'espressione MIDI che comanda la manopola al suo posto). */
    virtual float getKnobDisplayValue (int index) const       { return knobs[index]->get(); }

    //==============================================================================
    const juce::String getName() const override              { return info.name; }
    void fillInPluginDescription (juce::PluginDescription& d) const override { d = describe (info); }

    void prepareToPlay (double sampleRate, int maximumBlockSize) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    bool isBusesLayoutSupported (const BusesLayout&) const override;

    double getTailLengthSeconds() const override             { return 0.0; }
    bool acceptsMidi() const override                        { return info.acceptsMidi; }
    bool producesMidi() const override                       { return false; }
    juce::AudioProcessorEditor* createEditor() override;     // PedalEditor.cpp
    bool hasEditor() const override                          { return true; }
    int getNumPrograms() override                            { return juce::jmax (1, (int) getFactoryPresets().size()); }
    int getCurrentProgram() override                         { return juce::jmax (0, findFactoryPreset()); }
    void setCurrentProgram (int index) override              { applyFactoryPreset (index); }
    const juce::String getProgramName (int index) override
    {
        const auto& presets = getFactoryPresets();
        return juce::isPositiveAndBelow (index, (int) presets.size()) ? presets[(size_t) index].name : juce::String();
    }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

protected:
    /** Manopola 0-10 come sul pedale. */
    BuiltInParameter* addKnob (const juce::String& id, const juce::String& name, float defaultValue);

    /** Interruttore acceso/spento (nella finestra: un pulsante con la spia sotto le manopole). */
    BuiltInParameter* addSwitch (const juce::String& id, const juce::String& name, bool defaultOn);

    /** Selettore a più posizioni (nella finestra: un pulsante che passa alla posizione dopo). */
    BuiltInParameter* addSelector (const juce::String& id, const juce::String& name,
                                   const juce::StringArray& choices, int defaultIndex);

    /** Cursore verticale (es. le bande di un equalizzatore grafico), da minValue a maxValue; nella
        finestra una fila di cursori sotto le manopole, con la scala incisa a sinistra. */
    BuiltInParameter* addFader (const juce::String& id, const juce::String& name, float minValue, float maxValue,
                                float defaultValue, const juce::String& unit = {});

    /** Comandi del pannello laterale: manopola 0-10 o selettore (choices non vuoto). */
    BuiltInParameter* addPanelKnob (const juce::String& id, const juce::String& name, float defaultValue, int group);
    BuiltInParameter* addPanelSelector (const juce::String& id, const juce::String& name,
                                        const juce::StringArray& choices, int defaultIndex, int group);

    /** Thread audio fermo. rate = frequenza sovracampionata. */
    virtual void prepareCircuit (double rate) = 0;
    /** Thread audio: n campioni mono alla frequenza sovracampionata, in volt, sul posto. */
    virtual void processCircuit (float* samples, int n) = 0;

    /** Solo con Info::acceptsMidi: i messaggi MIDI del blocco, prima dell'audio (thread audio). */
    virtual void handleMidi (const juce::MidiBuffer&) {}

    /** Solo con Info::stereoOutput: `left` contiene l'ingresso (mono) e riceve l'uscita sinistra,
        `right` riceve l'uscita destra. */
    virtual void processCircuitStereo (float* left, float* right, int n)
    {
        processCircuit (left, n);
        std::copy (left, left + n, right);
    }

private:
    std::atomic<int> inputKeySource { 0 };
    Info info;
    juce::Array<BuiltInParameter*> knobs, switches, faders;
    std::vector<Selector> selectors;
    std::vector<PanelControl> panel;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    int preparedBlock = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PedalProcessor)
};
