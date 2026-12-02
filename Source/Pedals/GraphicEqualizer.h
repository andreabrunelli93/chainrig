#pragma once

#include "PedalProcessor.h"
#include "CircuitModel.h"

//==============================================================================
/** Equalizzatore grafico a 7 bande (netlist `.claude/circuits/ge7.cir`, valori del file LTspice di
    cushychicken ricavato dallo schema di fabbrica):
      ingresso non invertente con enfasi (guadagno 1 in continua, 11 sopra circa 2 kHz: 4k7 / 470 + 15 nF);
      LEVEL: cursore 10k tra i due ingressi di un op-amp con 10k di retroazione e 10k in serie, cursore
      a massa attraverso 2k2 + 10 µF (±15 dB);
      bande: sommatore (3k3 / 3k3) con un cursore 10k per banda tra i due ingressi; il cursore va a un
      circuito risonante serie verso Vref: giratore (C grande in serie, C piccolo + 100k / 82k e un
      inseguitore con 330 Ω = induttanza R C R) per 100 Hz … 3,2 kHz, 47 nF + 820 Ω per 6,4 kHz;
      de-enfasi (4k7, 15 nF + 470 Ω) e inseguitore d'uscita.
    Lineare, con i limiti degli op-amp (4558 a 9 V) all'uscita dei tre stadi. I cursori sono lineari:
    la scala ±15 dB incisa sul pedale è la posizione, non il guadagno esatto. */
class GraphicEqualizer final : public PedalProcessor
{
public:
    GraphicEqualizer();

    static Info getInfo();
    static constexpr double inputVolts = 2.5;
    static constexpr int numBands = 7;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    void applySliders (bool force);

    std::array<BuiltInParameter*, numBands> bands {};
    BuiltInParameter* level = nullptr;
    std::array<juce::SmoothedValue<float>, numBands + 1> smoothed;

    CircuitModel<2, 1, 1> input;      // enfasi
    CircuitModel<1, 1, 1> levelStage; // LEVEL
    CircuitModel<13, 1, 1> eq;        // sommatore e bande
    CircuitModel<4, 1, 1> output;     // de-enfasi e uscita
    std::array<int, numBands> bandToFeedback {}, bandToInput {};
    int levelToFeedback = 0, levelToInput = 0, untilUpdate = 0;
    bool labMoving = false;
    double labJitter = 0.0;
};
