#pragma once

#include "PedalProcessor.h"

//==============================================================================
/** Phaser a quattro stadi con JFET (netlist `.claude/circuits/phase90.cir`, versione "script"):
      buffer d'ingresso (10k, 10 nF, 470k verso Vref);
      quattro passa-tutto con op-amp (10k / 10k, 47 nF verso l'ingresso non invertente), ognuno con
      22k in parallelo a un JFET 2N5952 verso Vref: la sua resistenza (zona lineare) sposta la
      frequenza a cui lo stadio gira la fase di 90°;
      mixer: pulito e sfasato a metà (150k ciascuno nella base di un PNP con 150k di retroazione),
      due notch dove i due sono in controfase;
      LFO: trigger di Schmitt (150k / 470k) che carica 15 µF attraverso SPEED (500k C) + 4k7; la
      tensione del condensatore arriva ai gate con 3M9 (1M dal trimmer, 47 nF verso Vref).
    BLOCK aggiunge la 22k di retroazione dall'ultimo stadio all'ingresso invertente del secondo (versione
    "block"), con un campione di ritardo (oversampling 2x).
    I JFET sono quadratici (stesso modello di NonlinearCircuit, risolto stadio per stadio con Newton scalare): la loro resistenza dipende anche dal segnale che hanno ai capi, da cui la
    leggera distorsione del pedale vero. Il mixer satura come il PNP: il collettore non sale oltre
    l'emettitore (Vref) e non scende sotto massa. */
class JfetPhaser final : public PedalProcessor
{
public:
    JfetPhaser();

    static Info getInfo();
    static constexpr double inputVolts = 2.5;

    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    BuiltInParameter* speed = nullptr;
    BuiltInParameter* block = nullptr;
    juce::SmoothedValue<float> speedSmoothed;

    // stadio passa-tutto: stato del condensatore (compagno del trapezio) e tensione sul JFET
    struct Stage { double h = 0.0, v = 0.0; };
    static double jfetCurrent (double vgs, double v, double& slope) noexcept;
    double runStage (int index, double x, double feedback, bool withFeedback);

    std::array<Stage, 4> stages, saved;
    double gc = 0.0, lfoCoeff = 0.0;
    int untilLfoUpdate = 0;

    double rate = 96000.0;
    double inHpState = 0.0, inHpCoeff = 0.0, outHpState = 0.0, outHpCoeff = 0.0;
    double lfoCap = 0.0, gate = 0.0, lastY4 = 0.0;
    bool lfoHigh = true;
    double labGate = 0.0, gateMin = 0.0, gateMax = 0.0;
    juce::int64 lfoToggles = 0, lfoSamples = 0;
    bool labFreeze = false;
    double newtonIterations = 0.0;
    juce::int64 newtonSamples = 0;
};
