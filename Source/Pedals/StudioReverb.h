#pragma once

#include "PedalProcessor.h"
#include "ReverbEngine.h"
#include "GrainShifter.h"
#include "Ducker.h"

//==============================================================================
/** "Wall of Fame": riverbero integrato nello stile di un riverbero digitale da pedale con nove
    modalità (Hall, Room, Plate, Church, Spring, Mod, Lo-Fi, Shimmer, Plate 140), progetto originale sullo
    stesso motore di HugeSky (`ReverbEngine`, non toccato dalle modalità nuove), tarato su IR misurate del
    pedale di riferimento (nota locale): timbro, tempo di decadimento per banda, accumulo dell'energia nei
    primi 100 ms e larghezza dello stereo (più stretta di HugeSky, bassi in comune tra sinistra e destra).
    Fuori dal motore, solo nella loro modalità: dispersione della molla (catena di passa-tutto del primo
    ordine sull'ingresso: i bassi arrivano dopo gli acuti), sporco del Lo-Fi (saturazione, passa-basso
    ripido, bit ridotti, sul bagnato), anello dello Shimmer (ottava sopra nella retroazione, come Shimmer
    MoonShine). Comandi come l'originale: DECAY, TONE, LEVEL (solo il bagnato: l'asciutto resta pieno),
    il selettore e l'interruttore PRE-DELAY corto/lungo; in più DUCK. Ingresso mono (sinistro), uscita stereo. */
class StudioReverb final : public PedalProcessor
{
public:
    StudioReverb();

    enum Mode { hall, room, plate, church, spring, modulated, loFi, shimmer, plate140, numModes };

    static const juce::StringArray& modeNames();
    static Info getInfo();
    static ReverbEngine::Voicing voicingFor (int mode);
    static double modulationFor (int mode) noexcept     { return mode == modulated ? 1.0 : 0.3; }   // le altre: fisso come prima
    /** T60 a 1 kHz per manopola e modalità: curva misurata sulle IR a posizione nota del pedale di riferimento. */
    static double decaySeconds (double knob, int mode) noexcept;
    static double levelGain (double knob) noexcept      { return 5.0 * (knob / 10.0) * (knob / 10.0); }   // 10 = bagnato circa come l'asciutto

    double getTailLengthSeconds() const override;
    const std::vector<FactoryPreset>& getFactoryPresets() const override;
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

    void enterMode (int m);
    float springDisperse (float x) noexcept;
    void loFiDirt (float& l, float& r) noexcept;
    float shimmerReturn (float l, float r) noexcept;
    double shimmerLoopGain (double decaySecondsNow) const;

    BuiltInParameter* decay = nullptr;
    BuiltInParameter* tone = nullptr;
    BuiltInParameter* level = nullptr;
    BuiltInParameter* mode = nullptr;
    BuiltInParameter* longPreDelay = nullptr;
    BuiltInParameter* duck = nullptr;
    Ducker ducker;

    ReverbEngine engine;
    juce::SmoothedValue<float> wetGain;
    int currentMode = -1;
    float dryGain = 1.0f;
    int labPath = 0;
    double sampleRate = 48000.0;

    // Spring: catena di passa-tutto del primo ordine (y = a x + s, s = x - a y)
    static constexpr int springStages = 48;
    std::array<double, springStages> springState {};
    double springCoef = 0.0;

    // Lo-Fi: passa-basso di Butterworth del 4° ordine su L e R, dopo la saturazione; poi i bit
    std::array<Biquad, 2> loFiLeft, loFiRight;

    // Shimmer: ottava sopra nell'anello, ritorno al campione dopo
    GrainShifter shifter;
    Biquad loopHighPass, loopLowPass;
    juce::SmoothedValue<float> loopGain;
    float feedback = 0.0f;
    std::atomic<float> loopPeak { 0.0f };

    static constexpr double longPreDelaySeconds = 0.08;   // interruttore LONG: scelta (nessuna cifra pubblicata)
};
