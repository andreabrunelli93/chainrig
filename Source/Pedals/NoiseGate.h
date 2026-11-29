#pragma once

#include "PedalProcessor.h"

//==============================================================================
/** Noise gate (progetto originale). Il rivelatore può ascoltare la chitarra all'ingresso della
    catena (`InputKey`, interruttore INPUT KEY, acceso per default) invece del segnale che arriva al
    posto: messo dopo una distorsione, decide sul suono pulito, dove note e rumore sono lontani,
    e taglia il rumore amplificato — come il loop send/return dei noise suppressor a pedale.
    Senza chiave disponibile (strumenti di prova, blocco troppo lungo) usa il proprio ingresso.

    Rivelatore: media del raddrizzato (attacco 1 ms, rilascio 20 ms); apre sopra THRESHOLD, chiude 6 dB sotto
    dopo 40 ms di fila (isteresi + tenuta: niente sfarfallio sulle note basse, il cui picco cala tra
    un periodo e l'altro). Guadagno: apertura con un polo da 0,3 ms, chiusura a velocità costante in dB
    (60 dB in DECAY), fino al fondo scelto con REDUCTION. */
class NoiseGate final : public PedalProcessor
{
public:
    NoiseGate();

    static Info getInfo();

    juce::String getDiagnostics() const override;

    static double thresholdDb (double knob) noexcept   { return -90.0 + 6.0 * knob; }
    static double decaySeconds (double knob) noexcept  { return 0.02 * std::pow (100.0, knob / 10.0); }
    static double floorGain (double knob) noexcept      { return knob >= 9.999 ? 0.0 : juce::Decibels::decibelsToGain (-9.0 * knob); }

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    BuiltInParameter* threshold = nullptr;
    BuiltInParameter* decay = nullptr;
    BuiltInParameter* reduction = nullptr;
    BuiltInParameter* inputKey = nullptr;

    double sampleRate = 48000.0, envelope = 0.0, gain = 0.0;
    double detectorAttack = 0.0, detectorRelease = 0.0, attackCoeff = 0.0;
    int holdSamples = 0, belowCount = 0;
    bool open = false;

    std::uint64_t lastSerial = 0;
    int keyCursor = 0;

    juce::int64 openings = 0, openSamples = 0, totalSamples = 0, keyedSamples = 0;
};
