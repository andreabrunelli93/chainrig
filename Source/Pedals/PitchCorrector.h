#pragma once

#include "PedalProcessor.h"

//==============================================================================
/** Correzione dell'intonazione dal vivo, leggera (progetto originale; il riferimento è il genere dei
    correttori "real-time" da palco, non un prodotto preciso).

    Rilevatore: YIN su una copia sottocampionata a ~24 kHz (passa-basso a 1,5 kHz), finestra 20 ms,
    un'analisi ogni 5 ms, tutto preallocato; mediana delle ultime tre frequenze contro gli errori
    d'ottava; sotto -50 dBFS o con YIN incerto il segnale è "non intonato" (consonanti, respiri).
    Bersaglio: la nota della scala più vicina all'altezza media degli ultimi 180 ms (un periodo di
    vibrato), con isteresi di 30 cent; la correzione si calcola dalla stessa media, quindi corregge il
    centro della nota e lascia il vibrato com'è a qualunque SPEED (niente effetto robot, per ora).
    SPEED = quanto in fretta la nota arriva al centro (0 lenta, 10 quasi subito). AMOUNT ne prende una parte.

    Spostamento: linea di ritardo con un tap che scorre (1 - rapporto campioni per campione). Quando
    esce da [1,5 ms, 1,5 ms + un periodo] salta di un periodo esatto della voce (raffinato con una breve
    correlazione a piena frequenza) con un incrocio di mezzo periodo: le giunture cadono in fase.
    Il pedale è sempre bagnato: la sua latenza (1,5 ms + 0…1 periodo) c'è anche con AMOUNT 0.
    Va messo per primo nella catena della voce. */
class PitchCorrector final : public PedalProcessor
{
public:
    PitchCorrector();

    static Info getInfo();

    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double process (double x) noexcept { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
        void reset() noexcept { z1 = z2 = 0; }
    };

    void analyse();                                  // YIN sull'ultima finestra sottocampionata
    double nearestAllowed (double midi) const;       // nota della scala più vicina
    double readTap (double delay) const noexcept;
    double refineJump (double fromDelay, double jump) const noexcept;

    BuiltInParameter* speed = nullptr;
    BuiltInParameter* amount = nullptr;
    BuiltInParameter* key = nullptr;
    BuiltInParameter* scale = nullptr;

    double sampleRate = 48000.0, analysisRate = 24000.0;
    int decimation = 2, decimationPhase = 0;
    Biquad antiAlias[2];

    // rilevatore
    std::vector<float> history, window, diff;
    int historyMask = 0, historyWrite = 0, windowLength = 0, minTau = 0, maxTau = 0, hop = 0, untilAnalysis = 0;
    double recent[3] {};
    int recentCount = 0;
    bool voiced = false;
    int unvoicedHops = 0;
    double periodSamples = 0.0;          // periodo dell'ultima nota intonata, a piena frequenza
    double smoothedMidi = 0.0, targetMidi = -1.0, desired = 0.0;
    std::vector<double> averageRing;     // altezze delle ultime analisi (un periodo di vibrato)
    int averagePos = 0, averageCount = 1;
    double averageSum = 0.0;

    // correzione (semitoni) e spostamento
    double correction = 0.0;
    std::vector<float> line;
    int lineMask = 0, lineWrite = 0;
    double delay = 0.0, newDelay = 0.0, minDelay = 0.0;
    int fadeLength = 0, fadePos = -1;

    // per le prove
    double latencyMin = 1e9, latencyMax = 0.0, latencySum = 0.0, maxCorrection = 0.0;
    juce::int64 latencyCount = 0, analyses = 0, voicedAnalyses = 0, splices = 0;
};
