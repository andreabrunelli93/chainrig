#include "OpticalVibe.h"
#include "Expression.h"

using namespace juce;

namespace
{
    constexpr double k = 1e3, nF = 1e-9, uF = 1e-6;

    // reti tra gli stadi (designatori Aion "Straylight"): Cp C7, C10, C13, C16; C_DC C6, C9, C12, C15;
    // R16, R22, R28, R34 4k7 in serie agli LDR; polarizzazione 100k (R17...) verso il nodo m, che va a massa con
    // 100k || 47k (stadio 4: 68k || 47k) e all'emettitore dello stadio con il bootstrap 1 µF (C8...)
    constexpr double cp[4] = { 15 * nF, 220 * nF, 0.47 * nF, 4.7 * nF };
    constexpr double cDc = 1 * uF, cBoot = 1 * uF, rLdrSeries = 4.7 * k, rBias = 100 * k;
    constexpr double rToGround[4] = { 100 * k * 47 * k / (147 * k), 100 * k * 47 * k / (147 * k),
                                      100 * k * 47 * k / (147 * k), 68 * k * 47 * k / (115 * k) };

    // guadagni degli stadi dalla netlist (re 70 ohm, emettitore caricato dal bootstrap): vedi la scheda
    constexpr double alpha = 0.983, beta = 1.125, betaPreamp = 1.084, alphaLast = 0.99;

    constexpr double inputDivider = 47.0 / 69.0, preampGain = 3.75;

    // limiti degli stadi (base, dai punti di lavoro di Keen: emettitore ~3,4 V, collettore ~11,6 V, alimentazione
    // ~15 V): in su il collettore satura contro l'emettitore, in giù arriva all'alimentazione. Preamp e Q10:
    // scelta (±4,5 V e +8,9/-4,9 V dalla polarizzazione 68k/47k)
    double clip (double x, double up, double down) noexcept
    {
        const double l = x >= 0.0 ? up : down;
        const double u = x / l;
        return x / std::sqrt (std::sqrt (1.0 + u * u * u * u));
    }

    constexpr double outputScale = 1.0 / OpticalVibe::inputVolts;   // scala fisica
}

OpticalVibe::Info OpticalVibe::getInfo()
{
    Info i;
    i.identifier = "ChainRig Optical Vibe";
    i.name = "Uni-Vibe";   // nome scelto dall'utente; identificatore neutro
    i.descriptiveName = "Four-stage photocell phaser with a lamp LFO, chorus and vibrato modes (built-in)";
    i.category = "Modulation";
    i.menuCategory = "Modulation";
    i.uniqueId = 0x56494231;   // "VIB1"
    i.oversamplingOrder = 1;   // 2x: lo stadio 3 (470 pF) ha l'angolo fino a ~31 kHz con la lampada accesa

    // corpo crema anni '60, scritte e disegno marrone scuro, manopole nere a gonnella
    i.look.enclosureTop = Colour (0xffe9dcc0);
    i.look.enclosureBottom = Colour (0xffcdbb98);
    i.look.ink = Colour (0xff3a2616);
    i.look.knob = Colour (0xff181512);
    i.look.pointer = Colour (0xffefe6d2);
    i.look.led = Colour (0xffffb43a);
    i.look.subtitle = "PHOTOCELL VIBRATO";
    i.look.emblem = Artwork::glowingBulb();
    i.look.wear = 0.35f;
    return i;
}

OpticalVibe::OpticalVibe() : PedalProcessor (getInfo())
{
    speed     = addKnob ("speed", "Speed", 4.0f);
    intensity = addKnob ("intensity", "Intensity", 7.0f);
    volume    = addKnob ("volume", "Volume", 7.0f);
    mode      = addSelector ("mode", "Mode", { "Chorus", "Vibrato" }, 0);
    cancel    = addSwitch ("cancel", "Cancel", false);
}

const std::vector<PedalProcessor::FactoryPreset>& OpticalVibe::getFactoryPresets() const
{
    static const std::vector<FactoryPreset> presets {
        { "Classic Chorus",  { { "speed", 4.0f }, { "intensity", 7.0f }, { "volume", 7.0f }, { "mode", 0.0f } } },
        { "Slow Throb",      { { "speed", 1.5f }, { "intensity", 10.0f }, { "volume", 7.0f }, { "mode", 0.0f } } },
        { "Fast Swirl",      { { "speed", 8.5f }, { "intensity", 10.0f }, { "volume", 7.0f }, { "mode", 0.0f } } },
        { "Subtle Shimmer",  { { "speed", 5.5f }, { "intensity", 4.0f }, { "volume", 7.0f }, { "mode", 0.0f } } },
        { "Warble Vibrato",  { { "speed", 6.5f }, { "intensity", 8.0f }, { "volume", 5.5f }, { "mode", 1.0f } } },
        { "Seasick Vibrato", { { "speed", 2.5f }, { "intensity", 10.0f }, { "volume", 5.5f }, { "mode", 1.0f } } },
    };
    return presets;
}

float OpticalVibe::currentSpeed() const noexcept
{
    const float e = ExpressionPedal::value.load (std::memory_order_relaxed);
    return e >= 0.0f ? e * 10.0f : speed->get();
}

