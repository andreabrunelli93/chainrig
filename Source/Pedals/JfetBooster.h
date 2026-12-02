#pragma once

#include "PedalProcessor.h"
#include "NonlinearCircuit.h"

//==============================================================================
/** Booster a JFET (netlist `.claude/circuits/ep-booster.cir`):
      ingresso 1M, 47 nF + 33k sul gate (1M a massa);
      JFET 2N5457 a source comune: drain 8,2k verso la 8,4 V (9 V meno il diodo di protezione),
      source 4,7k a massa e, attraverso 10 µF, il BOOST (reostato C10k): BOOST al massimo mette il
      source a massa per il segnale e dà tutto il guadagno;
      10 µF, 1k e 15k (cortocircuitata da BRIGHT) con 3,3 nF a massa sulla base dell'inseguitore
      (1M verso Vref): passa-basso a ~5,4 kHz con BRIGHT acceso, ~2,1 kHz spento ("vintage");
      inseguitore a transistor (ideale, con i limiti dell'alimentazione), 10 µF, 100 Ω, 18k
      (cortocircuitata da +3dB) su 47k.
    Il JFET è il modello quadratico (zona lineare, saturazione, diodo di gate): quando lo si spinge
    taglia prima in alto (il drain arriva all'alimentazione) che in basso, come il pedale vero. */
class JfetBooster final : public PedalProcessor
{
public:
    JfetBooster();

    static Info getInfo();
    static constexpr double inputVolts = 2.5;

    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    void applyControls (bool force);

    BuiltInParameter* boost = nullptr;
    BuiltInParameter* plus3 = nullptr;
    BuiltInParameter* bright = nullptr;
    juce::SmoothedValue<float> boostSmoothed;

    NonlinearCircuit<4, 3, 1, 2> stage;   // ingresso, JFET, rete fino alla base dell'inseguitore
    int boostResistor = 0, brightResistor = 0, nodeDrain = 0, nodeSource = 0, nodeBase = 0;

    double supply = 8.4, baseRest = 0.0;
    double outGain = 1.0, hpCoeff = 0.0, hpState = 0.0;
    bool lastBright = true;
    int untilUpdate = 0;
    double newtonIterations = 0.0;
    int newtonMax = 0;
    juce::int64 newtonSamples = 0;
    juce::String operatingPoint;
};
