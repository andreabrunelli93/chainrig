#pragma once

#include "PedalProcessor.h"
#include "NonlinearCircuit.h"
#include "CircuitModel.h"

//==============================================================================
/** Overdrive a due op-amp discreti (netlist `.claude/circuits/blues-driver.cir`), versione a due modi
    Standard / Custom.
      A: primo stadio (coppia di JFET + PNP, metà del GAIN 250k A in retroazione, R31 + C22 verso massa),
         rete fissa tipo Fender (220p, 330k, 100k, 0,1µ, 47n, 1M, 15k), due diodi in serie per verso
         verso massa, C27 + R35 1M verso Vref: finisce sul gate del JFET dello stadio dopo (non assorbe
         corrente: il blocco si taglia lì senza errore);
      B: secondo stadio (uguale, con l'altra metà del GAIN), R26 5,6k || C17 e C19 verso massa, TONE 10k B
         tra C100 e C101, LEVEL 100k A, C10 e R13 470k: finisce sull'ingresso + dell'op-amp d'uscita;
      C: op-amp ideale non invertente con il giratore (C9, C16, R10, R21, R20, inseguitore di Q7):
         circa 32 H con 56 nF, picco attorno a 120 Hz; saturazione dell'uscita.
    Buffer d'ingresso e d'uscita e interruttori del bypass sono ideali (guadagno 1). Custom: 10k in
    parallelo a R50, C41 6,8n in parallelo a C27, C43 4,7n a C19, C44 22n a C100. */
class DiscreteOpAmpDrive final : public PedalProcessor
{
public:
    DiscreteOpAmpDrive();

    static Info getInfo();
    static constexpr double inputVolts = 2.5;

    const std::vector<FactoryPreset>& getFactoryPresets() const override;
    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;

private:
    using StageA = NonlinearCircuit<8, 3, 1, 5>;
    using StageB = NonlinearCircuit<8, 3, 1, 4>;
    using StageC = CircuitModel<3, 1, 1>;

    struct Variant
    {
        StageA a;
        StageB b;
        StageA::State restA;
        StageB::State restB;
        int gainA = 0, gainB = 0, toneTop = 0, toneBottom = 0, levelTop = 0, levelBottom = 0;
        int nodeX1 = 0, nodeS1 = 0, nodeG2 = 0, nodeY2 = 0, nodeS2 = 0, nodeOut = 0;
        double g2Rest = 4.0, outRest = 4.0;
        juce::String operatingPoint;
    };
    static void build (Variant& v, bool custom);
    void applyControls (Variant& v);

    BuiltInParameter* level = nullptr;
    BuiltInParameter* tone = nullptr;
    BuiltInParameter* gain = nullptr;
    BuiltInParameter* mode = nullptr;
    juce::SmoothedValue<double> gainSmoothed, toneSmoothed, levelSmoothed;

    std::array<Variant, 2> variants;   // [custom]
    StageC output;
    int active = 0;
    double rate = 48000.0, declick = 1.0, declickStep = 0.0;
    int untilUpdate = 0;
    double newtonIterations = 0.0;
    int newtonMax = 0;
    juce::int64 newtonSamples = 0;
};
