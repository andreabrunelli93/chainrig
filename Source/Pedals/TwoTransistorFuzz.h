#pragma once

#include "PedalProcessor.h"
#include "NonlinearCircuit.h"

//==============================================================================
/** Fuzz a due transistor in retroazione (netlist `.claude/circuits/fuzz-face.cir`), con la chitarra davanti:
      chitarra: la DI di ChainRig vale come tensione di Thevenin del pickup, con l'impedenza interna
        (Rp + sL) || perdite || (capacità propria + cavo); poi il volume della chitarra (500k A);
      C1 2,2 µF; Q1 a emettitore comune, 33k sul collettore; Q2 con la base sul collettore di Q1;
      emettitore di Q2: FUZZ 1k B a massa, cursore su C2 22 µF a massa; 100k dall'emettitore di Q2
      alla base di Q1 (retroazione); collettore di Q2: R5 (8k2, qui il trimmer BIAS) verso l'uscita,
      R4 (470 Ge, 330 Si) verso l'alimentazione; C3 10 nF e VOLUME 500k A.
    Germanio: AC128 PNP a massa positiva (modelli PSpice di ElectroSmash, beta 85/120), simulato come
    lo specchio NPN: y = -f(-x). Silicio: BC108C NPN (beta 500, Keen). Le capacità dei transistor sono
    fisse al punto di lavoro (Cje + gm tf, Cjc). Tutto lo stadio è un blocco solo (la retroazione da Q2 a
    Q1 non si spezza senza rischio di oscillare); C3 e VOLUME sono un passa-alto e un partitore fuori. */
class TwoTransistorFuzz final : public PedalProcessor
{
public:
    TwoTransistorFuzz();

    static Info getInfo();
    static constexpr double inputVolts = 2.5;

    const std::vector<FactoryPreset>& getFactoryPresets() const override;
    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    using Circuit = NonlinearCircuit<8, 2, 1, 4>;
    struct Variant
    {
        Circuit circuit;
        Circuit::State rest;
        int guitarTop = 0, guitarBottom = 0, fuzzTop = 0, fuzzBottom = 0, r5 = 0;
        int nodeB1 = 0, nodeC1 = 0, nodeE2 = 0, nodeC2 = 0, nodeOut = 0;
        double outRest = 0.0, r4 = 470.0, ic2 = 0.5e-3;
        juce::String operatingPoint;
    };
    static void build (Variant& v, bool silicon, bool humbucker);
    void applyControls (Variant& v);

    BuiltInParameter* volume = nullptr;
    BuiltInParameter* fuzz = nullptr;
    BuiltInParameter* bias = nullptr;
    BuiltInParameter* guitarVolume = nullptr;
    BuiltInParameter* transistor = nullptr;
    BuiltInParameter* pickup = nullptr;
    juce::SmoothedValue<double> fuzzSmoothed, biasSmoothed, guitarSmoothed, volumeSmoothed;

    std::array<Variant, 4> variants;   // [silicio * 2 + humbucker]
    int active = 0;
    double rate = 48000.0, hpState = 0.0, declick = 1.0, declickStep = 0.0;
    int untilUpdate = 0;
    double newtonIterations = 0.0;
    int newtonMax = 0;
    juce::int64 newtonSamples = 0;
};
