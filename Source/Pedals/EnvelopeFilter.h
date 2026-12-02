#pragma once

#include "PedalProcessor.h"

//==============================================================================
/** Filtro a inviluppo a fotoresistenze (netlist `.claude/circuits/mutron.cir`, valori del clone di
    R.G. Keen e di Aion, alimentazione ±9 V come l'originale):
      ingresso invertente con GAIN (1M antilog a reostato: guadagno 120k / (3k3 + GAIN), da 0,12 a 36);
      filtro a variabili di stato: sommatore (22k / 22k, ingresso 4k7, PEAK 150k log + 12k dal passa-banda
      all'ingresso non invertente) e due integratori con 220k in parallelo a una fotoresistenza e 1,8 nF
      (RANGE Low: + 2,2 nF); uscita passa-basso, passa-banda o passa-alto (MODE);
      inviluppo: raddrizzatore di precisione (1M / 12k con DRIVE Up, 1M / 22k con Down), 4,7 µF caricato da
      330 Ω e scaricato da 47k verso -9 V, poi il pilota del LED (inseguitore in Up, invertitore attorno a
      3,6 V in Down) e il LED con la sua resistenza.
    Il percorso audio è lineare (filtro che varia nel tempo) con i limiti degli op-amp. Il fotoaccoppiatore
    originale (Hamamatsu P873-13) non è documentato: resistenza contro corrente e tempi di accensione e
    spegnimento sono quelli tipici di un VTL5C3 (il tipo dei cloni), scelti e dichiarati nella scheda. LEVEL
    (aggiunta, come nel clone Aion): partitore d'uscita, 10 = pedale originale. */
class EnvelopeFilter final : public PedalProcessor
{
public:
    EnvelopeFilter();

    static Info getInfo();
    static constexpr double inputVolts = 2.5;

    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    BuiltInParameter* gain = nullptr;
    BuiltInParameter* peak = nullptr;
    BuiltInParameter* level = nullptr;
    BuiltInParameter* mode = nullptr;
    BuiltInParameter* range = nullptr;
    BuiltInParameter* drive = nullptr;
    juce::SmoothedValue<float> gainSmoothed, peakSmoothed, levelSmoothed;

    double rate = 96000.0;
    double bp = 0.0, lp = 0.0, i1 = 0.0, i2 = 0.0;   // integratori (uscite) e correnti del campione prima
    double envelope = 0.0;                            // tensione su C9
    double logConductance = 0.0;                      // fotoresistenza: ln (1 / R)
    double outHpState = 0.0, outHpCoeff = 0.0;
    double onCoeff = 0.0, offCoeff = 0.0;
    double labLdr = 0.0, g = 1.0, a = 0.5, b = 0.5, levelGain = 1.0;
    int untilControls = 0;
    double ldrMin = 1e12, ldrMax = 0.0;
};