float OpticalVibe::getKnobDisplayValue (int index) const
{
    return index == 0 ? currentSpeed() : PedalProcessor::getKnobDisplayValue (index);
}

void OpticalVibe::prepareCircuit (double sampleRate)
{
    rate = sampleRate;
    gD = 2.0 * cDc * rate;
    gS = 2.0 * cBoot * rate;
    for (size_t i = 0; i < 4; ++i)
        gP[i] = 2.0 * cp[i] * rate;
    for (auto& st : stages)
        st = {};

    // ingresso: C1 1 µF con R1 + R2 (2,3 Hz); uscita: C5/C18 1 µF sul mixer (~1,5 Hz)
    inHpCoeff = std::exp (-1.0 / ((69 * k) * uF * rate));
    outHpCoeff = std::exp (-1.0 / ((100 * k) * uF * rate));
    inHpState = outHpState = 0.0;

    volumeSmoothed.reset (rate, 0.02);
    volumeSmoothed.setCurrentAndTargetValue (volume->get() / 10.0);
    chorusSmoothed.reset (rate, 0.01);
    chorusSmoothed.setCurrentAndTargetValue (mode->get() < 0.5f ? 1.0 : 0.0);

    // l'LFO parte già a regime (all'accensione del pedale vero ci mette circa un secondo)
    control.prepare (rate, currentSpeed(), intensity->get(), cancel->get() > 0.5f);
    ldrLow = 1e12;
    ldrHigh = 0.0;

    // solo prove: CHAINRIG_LAB_LDR="r1,r2,r3,r4" (ohm) = LDR fermi, per il confronto con la netlist
    const auto lab = StringArray::fromTokens (SystemStats::getEnvironmentVariable ("CHAINRIG_LAB_LDR", {}), ",", {});
    labFixed = lab.size() == 4;
    for (int s = 0; labFixed && s < 4; ++s)
        labLdr[(size_t) s] = lab[s].getDoubleValue();
}

void OpticalVibe::processCircuit (float* samples, int n)
{
    control.setControls (currentSpeed(), intensity->get(), cancel->get() > 0.5f);
    volumeSmoothed.setTargetValue (volume->get() / 10.0);
    chorusSmoothed.setTargetValue (mode->get() < 0.5f ? 1.0 : 0.0);

    for (int i = 0; i < n; ++i)
    {
        control.advance();

        // ingresso e preamp: uscita all'emettitore di Q3 (e0) e al collettore (c0)
        const double xin = (double) samples[i] * inputVolts;
        inHpState = inHpCoeff * inHpState + (1.0 - inHpCoeff) * xin;
        const double x0 = clip ((xin - inHpState) * inputDivider * preampGain, 4.5, 4.5);

        double e = x0, c = -betaPreamp * x0, base = 0.0;
        for (size_t s = 0; s < 4; ++s)
        {
            auto& st = stages[s];
            const double gR = 1.0 / ((labFixed ? labLdr[s] : control.ldrOhms (s)) + rLdrSeries);
            const double a = s == 3 ? alphaLast : alpha;

            // incognite: d (tra C_DC e LDR), b (base), m (polarizzazione); trapezio sui tre condensatori.
            // d e m in funzione di b, poi b dal nodo della base
            const double dDen = gD + gR, mDen = 1.0 / rBias + 1.0 / rToGround[s] + gS;
            const double dB = gR / dDen, d0 = (gD * e - st.hD) / dDen;
            const double mB = (1.0 / rBias + gS * a) / mDen, m0 = -st.hS / mDen;
            const double b = (gR * d0 + (gP[s] * c - st.hP) + m0 / rBias)
                           / (gR + gP[s] + 1.0 / rBias - gR * dB - mB / rBias);
            const double d = d0 + dB * b, m = m0 + mB * b;
            st.hD = 2.0 * gD * (e - d) - st.hD;
            st.hP = 2.0 * gP[s] * (c - b) - st.hP;
            st.hS = 2.0 * gS * (a * b - m) - st.hS;

            base = s == 3 ? clip (b, 8.9, 4.9) : clip (b, 3.8, 3.0);
            e = alpha * base;
            c = -beta * base;
        }
        const double wet = alphaLast * base;

        // mixer: CHORUS = punto di mezzo dei due 100k (carico del VOLUME 100k), VIBRATO = 47k / (220k || 100k)
        const double chorus = chorusSmoothed.getNextValue();
        const double vibratoTap = (220.0 * 100.0 / 320.0) / (47.0 + 220.0 * 100.0 / 320.0);
        const double mixed = chorus * (x0 + wet) / 3.0 + (1.0 - chorus) * wet * vibratoTap;
        const double out = mixed * volumeSmoothed.getNextValue();
        outHpState = outHpCoeff * outHpState + (1.0 - outHpCoeff) * out;
        samples[i] = (float) ((out - outHpState) * outputScale);
    }

    for (size_t s = 0; s < 4; ++s)
    {
        ldrLow = jmin (ldrLow, control.ldrOhms (s));
        ldrHigh = jmax (ldrHigh, control.ldrOhms (s));
    }
}

String OpticalVibe::getDiagnostics() const
{
    return "LDR " + String (ldrLow / 1e3, 1) + " k … " + String (ldrHigh / 1e6, 2) + " M, Newton LFO "
         + String (control.averageNewton(), 2) + " iterazioni per passo";
}
