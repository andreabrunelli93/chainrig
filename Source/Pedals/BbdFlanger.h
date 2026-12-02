#pragma once

#include "PedalProcessor.h"
#include "CircuitModel.h"
#include "BbdDelay.h"

//==============================================================================
/** Flanger a BBD (netlist `.claude/circuits/m117.cir`, valori del clone madbean "Collosalus2022",
    conversione del 117 a MN3007):
      ingresso (33 nF, 1k, 51 pF, 470k, inseguitore) ed enfasi (1 + 10k / (1k + 33 nF), +21 dB sopra 5 kHz);
      sommatore verso il BBD: pulito da 150k e REGEN (C17 100 nF, pot 50kB, 15 nF + 120k), 100k || 100 pF
      in retroazione con 27k + due 1N914 (limitatore), poi 1k + 10 nF e 100 nF;
      MN3007 (1024 stadi), inseguitore, trimmer LVL, passa-basso a retroazione multipla (30k, 6n8, 30k, 5k1,
      150 pF: 12,7 kHz, Q 2) e Sallen-Key (7k5, 2k4, 6n8, 3n3: 7,9 kHz);
      mixer invertente: pulito da 150k, ritardato da 82k, 100k || (10k + 3n3) di retroazione (de-enfasi).
    Il ritardato torna al sommatore in fase: REGEN accentua i picchi. LVL è tarato come nel clone (appena
    sotto l'auto-oscillazione con REGEN al massimo). Il VCO del clock è una legge esponenziale scelta
    (30-50 kHz … 1 MHz riportati per il 117): dalla tensione di MANUAL e dal triangolo dell'LFO dosato da
    WIDTH, come nello schema; i dettagli del convertitore a transistor non sono modellati. */
class BbdFlanger final : public PedalProcessor
{
public:
    BbdFlanger();

    static Info getInfo();
    static constexpr double inputVolts = 2.5;

    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    void applyKnobs (bool force);

    BuiltInParameter* manual = nullptr;
    BuiltInParameter* width = nullptr;
    BuiltInParameter* speed = nullptr;
    BuiltInParameter* regen = nullptr;
    juce::SmoothedValue<float> manualSmoothed, widthSmoothed, speedSmoothed, regenSmoothed;

    CircuitModel<4, 1, 1> input;     // ingresso ed enfasi
    CircuitModel<5, 2, 1> summer;    // pulito + REGEN verso il BBD, limitatore a diodi
    CircuitModel<5, 1, 1> filters;   // dopo il BBD: retroazione multipla e Sallen-Key
    CircuitModel<1, 2, 1> mixer;     // pulito + ritardato, de-enfasi
    BbdDelay bbd;
    TriangleLfo lfo;
    int regenTop = 0, regenBottom = 0, untilUpdate = 0;

    double rate = 96000.0, lfoHz = 0.5, manualVolts = 5.0, widthFraction = 0.5;
    double wet = 0.0, outHpState = 0.0, outHpCoeff = 0.0;
    double labDelay = 0.0, delayMin = 1.0, delayMax = 0.0;
};
