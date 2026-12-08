#pragma once

#include "PedalProcessor.h"
#include "VoicePitch.h"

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
    void updateTarget();                             // dopo ogni analisi del rilevatore
    double nearestAllowed (double midi) const;       // nota della scala più vicina
    double readTap (double delay) const noexcept;
    double refineJump (double fromDelay, double jump) const noexcept;

    BuiltInParameter* speed = nullptr;
    BuiltInParameter* amount = nullptr;
    BuiltInParameter* key = nullptr;
    BuiltInParameter* scale = nullptr;

    double sampleRate = 48000.0;
    VoicePitch pitch;
    double targetMidi = -1.0, desired = 0.0;

    // correzione (semitoni) e spostamento
    double correction = 0.0;
    std::vector<float> line;
    int lineMask = 0, lineWrite = 0;
    double delay = 0.0, newDelay = 0.0, minDelay = 0.0;
    int fadeLength = 0, fadePos = -1;

    // per le prove
    double latencyMin = 1e9, latencyMax = 0.0, latencySum = 0.0, maxCorrection = 0.0;
    juce::int64 latencyCount = 0, splices = 0;
};
