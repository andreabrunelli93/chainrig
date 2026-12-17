#include "TwoTransistorFuzz.h"
#include "Taper.h"

using namespace juce;

namespace
{
    constexpr double k = 1e3, nF = 1e-9, pF = 1e-12, uF = 1e-6;
    constexpr int updateInterval = 32;
    constexpr double supply = 9.0;
    constexpr double minimumOhms = 1.0;   // estremi dei potenziometri

    // chitarra (scelte: valori tipici, nessun pickup preciso): resistenza, induttanza, perdite per
    // correnti parassite (danno alla risonanza un Q di 2-3), capacità propria + cavo di ~3 m
    struct Pickup { double r, l, loss, c; };
    constexpr Pickup singleCoil { 6.0 * k, 2.5, 150 * k, 600 * pF };   // risonanza ~4,1 kHz
    constexpr Pickup humbucker  { 8.5 * k, 4.5, 100 * k, 600 * pF };   // ~3,1 kHz

    // transistor. Germanio: modelli PSpice dell'AC128 di ElectroSmash (GERPNP_LOWGAIN / HIGHGAIN: Is, BF, BR,
    // RE, CJE, CJC, TF). Silicio: BC108C, beta ~500 (Keen); Is, Cje, Cjc, tf tipici (scelta).
    struct Transistors { double is1, is2, bf1, bf2, br, re, cje, cjc, tf, r4, ic2; };
    constexpr Transistors germanium { 85.8e-9, 120.8e-9, 85.0, 120.0, 20.0, 20.0, 6 * pF, 3.75 * pF, 0.15e-6, 470.0, 0.495e-3 };
    constexpr Transistors silicon   { 1.8e-14, 1.8e-14, 500.0, 500.0, 5.0, 0.0, 8 * pF, 3 * pF, 0.4e-9, 330.0, 0.648e-3 };
    // correnti di collettore al punto di lavoro (tools/dc.py, BIAS 5): danno gm per le capacità di diffusione
    constexpr double ic1Ge = 0.247e-3, ic1Si = 0.233e-3;
    constexpr double thermal = 0.02585;

    // uscita: C3 10 nF, VOLUME 500k A, carico dopo il pedale 1M
    constexpr double c3 = 10 * nF, volumePot = 500 * k, loadOhms = 1000 * k;

    // scala d'uscita: 6 dB sopra la scala fisica (come gli altri pedali, outputScale 0,8). In scala fisica, su
    // una chitarra registrata con VOLUME 7, l'uscita era 4-6 dB sotto l'ingresso in RMS (ElectroSmash: circa -5,5)
    constexpr double outputScale = 2.0 / TwoTransistorFuzz::inputVolts;

    // BIAS: tensione di collettore di Q2 voluta, 1,5 … 7,5 V (5 = 4,5 V, il punto classico)
    double collectorTarget (double knob) { return 1.5 + 0.6 * knob; }
}

TwoTransistorFuzz::Info TwoTransistorFuzz::getInfo()
{
    Info i;
    i.identifier = "ChainRig Two-Transistor Fuzz";
    i.name = "Fuzz Face";   // nome scelto dall'utente; identificatore neutro
    i.descriptiveName = "Two-transistor feedback fuzz, germanium or silicon, with the guitar pickup and volume knob in front (built-in)";
    i.category = "Distortion";
    i.menuCategory = "Fuzz";
    i.uniqueId = 0x46465a31;   // "FFZ1"
    i.oversamplingOrder = 2;   // 4x: sinusoide 330 Hz a FUZZ 10, righe ripiegate -49 dB con 2x, -57 (Si) / -67 (Ge) con 4x

    // corpo rosso martellato, scritte crema, manopole nere
    i.look.enclosureTop = Colour (0xffb0262a);
    i.look.enclosureBottom = Colour (0xff7a1418);
    i.look.ink = Colour (0xfff1e6cf);
    i.look.knob = Colour (0xff141212);
    i.look.pointer = Colour (0xfff1e6cf);
    i.look.led = Colour (0xffff3b2f);
    i.look.subtitle = "TWO-TRANSISTOR FUZZ";
    i.look.emblem = Artwork::dandelionPuff();
    i.look.wear = 0.45f;
    i.look.knobRows = { 2, 2 };
    i.look.knobScale = { 1.0f, 1.0f, 0.8f, 0.8f };
    return i;
}

