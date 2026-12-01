#pragma once

#include "PedalProcessor.h"
#include "NonlinearCircuit.h"

//==============================================================================
/** Fuzz a quattro transistor (netlist `.claude/circuits/big-muff.cir`, valori '73 "Violet"):
      Q1  stadio d'ingresso a emettitore comune con retroazione collettore-base (470k || 470 pF);
      SUSTAIN (100k log) a partitore, poi Q2 e Q3: stessi stadi con due 1N914 antiparalleli
      (in serie a 100 nF) tra collettore e base, che tagliano l'escursione;
      tono passivo: passa-basso 33k / 10 nF e passa-alto 3,9 nF / 33k mescolati dal TONE (100k
      lineare, scavo dei medi intorno a 1 kHz);
      Q4 stadio d'uscita (Re 2k7 non bypassata, ~+12 dB), VOLUME (100k log).
    I transistor sono NPN di Ebers-Moll polarizzati dalla 9 V (punto di lavoro risolto in continua):
    il taglio sui due lati non è simmetrico come nel circuito vero.

    Dal vivo il circuito è diviso in quattro blocchi (Q1, Q2, Q3 + tono, Q4): ogni blocco vede il
    carico vero dello stadio dopo (fino alla base del transistor successivo, la cui tensione arriva
    con un campione di ritardo), così la divisione non sposta il guadagno. Il modello intero a 10
    porte resta come riferimento per le prove (CHAINRIG_LAB_PATH=1). */
class TransistorFuzz final : public PedalProcessor
{
public:
    TransistorFuzz();

    static Info getInfo();
    static constexpr double inputVolts = 2.5;

    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    void applyKnobs (bool force);
    void setSustain (double fraction);

    BuiltInParameter* volume = nullptr;
    BuiltInParameter* tone = nullptr;
    BuiltInParameter* sustain = nullptr;
    juce::SmoothedValue<float> volumeSmoothed, toneSmoothed, sustainSmoothed;

    // blocchi dal vivo
    NonlinearCircuit<4, 3, 1, 2> stageA;   // ingresso, Q1, SUSTAIN fino alla base di Q2
    NonlinearCircuit<5, 3, 2, 3> stageB;   // SUSTAIN, Q2 con i diodi, fino alla base di Q3
    NonlinearCircuit<7, 3, 2, 3> stageC;   // Q3 con i diodi, tono, carico lineare di Q4
    NonlinearCircuit<2, 2, 1, 2> stageD;   // Q4, VOLUME

    // riferimento: tutto il circuito insieme (solo prove)
    NonlinearCircuit<14, 2, 1, 10> full;
    bool useFull = false;

    struct Pot { int top = 0, bottom = 0; };
    Pot sustainA, sustainB, sustainFull, toneC, toneFull, volumeD, volumeFull;
    int nodeB2 = 0, nodeB3 = 0, nodeFullC[4] {}, nodeFullB[4] {}, nodeFullE[4] {};

    double supply = 9.0;
    double vb2Last = 0.0, vb3Last = 0.0, vbeQ4 = 0.59;
    int untilUpdate = 0;
    double newtonIterations = 0.0;
    int newtonMax = 0;
    juce::int64 newtonSamples = 0;
    juce::String operatingPoint;
};
