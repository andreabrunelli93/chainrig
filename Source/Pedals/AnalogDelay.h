#pragma once

#include "PedalProcessor.h"
#include "CircuitModel.h"
#include "BbdDelay.h"
#include "Compander.h"

//==============================================================================
/** Delay analogico a BBD dallo schema del pedale di riferimento (tracciatura pubblica, revisione D3;
    nota locale `.claude/circuits/carbon-copy.md`):
      - ingresso U8A invertente con enfasi degli acuti: 47k / (47k || (10k + 6,8 nF));
      - compressore SA571 (0,22 µF): ingresso 39k + REGEN (100k B, partitore) attraverso 62k;
      - anti-aliasing a 3 poli con inseguitore (10k/6,8n, 10k/82n verso l'emettitore, 10k/330p);
      - 4 BBD da 2048 stadi in serie (8192): ritardo 8192 / (2 f_clock), 20-600 ms (manuale);
      - ricostruzione: 10k/2,2n, poi due Sallen-Key con inseguitore (10k-10k/33n/1n e 10k-10k/39n/330p);
      - espansore SA571 (0,22 µF), MIX (100k B, partitore sul bagnato caricato da 43k);
      - uscita U8B invertente: asciutto 43k + bagnato 43k, retroazione 47k || (10k + 6,8 nF) (de-enfasi).
    Clock: DELAY lineare (il periodo del CD4047 segue la resistenza). Modulazione: LFO a triangolo
    (SPEED 0,2-2,2 Hz dal manuale, trimmer interni qui come manopole), WIDTH e interruttore MOD. */
class AnalogDelay final : public PedalProcessor
{
public:
    AnalogDelay();

    static Info getInfo();
    static constexpr double inputVolts = 2.5;

    static double delaySeconds (double knob) noexcept   { return 0.020 + 0.580 * juce::jlimit (0.0, 10.0, knob) / 10.0; }
    static double speedHz (double knob) noexcept         { return 0.2 * std::pow (11.0, juce::jlimit (0.0, 10.0, knob) / 10.0); }

    double getTailLengthSeconds() const override         { return 8.0; }
    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    BuiltInParameter* regen = nullptr;
    BuiltInParameter* mix = nullptr;
    BuiltInParameter* delay = nullptr;
    BuiltInParameter* speed = nullptr;
    BuiltInParameter* width = nullptr;
    BuiltInParameter* modOn = nullptr;
    juce::SmoothedValue<float> regenSmoothed, mixSmoothed, delaySmoothed;

    CircuitModel<1, 1, 1> emphasis;   // U8A
    CircuitModel<3, 1, 1> antiAlias;  // R36/C26, R28/C25, R27/C20, Q7
    CircuitModel<3, 1, 1> recon1;     // R69/C47, R68/C45, R66/C48, Q14
    CircuitModel<2, 1, 1> recon2;     // R53/C37, R49/C36, Q9
    CircuitModel<2, 2, 1> output;     // U8B, de-enfasi, C7/R52
    CompanderSection compressor, expander;
    BbdDelay bbd;
    TriangleLfo lfo;
    juce::Random noise;

    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double process (double x) noexcept { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    };
    Biquad bbdDip;
    std::array<double, 4> lossPoles {};
    double sampleRate = 48000.0, wet = 0.0, minDelay = 1.0, maxDelay = 0.0, peakBbd = 0.0;
    int path = 0;   // solo prove (CHAINRIG_LAB_PATH): 0 tutto, 1 solo asciutto, 2 solo bagnato, 3 bagnato lineare
};
