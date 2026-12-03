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
    };

    /** Selettore a più posizioni (es. RATIO 2:1 / 4:1 / 10:1): parametro 0 … n-1. */
    struct Selector
    {
        BuiltInParameter* parameter = nullptr;
        juce::StringArray choices;
        int getIndex() const   { return juce::roundToInt (parameter->get()); }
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

    /** Tutti i comandi (manopole, interruttori, selettori): per gli strumenti di prova. */
    juce::Array<BuiltInParameter*> getControls() const;

    /** Per le prove offline (pedal_lab_render): statistiche del modello, es. iterazioni del solutore. */
    virtual juce::String getDiagnostics() const               { return {}; }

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
    bool acceptsMidi() const override                        { return false; }
    bool producesMidi() const override                       { return false; }
    juce::AudioProcessorEditor* createEditor() override;     // PedalEditor.cpp
    bool hasEditor() const override                          { return true; }
    int getNumPrograms() override                            { return 1; }
    int getCurrentProgram() override                         { return 0; }
    void setCurrentProgram (int) override                    {}
    const juce::String getProgramName (int) override         { return {}; }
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

    /** Thread audio fermo. rate = frequenza sovracampionata. */
    virtual void prepareCircuit (double rate) = 0;
    /** Thread audio: n campioni mono alla frequenza sovracampionata, in volt, sul posto. */
    virtual void processCircuit (float* samples, int n) = 0;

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
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    int preparedBlock = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PedalProcessor)
};
