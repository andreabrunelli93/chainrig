#pragma once

#include "PedalProcessor.h"
#include "CircuitModel.h"

//==============================================================================
/** Distorsore a op-amp lento (netlist `.claude/circuits/rat.cir`, valori del RAT2 da ElectroSmash e dal
    clone GGG "Rodent"):
      ingresso 22 nF, 1M verso Vref, 1k e 1 nF;
      LM308 non invertente: DISTORTION (100k A) con 100 pF in retroazione, verso massa 47 Ω + 2,2 µF
      e 560 Ω + 4,7 µF (guadagno fino a 2305, passa-alto a 1539 e 60 Hz);
      4,7 µF, 1k e due diodi verso massa (CLIP: 1N914 come l'originale, LED come il Turbo, oppure
      niente diodi: limita solo l'op-amp), FILTER (1,5k + 100k A, 3,3 nF), JFET 2N5458 inseguitore,
      1 µF e VOLUME (100k A).
    L'op-amp non è ideale: lo stadio d'ingresso (coppia differenziale) carica la compensazione da 30 pF
    con una corrente che satura (tanh): slew rate 0,3 V/µs e prodotto guadagno-banda 0,92 MHz con lo
    stesso modello, uscita limitata dalle alimentazioni. L'integratore dell'op-amp va con Eulero
    implicito (con il trapezio l'anello a guadagno 1 squillava a Nyquist), la rete in retroazione con il
    trapezio; un'incognita per campione (Newton scalare dentro un intervallo sicuro). */
class SlewDistortion final : public PedalProcessor
{
public:
    SlewDistortion();

    static Info getInfo();
    static constexpr double inputVolts = 2.5;

    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    void applyKnobs (bool force);
    void applyClip (int index);
    double runOpAmp (double vp) noexcept;

    BuiltInParameter* distortion = nullptr;
    BuiltInParameter* filter = nullptr;
    BuiltInParameter* volume = nullptr;
    BuiltInParameter* clip = nullptr;
    juce::SmoothedValue<float> distSmoothed, filterSmoothed, volumeSmoothed;

    CircuitModel<2, 1, 1> input;      // 22 nF, 1M, 1k, 1 nF
    CircuitModel<3, 1, 1> clipper;    // 4,7 µF, 1k, diodi, FILTER, 3,3 nF, 22 nF, 1M
    int filterR = 0, clipNode = 0, clipIndex = -1, untilUpdate = 0;

    // stadio dell'op-amp: uscita (stato dell'integratore) e compagni del trapezio dei tre condensatori
    double rate = 96000.0, step = 0.0;
    double vo = 0.0, voPrev = 0.0, gf = 1.0, g4 = 0.0, h4 = 0.0, g5 = 0.0, h5 = 0.0, g6 = 0.0, h6 = 0.0;
    double outHpState = 0.0, outHpCoeff = 0.0, volumeGain = 1.0;
    double newtonIterations = 0.0, newtonSamples = 0.0, slewSamples = 0.0, railSamples = 0.0;
};