TwoTransistorFuzz::TwoTransistorFuzz() : PedalProcessor (getInfo())
{
    volume       = addKnob ("volume", "Volume", 7.0f);
    fuzz         = addKnob ("fuzz", "Fuzz", 10.0f);
    bias         = addKnob ("bias", "Bias", 5.0f);
    guitarVolume = addKnob ("guitar", "Guitar Vol", 10.0f);
    transistor   = addSelector ("transistor", "Transistor", { "Germanium", "Silicon" }, 0);
    pickup       = addSelector ("pickup", "Pickup", { "Single coil", "Humbucker" }, 0);

    for (int i = 0; i < 4; ++i)
        build (variants[(size_t) i], i >= 2, (i & 1) != 0);
}

void TwoTransistorFuzz::build (Variant& v, bool si, bool hb)
{
    const auto& t = si ? silicon : germanium;
    // prove: CHAINRIG_LAB_PATH=1 = nessuna chitarra (sorgente ideale, come un reamp box nelle catture NAM)
    static const bool noGuitar = SystemStats::getEnvironmentVariable ("CHAINRIG_LAB_PATH", {}) == "1";
    // CHAINRIG_LAB_SOURCE = resistenza della sorgente in ohm (uscita del reamp box), solo con CHAINRIG_LAB_PATH=1
    static const double sourceOhms = jmax (1.0e-3, SystemStats::getEnvironmentVariable ("CHAINRIG_LAB_SOURCE", "0").getDoubleValue());
    const Pickup ideal { sourceOhms, 1.0e-9, 1.0e12, 1.0e-18 };
    const auto& p = noGuitar ? ideal : (hb ? humbucker : singleCoil);
    auto& c = v.circuit;
    v.r4 = t.r4;
    v.ic2 = t.ic2;

    const int in = c.addNode(), vcc = c.addNode();
    c.addInput (in);
    c.addInput (vcc);
    const int p1 = c.addNode(), p2 = c.addNode(), gw = c.addNode(), b1 = c.addNode(), c1 = c.addNode(),
              e2 = c.addNode(), fw = c.addNode(), c2 = c.addNode(), o1 = c.addNode();
    const int e1 = t.re > 0.0 ? c.addNode() : 0;

    // chitarra (Thevenin della DI) e volume
    c.addResistor (in, p1, p.r);
    c.addInductor (p1, p2, p.l);
    c.addCapacitor (in, p2, p.c);
    c.addResistor (in, p2, p.loss);
    v.guitarTop = c.addResistor (p2, gw, minimumOhms);
    v.guitarBottom = c.addResistor (gw, 0, 500 * k);

    c.addCapacitor (gw, b1, 2.2 * uF);              // C1
    c.addResistor (e2, b1, 100 * k);                // retroazione

    // Q1
    c.addNpn (b1, c1, e1, t.is1, t.bf1, t.br);
    if (e1 != 0)
        c.addResistor (e1, 0, t.re);
    const double gm1 = (si ? ic1Si : ic1Ge) / thermal, gm2 = t.ic2 / thermal;
    c.addCapacitor (b1, e1, t.cje + gm1 * t.tf);
    c.addCapacitor (b1, c1, t.cjc);
    c.addResistor (c1, vcc, 33 * k);

    // Q2
    c.addNpn (c1, c2, e2, t.is2, t.bf2, t.br);
    c.addCapacitor (c1, e2, t.cje + gm2 * t.tf);
    c.addCapacitor (c1, c2, t.cjc);

    // FUZZ 1k B: dall'emettitore a massa, cursore su C2
    v.fuzzTop = c.addResistor (e2, fw, minimumOhms);
    v.fuzzBottom = c.addResistor (fw, 0, 1 * k);
    c.addCapacitor (fw, 0, 22 * uF);                // C2 (20 µF nell'originale, 22 nei cloni)

    v.r5 = c.addResistor (c2, o1, 8.2 * k);         // R5 / BIAS
    c.addResistor (o1, vcc, t.r4);                  // R4
    c.addOutput (o1);

    v.nodeB1 = b1;
    v.nodeC1 = c1;
    v.nodeE2 = e2;
    v.nodeC2 = c2;
    v.nodeOut = o1;
}

