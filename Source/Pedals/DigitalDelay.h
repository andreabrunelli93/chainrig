#pragma once

#include "PedalProcessor.h"
#include "Ducker.h"

//==============================================================================
/** Delay digitale "nello stile" del pedale di riferimento (digitale: nessun circuito da copiare;
    progetto originale con le specifiche del manuale): 12,5-800 ms in tre gamme (S 12,5-50, M 50-200,
    L 200-800), banda 40 Hz - 7 kHz (-3 dB) dentro l'anello, così ogni ripetizione è un po' più scura.
    In più (come la versione con il tap): tempo dal BPM del preset / TAP / Ableton Link di ChainRig con suddivisioni.
    Un cambio di BPM nei modi a tempo passa con una dissolvenza incrociata tra la testina vecchia e la nuova
    (60 ms, potenza costante): con la glissata della manopola un salto da 500 a 600 ms scendeva di più di
    due ottave per 120 ms e faceva uno spigolo all'inizio e alla fine.
    Comandi: E.LEVEL, F.BACK, D.TIME, MODE; in più DUCK (non c'è sul pedale vero: per la voce). */
class DigitalDelay final : public PedalProcessor
{
public:
    DigitalDelay();

    static Info getInfo();

    /** Ritardo in secondi per MODE (0 S, 1 M, 2 L, 3-5 tempo) e D.TIME; bpm usato solo dai modi a tempo. */
    static double delaySeconds (int mode, double timeKnob, double bpm) noexcept;

    double getTailLengthSeconds() const override   { return 6.0; }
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

    double read (double delaySamples) const noexcept;

    BuiltInParameter* level = nullptr;
    BuiltInParameter* feedback = nullptr;
    BuiltInParameter* time = nullptr;
    BuiltInParameter* mode = nullptr;
    BuiltInParameter* duck = nullptr;
    Ducker ducker;
    juce::SmoothedValue<float> levelSmoothed, feedbackSmoothed;
    juce::SmoothedValue<double> delaySmoothed;

    std::vector<float> buffer;
    int mask = 0, write = 0;
    double sampleRate = 48000.0, lastBpm = 120.0, lastDelay = 0.0;
    Biquad lowPass1, lowPass2, highPass;
    double loopState = 0.0;

    // dissolvenza al cambio di BPM: testina vecchia ferma su fadeFromDelay, nuova su delaySmoothed
    static constexpr double tempoFadeSeconds = 0.06;
    double fadeFromDelay = 0.0;
    int fadeLeft = 0, fadeLength = 1, lastMode = -1;
};
