#pragma once

#include "PedalProcessor.h"

//==============================================================================
/** Pedale glitch (progetto originale, l'idea di moduli in serie con una manopola ciascuno viene dai
    multieffetti "texture"): CRUSH -> STUTTER -> REVERSE -> TAPE, poi MIX.

    CRUSH riduce bit (12 -> 3) e frequenza di campionamento (tenuta a 48 kHz -> ~2 kHz, in Hz: suona uguale a
    ogni frequenza della scheda) ed è sempre attivo. Gli altri tre sono eventi: il tempo è diviso in fette lunghe
    SIZE (dal BPM del preset; ChainRig non ha una posizione nella battuta, quindi la griglia parte dall'avvio e
    non dal primo tempo) e all'inizio di ogni fetta si estrae se diventa una ripetizione (STUTTER), un pezzo al
    contrario (REVERSE) o un guasto del nastro (TAPE: frenata, ondeggiamento o buchi). Le manopole sono le
    probabilità; CHAOS varia la lunghezza delle fette, le suddivisioni della ripetizione e la profondità di CRUSH.

    Tutto legge da una memoria dell'ingresso (dopo CRUSH) con due testine: ogni salto della posizione di lettura
    (inizio fetta, giunture della ripetizione, ritorno dal contrario o dalla frenata) è un incrocio a coseno di
    pochi ms, così non ci sono click. Numeri casuali con seme fisso, estratti solo ai confini delle fette
    contati in campioni: lo stesso ingresso dà sempre la stessa uscita, a qualunque misura di blocco. */
class RainbowConsole final : public PedalProcessor
{
public:
    RainbowConsole();

    static Info getInfo();
    static const juce::StringArray& sizeNames();

    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool supportsHold() const override   { return true; }
    using PedalProcessor::processBlockBypassed;
    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    enum class Mode { live, stutter, reverse, tapeStop, warble, dropout };

    struct Head
    {
        Mode mode = Mode::live;
        double pos = 0.0;      // posizione assoluta di lettura (campioni scritti)
        double rate = 1.0;     // passo per campione
        // ripetizione
        juce::int64 loopStart = 0;
        int loopLength = 1;
        // ondeggiamento: ritardo = depth (1 - cos (2 pi f t))
        double depth = 0.0, phase = 0.0, phaseStep = 0.0;
        double gain = 1.0;     // frenata e buchi del nastro
    };

    void readBpm();
    void startSlice();
    void jump (const Head& next, bool seam = false);
    double readHistory (double pos) const noexcept;
    double headValue (const Head& h) const noexcept;
    void advanceHead (Head& h) noexcept;
    void updateCurrent() noexcept;
    static Head plain (const Head& h, juce::int64 now) noexcept;
    float crush (float x) noexcept;
    void writeBypassed (const float* x, int n);

    BuiltInParameter* crushKnob = nullptr;
    BuiltInParameter* stutterKnob = nullptr;
    BuiltInParameter* reverseKnob = nullptr;
    BuiltInParameter* tapeKnob = nullptr;
    BuiltInParameter* chaosKnob = nullptr;
    BuiltInParameter* mixKnob = nullptr;
    BuiltInParameter* sizeSelector = nullptr;

    double sampleRate = 48000.0, bpm = 120.0;
    std::vector<float> history;
    int historyMask = 0;
    juce::int64 written = 0;           // campioni scritti nella memoria (il prossimo va in written)
    juce::int64 sliceLeft = 0, sliceLength = 1, sliceElapsed = 0;
    juce::Random random;

    Head current, previous;
    int fadeLength = 1, fadeCount = 0;
    bool fading = false;

    // TAPE, buchi: inizio e fine (campioni dall'inizio della fetta)
    std::array<std::pair<juce::int64, juce::int64>, 3> dropouts {};
    int dropoutCount = 0;
    double dropoutRamp = 0.0;

    // CRUSH
    double crushAmount = 0.0, crushStep = 0.0, holdPhase = 0.0, holdStep = 1.0;
    float heldSample = 0.0f;

    juce::SmoothedValue<float> mixGain;

    // pedale grande HOLD: rilasciato = asciutto (dissolvenza `engage`), premuto = ogni fetta è un evento
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> engage;
    bool holdAttached = false, held = false;
    std::vector<std::pair<juce::int64, juce::int64>> labHold;   // CHAINRIG_LAB_HOLD (solo prove): intervalli premuti

    // diagnostica
    std::atomic<int> slices { 0 }, stutters { 0 }, reverses { 0 }, tapes { 0 };
};
