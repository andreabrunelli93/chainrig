#pragma once

#include "PedalProcessor.h"
#include "ReverbEngine.h"
#include "GrainShifter.h"

//==============================================================================
/** Riverbero shimmer (progetto originale): il motore di HugeSky (`ReverbEngine`, voce Hall) con un
    trasponitore (`GrainShifter`) nell'anello di retroazione. Il bagnato, sommato in mono, viene trasposto,
    filtrato (passa-alto fisso, passa-basso da TONE), limitato in modo morbido e rientra nell'ingresso del
    riverbero: ogni giro della coda sale di un intervallo e le copie più alte si perdono nel passa-basso.

    SHIMMER è il guadagno d'anello, reso indipendente da DECAY: l'energia del bagnato di una FDN cresce
    con il T60, quindi il ritorno viene diviso per la radice dell'energia stimata (vedi `loopNormalisation`).
    Comandi: DECAY, SHIMMER, TONE, MOD, MIX e l'intervallo (+8va, +5a, +8va e +5a insieme, -8va).
    Ingresso mono (sinistro), uscita stereo. */
class ShimmerReverb final : public PedalProcessor
{
public:
    ShimmerReverb();

    static Info getInfo();
    static const juce::StringArray& intervalNames();
    static double decaySeconds (double knob) noexcept   { return 0.4 * std::pow (30.0, knob / 10.0); }

    double getTailLengthSeconds() const override;
    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;
    void processCircuitStereo (float* left, float* right, int n) override;

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void set (bool highPass, double fc, double q, double rate)
        {
            const double w = juce::MathConstants<double>::twoPi * juce::jmin (fc, 0.45 * rate) / rate;
            const double al = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + al;
            b0 = b2 = (highPass ? (1.0 + c) : (1.0 - c)) * 0.5 / a0;
            b1 = (highPass ? -(1.0 + c) : (1.0 - c)) / a0;
            a1 = -2.0 * c / a0;
            a2 = (1.0 - al) / a0;
        }
        double process (double x) noexcept { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
        void reset() noexcept { z1 = z2 = 0; }
    };

    static ReverbEngine::Voicing voicing();
    double loopNormalisation (double t60) const;
    static double measuredCorrection (double decayKnob);
    void updateControls();
    void processSample (float x, float& outL, float& outR) noexcept;

    BuiltInParameter* decay = nullptr;
    BuiltInParameter* shimmer = nullptr;
    BuiltInParameter* tone = nullptr;
    BuiltInParameter* mod = nullptr;
    BuiltInParameter* mix = nullptr;
    BuiltInParameter* interval = nullptr;

    ReverbEngine engine;
    GrainShifter shifterA, shifterB;
    Biquad loopHighPass, loopLowPass;
    juce::SmoothedValue<float> dryGain, wetGain, loopGain;

    double sampleRate = 48000.0, ratioA = 2.0, ratioB = 1.0, gainA = 1.0, gainB = 0.0;
    double lastTone = -1.0;
    float feedback = 0.0f;   // ritorno dell'anello, entra nel riverbero al campione dopo
    int currentInterval = -1;
    int labPath = 0;         // CHAINRIG_LAB_PATH=1: anello aperto, l'uscita sinistra è il ritorno (misura del guadagno d'anello)

    // diagnostica (thread audio -> getDiagnostics, solo indicativa)
    std::atomic<float> loopPeak { 0.0f };
    std::atomic<int> limiterHits { 0 };
};