void TwoTransistorFuzz::applyControls (Variant& v)
{
    auto& c = v.circuit;
    const double a = Taper::audio (guitarSmoothed.getCurrentValue());
    c.setResistance (v.guitarTop, 500 * k * (1.0 - a) + minimumOhms);
    c.setResistance (v.guitarBottom, 500 * k * a + minimumOhms);

    const double f = fuzzSmoothed.getCurrentValue() / 10.0;   // 1k B: lineare
    c.setResistance (v.fuzzTop, 1 * k * (1.0 - f) + minimumOhms);
    c.setResistance (v.fuzzBottom, 1 * k * f + minimumOhms);

    // la corrente di Q2 cambia poco con R5: R5 = (Vcc - Vc) / Ic2 - R4
    const double r5 = (supply - collectorTarget (biasSmoothed.getCurrentValue())) / v.ic2 - v.r4;
    c.setResistance (v.r5, jmax (100.0, r5));
    c.update();
}

void TwoTransistorFuzz::prepareCircuit (double newRate)
{
    rate = newRate;
    for (auto* s : { &fuzzSmoothed, &biasSmoothed, &guitarSmoothed, &volumeSmoothed })
        s->reset (rate, 0.05);
    fuzzSmoothed.setCurrentAndTargetValue (fuzz->get());
    biasSmoothed.setCurrentAndTargetValue (bias->get());
    guitarSmoothed.setCurrentAndTargetValue (guitarVolume->get());
    volumeSmoothed.setCurrentAndTargetValue (volume->get());

    for (auto& v : variants)
    {
        v.circuit.prepare (rate);
        v.circuit.setTolerance (1e-6);
        applyControls (v);
        const double in[] { 0.0, supply };
        const bool ok = v.circuit.setOperatingPoint (in);
        v.rest = v.circuit.getState();
        v.outRest = v.circuit.getOperatingVoltage (v.nodeOut);
        v.operatingPoint = "Q1 B " + String (v.circuit.getOperatingVoltage (v.nodeB1), 3)
                         + " C " + String (v.circuit.getOperatingVoltage (v.nodeC1), 3)
                         + ", Q2 E " + String (v.circuit.getOperatingVoltage (v.nodeE2), 3)
                         + " C " + String (v.circuit.getOperatingVoltage (v.nodeC2), 2)
                         + (ok ? String() : String (" (NON CONVERGE)"));
    }

    active = roundToInt (transistor->get()) * 2 + roundToInt (pickup->get());
    hpState = variants[(size_t) active].outRest;
    declick = 1.0;
    declickStep = 0.0;
    untilUpdate = 0;
}

