#pragma once

#include "PedalProcessor.h"
#include "VibeControl.h"

//==============================================================================
/** Uni-Vibe (netlist `.claude/circuits/uni-vibe.cir`, scheda `uni-vibe.md`): phaser a quattro stadi a transistor
    discreti con fotoresistenze illuminate da una lampada a incandescenza.
      ingresso R1 22k / R2 47k, preamp Q1-Q3 (op-amp discreto, guadagno 1 + R10/R11 = 3,75);
      quattro reti: Cp dal collettore precedente e (C_DC 1 µF + LDR + 4k7) dall'emettitore precedente verso la
      base dello stadio dopo, con la polarizzazione 100k e il bootstrap 1 µF dall'emettitore di quello stadio
      (tre nodi risolti in forma chiusa a ogni campione: gli LDR cambiano sempre). Stadi Darlington inseguitore
      + invertitore: emettitore = alfa · base, collettore = -beta · base, alfa e beta dai componenti (re 70 ohm,
      carico del bootstrap: alfa 0,983, beta 1,125; preamp beta 1,084; Q10 alfa 0,99), dentro i valori misurati
      da DAFx 2019 (0,95-1,01 e 1,09-1,11). Taglio morbido asimmetrico sulla base di ogni stadio dai punti di
      lavoro (collettore saturato a +3,8 V, collettore all'alimentazione a -3,0 V);
      mixer: CHORUS = pulito + sfasato (100k ciascuno), VIBRATO = solo sfasato (R14 47k / R15 220k), VOLUME 100k B.
    LFO, lampada e LDR in VibeControl (SPEED anche dal pedale d'espressione MIDI, CANCEL = lampada spenta). */
class OpticalVibe final : public PedalProcessor
{
public:
    OpticalVibe();

    static Info getInfo();
    static constexpr double inputVolts = 2.5;

    juce::String getDiagnostics() const override;
    float getKnobDisplayValue (int index) const override;
    const std::vector<FactoryPreset>& getFactoryPresets() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    BuiltInParameter* speed = nullptr;
    BuiltInParameter* intensity = nullptr;
    BuiltInParameter* volume = nullptr;
    BuiltInParameter* mode = nullptr;
    BuiltInParameter* cancel = nullptr;

    float currentSpeed() const noexcept;

    struct Stage { double hD = 0.0, hP = 0.0, hS = 0.0; };
    std::array<Stage, 4> stages;
    VibeControl control;

    double rate = 48000.0, gD = 0.0, gS = 0.0;
    std::array<double, 4> gP {};
    double inHpState = 0.0, inHpCoeff = 0.0, outHpState = 0.0, outHpCoeff = 0.0;
    juce::SmoothedValue<double> volumeSmoothed, chorusSmoothed;
    double ldrLow = 1e12, ldrHigh = 0.0;
    std::array<double, 4> labLdr {};   // solo prove: CHAINRIG_LAB_LDR = resistenze fisse (lampada ferma)
    bool labFixed = false;
};
