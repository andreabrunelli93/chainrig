#pragma once

#include "PedalProcessor.h"
#include "RbjBiquad.h"

//==============================================================================
/** Preamp per chitarra acustica con pickup piezo (progetto originale, non la replica di un pedale):
      LOW CUT -> BODY (risonanze del corpo, 4 forme) -> NOTCH -> EQ (BASS, LOW MID e HIGH MID con
      frequenza, TREBLE) -> compressore leggero -> LEVEL -> PHASE
    Il piezo sotto la sella misura la forza della corda sul ponte: suono duro, senza la cassa. BODY
    aggiunge in serie le campane dei modi del corpo (aria, tavola, fondo), PIEZO (pannello laterale) la
    correzione del piezo; a 0 sono esattamente piatti. Il livello è compensato in modo che BODY e PIEZO
    non cambino il volume medio (energia uguale per ottava da 80 Hz a 8 kHz). Lavora in dBFS (1,0 = 0 dBFS). */
class AcousticPreamp final : public PedalProcessor
{
public:
    AcousticPreamp();

    static Info getInfo();

    const std::vector<FactoryPreset>& getFactoryPresets() const override;
    juce::String getDiagnostics() const override;
    juce::String getPanelGroupName (int group) const override;
    juce::String getPanelValueText (const PanelControl&) const override;
    juce::String getPanelStatus() const override;

    static constexpr int numShapes = 4;
    static constexpr int maxBodyBands = 13;

    /** Guadagno della compensazione (dB) per forma, BODY e PIEZO, interpolato tra i passi interi. */
    double bodyMakeupDb (int shape, double body, double piezo) const noexcept;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    /** Campane del corpo in forma "1 + (g - 1) x passa-banda" (scaffale: passa-alto del primo ordine):
        i filtri dipendono solo dalla forma, BODY e PIEZO cambiano solo i guadagni g. Così muovere BODY mentre si
        suona non disturba lo stato di risonanze strette (con le campane RBJ ricalcolate: salti). */
    struct BodyChain
    {
        Rbj::Biquad bands[maxBodyBands];
        double tenDb[maxBodyBands] {};   // guadagno della campana a BODY (o PIEZO) 10
        bool piezo[maxBodyBands] {};     // campana della correzione del piezo: segue PIEZO, non BODY
        double gainMinusOne[maxBodyBands] {};
        int count = 0;
        int shape = 0;
        double process (double x) noexcept
        {
            for (int k = 0; k < count; ++k)
                x += gainMinusOne[k] * bands[k].process (x);
            return x;
        }
        void reset() noexcept   { for (auto& b : bands) b.reset(); }
    };

    void setShape (BodyChain&, int shape) const;
    static void setBodyGains (BodyChain&, double body, double piezo) noexcept;
    void updateEq();
    void updateNotch();
    int currentShape() const noexcept;

    BuiltInParameter* body = nullptr;
    BuiltInParameter* comp = nullptr;
    BuiltInParameter* level = nullptr;
    BuiltInParameter* lowCut = nullptr;
    BuiltInParameter* bass = nullptr;
    BuiltInParameter* lowMid = nullptr;
    BuiltInParameter* lowFreq = nullptr;
    BuiltInParameter* highMid = nullptr;
    BuiltInParameter* highFreq = nullptr;
    BuiltInParameter* treble = nullptr;
    BuiltInParameter* piezo = nullptr;
    BuiltInParameter* notchFreq = nullptr;
    BuiltInParameter* shape = nullptr;
    BuiltInParameter* notchOn = nullptr;
    BuiltInParameter* phase = nullptr;
    juce::SmoothedValue<float> bodyS, piezoS, compS, levelS, lowCutS, bassS, lowMidS, lowFreqS, highMidS, highFreqS, trebleS, notchFreqS;

    Rbj::Biquad highPass, bassShelf, lowMidBell, highMidBell, trebleShelf, notchFilter;
    BodyChain bodyChains[2];
    int activeChain = 0;
    double shapeFade = 1.0, shapeFadeStep = 0.0;     // 1 = nessun cambio di forma in corso
    double notchMix = 0.0, notchStep = 0.0;          // 0 = spento, 1 = acceso (dissolvenza a coseno)
    double phasePos = 0.0, phaseStep = 0.0;          // 0 = diritto, 1 = invertito (polarità cos(pi * pos))

    double makeupTable[numShapes][11][11] {};   // [forma][BODY][PIEZO]
    double sampleRate = 48000.0;
    double compPower = 0.0, compReduction = 0.0;
    double compPowerCoeff = 0, compAttack = 0, compRelease = 0;
    int untilFastUpdate = 0, untilEqUpdate = 0;
    bool fastWereMoving = false, eqWereMoving = false, bodyWasMoving = false;

    double maxCompReduction = 0.0;
};
