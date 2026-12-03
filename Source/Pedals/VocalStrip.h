#pragma once

#include "PedalProcessor.h"

//==============================================================================
/** Canale per la voce (progetto originale, non la replica di un circuito):
      LOW CUT (passa-alto 12 dB/ottava) -> EQ (LOW, MID con frequenza, PRESENCE, AIR)
      -> compressore (3:1, ginocchio morbido, una manopola) -> de-esser -> LEVEL
    Il de-esser divide il segnale con un incrocio Linkwitz-Riley a 5 kHz e abbassa solo la banda
    alta quando la sua energia si avvicina a quella di tutto il segnale (una "s"): una vocale forte,
    con poca energia sopra 5 kHz, non lo fa intervenire. Lavora in dBFS (1,0 = 0 dBFS). */
class VocalStrip final : public PedalProcessor
{
public:
    VocalStrip();

    static Info getInfo();

    float getGainReductionDb() const noexcept   { return compReductionDb.load(); }
    float getDeEssReductionDb() const noexcept  { return deEssReductionDb.load(); }
    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double process (double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void reset() noexcept   { z1 = z2 = 0; }
    };

    void updateFilters();

    BuiltInParameter* lowCut = nullptr;
    BuiltInParameter* comp = nullptr;
    BuiltInParameter* deEss = nullptr;
    BuiltInParameter* low = nullptr;
    BuiltInParameter* midFreq = nullptr;
    BuiltInParameter* mid = nullptr;
    BuiltInParameter* presence = nullptr;
    BuiltInParameter* air = nullptr;
    BuiltInParameter* level = nullptr;
    juce::SmoothedValue<float> lowCutS, compS, deEssS, lowS, midFreqS, midS, presenceS, airS, levelS;

    Biquad highPass, lowShelf, midBell, presenceBell, airShelf;
    Biquad splitLow[2], splitHigh[2];     // Linkwitz-Riley del 4° ordine = due Butterworth in serie
    double sampleRate = 48000.0;
    double compPower = 0.0, compReduction = 0.0;
    double highPower = 0.0, fullPower = 0.0, deEssReduction = 0.0;
    double compPowerCoeff = 0, compAttack = 0, compRelease = 0, deEssPowerCoeff = 0, deEssAttack = 0, deEssRelease = 0;
    int untilFilterUpdate = 0;
    bool filtersWereMoving = false;

    std::atomic<float> compReductionDb { 0.0f }, deEssReductionDb { 0.0f };
    double maxCompReduction = 0.0, maxDeEssReduction = 0.0;
};