void TwoTransistorFuzz::processCircuit (float* samples, int n)
{
    fuzzSmoothed.setTargetValue (fuzz->get());
    biasSmoothed.setTargetValue (bias->get());
    guitarSmoothed.setTargetValue (guitarVolume->get());
    volumeSmoothed.setTargetValue (volume->get());

    // transistor o pickup cambiati: l'uscita scende in 5 ms sul circuito vecchio, poi il nuovo riparte dal
    // suo punto di lavoro e l'uscita risale in 20 ms
    const int wanted = roundToInt (transistor->get()) * 2 + roundToInt (pickup->get());
    if (wanted != active && declickStep >= 0.0)
        declickStep = -1.0 / (0.005 * rate);
    auto& v = variants[(size_t) active];
    auto& c = v.circuit;
    const double sign = active >= 2 ? 1.0 : -1.0;   // germanio PNP: specchio dell'NPN, y = -f(-x)

    for (int i = 0; i < n; ++i)
    {
        const bool moving = fuzzSmoothed.isSmoothing() || biasSmoothed.isSmoothing() || guitarSmoothed.isSmoothing();
        fuzzSmoothed.getNextValue();
        biasSmoothed.getNextValue();
        guitarSmoothed.getNextValue();
        if (--untilUpdate <= 0)
        {
            if (moving)
                applyControls (v);
            untilUpdate = updateInterval;
        }

        const double in[] { sign * (double) samples[i] * inputVolts, supply };
        double out = 0.0;
        c.process (in, &out);
        newtonIterations += c.getLastIterations();
        newtonMax = jmax (newtonMax, c.getLastIterations());
        ++newtonSamples;

        // C3 e VOLUME: passa-alto con la resistenza vista da C3 (sorgente R4 || R5, pot, carico) e partitore
        const double vol = Taper::audio (volumeSmoothed.getNextValue());
        const double bottom = volumePot * vol + minimumOhms, top = volumePot * (1.0 - vol) + minimumOhms;
        const double loaded = bottom * loadOhms / (bottom + loadOhms);
        const double r5 = 8.2 * k, source = v.r4 * r5 / (v.r4 + r5);
        const double total = source + top + loaded;
        const double coeff = std::exp (-1.0 / (c3 * total * rate));
        hpState = coeff * hpState + (1.0 - coeff) * out;
        double y = (out - hpState) * loaded / total;

        if (declickStep != 0.0)
        {
            declick = jlimit (0.0, 1.0, declick + declickStep);
            if (declick >= 1.0)
                declickStep = 0.0;
        }
        // rampa a coseno (con quella lineare gli spigoli si vedevano su un'uscita quasi sinusoidale)
        const double fade = declick >= 1.0 ? 1.0 : 0.5 - 0.5 * std::cos (MathConstants<double>::pi * declick);
        samples[i] = (float) (sign * y * fade * outputScale);

        if (declickStep < 0.0 && declick <= 0.0)
        {
            // a zero: passa al circuito nuovo e risale
            active = roundToInt (transistor->get()) * 2 + roundToInt (pickup->get());
            auto& next = variants[(size_t) active];
            next.circuit.setState (next.rest);
            applyControls (next);
            hpState = next.outRest;
            declickStep = 1.0 / (0.02 * rate);
            processCircuit (samples + i + 1, n - i - 1);   // resto del blocco col circuito nuovo (una volta sola)
            return;
        }
    }
}

const std::vector<PedalProcessor::FactoryPreset>& TwoTransistorFuzz::getFactoryPresets() const
{
    static const std::vector<FactoryPreset> presets {
        { "Germanium Classic", { { "volume", 7.0f }, { "fuzz", 10.0f }, { "bias", 5.0f }, { "guitar", 10.0f }, { "transistor", 0.0f }, { "pickup", 0.0f } } },
        { "Volume Knob Clean", { { "volume", 9.0f }, { "fuzz", 10.0f }, { "bias", 5.0f }, { "guitar", 6.0f }, { "transistor", 0.0f }, { "pickup", 0.0f } } },
        { "Silicon Lead",      { { "volume", 6.0f }, { "fuzz", 10.0f }, { "bias", 5.0f }, { "guitar", 10.0f }, { "transistor", 1.0f }, { "pickup", 0.0f } } },
        { "Humbucker Fuzz",    { { "volume", 7.0f }, { "fuzz", 8.0f }, { "bias", 5.0f }, { "guitar", 10.0f }, { "transistor", 0.0f }, { "pickup", 1.0f } } },
        { "Low Fuzz Crunch",   { { "volume", 8.0f }, { "fuzz", 4.0f }, { "bias", 5.0f }, { "guitar", 10.0f }, { "transistor", 0.0f }, { "pickup", 0.0f } } },
        { "Low Bias",          { { "volume", 8.0f }, { "fuzz", 10.0f }, { "bias", 1.5f }, { "guitar", 10.0f }, { "transistor", 0.0f }, { "pickup", 0.0f } } },
    };
    return presets;
}

String TwoTransistorFuzz::getDiagnostics() const
{
    String s;
    const char* names[] { "Ge/SC", "Ge/HB", "Si/SC", "Si/HB" };
    for (int i = 0; i < 4; ++i)
        s << names[i] << ": " << variants[(size_t) i].operatingPoint << " | ";
    return s + "Newton " + String (newtonIterations / jmax ((int64) 1, newtonSamples), 2)
         + " iterazioni medie per campione, massimo " + String (newtonMax);
}
