#pragma once

#include "PedalProcessor.h"

//==============================================================================
/** Auto swell (attacco ritardato) dal pedale di riferimento, modello ibrido. Dallo schema (clone
    ridisegnato dal manuale di servizio; lo schema di fabbrica non è stato leggibile):
      - audio: buffer, R4 22k, poi il JFET (2SK30A) verso il riferimento a 5,6 V (massa per l'audio)
        con R6 470k in parallelo, buffer d'uscita. JFET acceso = muto, spento = suono pieno. Usato
        come resistenza variabile (zona lineare: R7/R8 annullano quasi tutto l'effetto del segnale
        sul gate), Rds = Ron / (1 - Vgs/Vp);
      - rivelatore: C2 22n su SENS (100k log), op-amp con guadagno 1 + 1M / (390 + 1/sC10) (68 dB sopra
        ~400 Hz, limitato dal prodotto banda-guadagno), invertitore di fase e due derivatori
        (C13/C14 1 µF x R22/R23 100k: impulsi che durano ~100 ms) che accendono T5/T6 finché il segnale
        supera la soglia;
      - C6 0,47 µF sul gate: T5/T6 lo portano verso il livello del trimmer (JFET spento: il suono sale
        con la velocità di ATTACK); senza segnale torna verso la sorgente attraverso R8 1M (0,47 s) e
        il pedale torna muto, pronto per la nota dopo.
    Semplificato (rete di scarica non leggibile con certezza): la scarica è un esponenziale con tempo
    scelto da ATTACK (scelta dichiarata: swell da ~50 ms a ~1 s). */
class AutoSwell final : public PedalProcessor
{
public:
    AutoSwell();

    static Info getInfo();
    static constexpr double inputVolts = 2.5;

    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    struct OnePole   // primo ordine (bilineare): y = b0 x + b1 x1 - a1 y1
    {
        double b0 = 1, b1 = 0, a1 = 0, x1 = 0, y1 = 0;
        double process (double x) noexcept { const double y = b0 * x + b1 * x1 - a1 * y1; x1 = x; y1 = y; return y; }
        void reset() noexcept { x1 = y1 = 0; }
    };

    BuiltInParameter* sens = nullptr;
    BuiltInParameter* attack = nullptr;
    BuiltInParameter* curve = nullptr;
    juce::SmoothedValue<float> sensSmoothed, attackSmoothed;

    double sampleRate = 48000.0;
    OnePole detectorHighPass, gainStage, bandwidth;
    double pulse = 0.0, pulseRelease = 0.0;   // inviluppo degli impulsi dei derivatori
    double gate = 0.0;                        // 0 = gate alla sorgente (muto) … 1 = livello del trimmer (aperto)
    double recoveryCoeff = 0.0;
    juce::int64 triggers = 0, activeSamples = 0;
    bool wasActive = false;
};
