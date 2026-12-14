#pragma once

#include "PedalProcessor.h"

//==============================================================================
/** "Megaphone": voce da megafono, radio, telefono o walkie-talkie (progetto originale, non la replica
    di un circuito). Lavora in dBFS (1,0 = 0 dBFS).
      ingresso -> livellatore (porta la voce a un livello fisso, così DRIVE fa sempre lo stesso effetto)
      -> banda (passa-alto e passa-basso attorno a TONE, larghezza BAND; base del modo)
      -> colore del modo (risonanze della tromba del megafono, campane) -> DRIVE (saturazione del modo)
      -> secondo filtro (l'altoparlante piccolo) + rumore (NOISE, solo mentre si canta)
      -> espansore (abbassa la stanza nelle pause) -> MIX con l'asciutto -> LEVEL
    MODE: Megaphone, Radio (con crepitii), Telephone (8 bit mu-law), Walkie (fruscio a fine frase). */
class LoFiVoice final : public PedalProcessor
{
public:
    LoFiVoice();

    static Info getInfo();

    const std::vector<FactoryPreset>& getFactoryPresets() const override;
    juce::String getDiagnostics() const override;

    enum Mode { megaphone = 0, radio, telephone, walkie, numModes };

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

    void updateFilters (int mode);
    double nextRandom() noexcept;    // -1 … 1, seme fisso

    BuiltInParameter* drive = nullptr;
    BuiltInParameter* tone = nullptr;
    BuiltInParameter* band = nullptr;
    BuiltInParameter* noise = nullptr;
    BuiltInParameter* mix = nullptr;
    BuiltInParameter* level = nullptr;
    BuiltInParameter* mode = nullptr;
    juce::SmoothedValue<float> driveS, toneS, bandS, noiseS, mixS, levelS;

    // banda prima della saturazione (passa-alto e passa-basso, due sezioni ciascuno), colore del modo,
    // altoparlante dopo la saturazione
    Biquad preHigh[2], preLow[2], colour[2], postHigh, postLow[2];
    double sampleRate = 96000.0;
    int currentMode = -1, untilFilterUpdate = 0;
    bool filtersWereMoving = false;

    // tromba del megafono: pettine con retroazione corto (linea di ritardo)
    std::vector<float> horn;
    int hornWrite = 0;
    double hornDelay = 0.0;

    // livellatore, porta d'ingresso (rumore e walkie), espansore
    double levelPower = 0.0, levelReduction = 0.0;
    double levelPowerCoeff = 0, levelAttack = 0, levelRelease = 0;
    double envelope = 0.0, envAttack = 0, envRelease = 0;
    double squelch = 0.0, squelchAttack = 0, squelchRelease = 0;
    bool gateOpen = false;
    int gateHold = 0, gateOpenFor = 0, holdSamples = 0, minPhraseSamples = 0;
    int burstLeft = 0, burstLength = 0, burstFade = 0;   // fruscio del walkie-talkie a fine frase
    double crackleChance = 0.0;
    juce::uint64 randomState = 0x1f3a5c7e9b2d4861ull;

    double maxReduction = 0.0;
    int bursts = 0;
};
