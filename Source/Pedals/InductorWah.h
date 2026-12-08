#pragma once

#include "PedalProcessor.h"
#include "NonlinearCircuit.h"

//==============================================================================
/** Wah a induttanza (netlist `.claude/circuits/cry-baby.cir`, valori GCB-95):
      ingresso 68k + 10 nF sulla base di Q1 (emettitore comune, 22k / 390 Ω), polarizzato dal
      collettore attraverso 470k, l'induttanza (660 mH con 60 Ω, 33k in parallelo) e 1,5k; 82k e
      4,7 µF a massa;
      uscita dal collettore di Q1 (220 nF) sul pedale (pot 100k a partitore); il cursore (220 nF)
      va alla base di Q2, inseguitore con 10k, che riporta il segnale nel nodo dell'induttanza
      attraverso 10 nF: un condensatore "moltiplicato" dal pedale, che sposta la risonanza LC.
    Q1 e Q2 sono NPN di Ebers-Moll: sul picco (+19 dB) un segnale forte satura Q1.
    Il buffer d'ingresso del GCB-95 (dalla revisione F) non c'è: in ChainRig il segnale arriva già
    bufferizzato dall'interfaccia.

    TREADLE (0 = tallone, scuro; 10 = punta, acuto) passa per una curva tarata su 10 posizioni di un
    GCB-95F catturato (picco da 347 a 1732 Hz, passi quasi uguali in ottave); se arriva il pedale
    d'espressione MIDI (Expression.h) comanda lui al posto della manopola.
    AUTO (aggiunta di ChainRig, non nel pedale vero): un rivelatore di livello sull'ingresso apre il pedale
    dal tallone fino a TREADLE quando si suona forte; SENS = soglia, DECAY = tempo di ritorno. */
class InductorWah final : public PedalProcessor
{
public:
    InductorWah();

    static Info getInfo();
    static constexpr double inputVolts = 2.5;

    /** Frazione del segnale al cursore del pot (1 = tallone) per una posizione 0-1 del pedale. */
    static double wiperForTreadle (double treadle01) noexcept;

    float getKnobDisplayValue (int index) const override;
    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    float currentTreadle() const noexcept;
    void setWiper (double fraction);

    BuiltInParameter* treadle = nullptr;
    BuiltInParameter* sens = nullptr;
    BuiltInParameter* decay = nullptr;
    BuiltInParameter* autoWah = nullptr;
    std::atomic<float> displayTreadle { 0.5f };
    double rate = 96000.0, follower = 0.0, autoTarget = 0.5, attackCoeff = 0.0, treadleMin = 1.0, treadleMax = 0.0;

    NonlinearCircuit<6, 2, 1, 4> circuit;
    int potTop = 0, potBottom = 0, nodeC1 = 0, nodeB1 = 0, nodeE1 = 0, nodeB2 = 0, nodeE2 = 0, nodeOut = 0;

    double supply = 9.0, outRest = 0.0;
    double treadleNow = 0.5, smoothCoeff = 0.0;
    int untilUpdate = 0;
    double newtonIterations = 0.0;
    int newtonMax = 0;
    juce::int64 newtonSamples = 0;
    juce::String operatingPoint;
};
