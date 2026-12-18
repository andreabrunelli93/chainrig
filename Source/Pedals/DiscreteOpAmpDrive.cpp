#include "DiscreteOpAmpDrive.h"
#include "Taper.h"

using namespace juce;

namespace
{
    constexpr double k = 1e3, nF = 1e-9, pF = 1e-12, uF = 1e-6;
    constexpr int updateInterval = 32;
    constexpr double supply = 8.0;     // +8 V dal moltiplicatore di capacità (Q2) sui 9 V
    constexpr double vref = 4.0;       // +4 V (IC1A con 10k / 10k)
    constexpr double minimumOhms = 1.0;

    // JFET 2SK184-GR (coppie differenziali): Idss nella fascia GR 2,6-6,5 mA, |Yfs| ~15 mS -> Vp ~-0,55 V
    // (scelta: valori tipici, coppia uguale). PNP 2SA1335-GR: hFE 200-400 (scelta 300), Is tipico.
    constexpr double jfetIdss = 4.0e-3, jfetVp = -0.55;
    constexpr double pnpIs = 2.0e-14, pnpBf = 300.0, pnpBr = 5.0;
    // 1SS133 come l'1N4148 (Is 2,52 nA, n 1,752); due in serie per verso
    constexpr double diodeIs = 2.52e-9, diodeN = 2.0 * 1.752;

    // op-amp d'uscita (M5218 a 8 V): l'uscita arriva a circa 1 V dai rail (scelta)
    constexpr double railVolts = 3.0;
    inline double rail (double x) noexcept
    {
        const double a = std::abs (x) / railVolts;
        return a < 0.8 ? x : std::copysign (railVolts * (0.8 + 0.2 * std::tanh ((a - 0.8) / 0.2)), x);
    }

    // scala d'uscita: quella fisica (1,0 = 2,5 V). Il pedale ha molto guadagno: sulla chitarra registrata
    // (-32 dBFS RMS), con GAIN 5 l'uscita è -27,2 dBFS a LEVEL 5 e -31,6 a LEVEL 4 (predefinito, circa il bypass)
    constexpr double outputScale = 1.0 / DiscreteOpAmpDrive::inputVolts;
}

DiscreteOpAmpDrive::Info DiscreteOpAmpDrive::getInfo()
{
    Info i;
    i.identifier = "ChainRig Discrete Op-Amp Overdrive";
    i.name = "Blues Driver";   // nome scelto dall'utente; identificatore neutro
    i.descriptiveName = "Overdrive with two discrete JFET op-amp stages and a post-gain bass bump, Standard and Custom modes (built-in)";
    i.category = "Overdrive";
    i.menuCategory = "Distortion / Overdrive";
    i.uniqueId = 0x42445231;   // "BDR1"
    i.oversamplingOrder = 1;   // 2x: GAIN 10, -20 dBFS, righe ripiegate -64/-45/-31 dB a 330/1187/2637 Hz (4x: -75/-56/-41, CPU quasi doppia; 2x scelto dall'utente)

    // corpo blu cobalto, scritte bianche, manopole nere
    i.look.enclosureTop = Colour (0xff2a5fb4);
    i.look.enclosureBottom = Colour (0xff163a78);
    i.look.ink = Colour (0xfff2f4f8);
    i.look.knob = Colour (0xff121316);
    i.look.pointer = Colour (0xfff2f4f8);
    i.look.led = Colour (0xffff3b2f);
    i.look.subtitle = "DISCRETE OVERDRIVE";
    i.look.emblem = Artwork::steeringNote();
    i.look.wear = 0.3f;
    i.look.knobRows = { 3 };
    return i;
}

DiscreteOpAmpDrive::DiscreteOpAmpDrive() : PedalProcessor (getInfo())
{
    level = addKnob ("level", "Level", 4.0f);
    tone  = addKnob ("tone", "Tone", 5.0f);
    gain  = addKnob ("gain", "Gain", 5.0f);
    mode  = addSelector ("mode", "Mode", { "Standard", "Custom" }, 0);

    for (int i = 0; i < 2; ++i)
        build (variants[(size_t) i], i == 1);

    // C: op-amp d'uscita non invertente, giratore Q7 (inseguitore ideale con re ~ 1/gm a 0,34 mA)
    {
        auto& c = output;
        const int in = c.addNode(), n = c.addNode(), out = c.addNode(), g = c.addNode(), bq = c.addNode(),
                  eq = c.addNode(), e = c.addNode();
        c.addInput (in);
        c.addOpAmp (n, in, out);
        c.addResistor (n, out, 5.6 * k);         // R6 (6k8 nel Blue Steel: lo schema di fabbrica ha 5k6)
        c.addCapacitor (n, out, 2.2 * nF);       // C8
        c.addCapacitor (n, g, 56 * nF);          // C9
        c.addCapacitor (g, bq, 56 * nF);         // C16
        c.addResistor (bq, 0, 470 * k);          // R10 verso Vref
        c.addOpAmp (eq, bq, eq);                 // Q7: inseguitore di emettitore
        c.addResistor (eq, e, 77.0);             // re
        c.addResistor (g, e, 1.2 * k);           // R21
        c.addResistor (e, 0, 10 * k);            // R20 (a massa: per il segnale come Vref)
        c.addOutput (out);
    }
}

void DiscreteOpAmpDrive::build (Variant& v, bool custom)
{
    // differenze del BD-2W rispetto al BD-2 (in entrambi i modi): condensatori d'ingresso 1 µF, R31 1k2
    // invece di 1k5, C20 47p invece di 100p, C17 6n8 e C19 4n7 invece di 5n6 e 5n6
    {
        auto& c = v.a;
        const int in = c.addNode(), vcc = c.addNode(), vb = c.addNode();
        c.addInput (in);
        c.addInput (vcc);
        c.addInput (vb);
        const int g1 = c.addNode(), s1 = c.addNode(), d1 = c.addNode(), x = c.addNode(), f1 = c.addNode(),
                  p1 = c.addNode(), q1 = c.addNode(), a1 = c.addNode(), t = c.addNode(), m = c.addNode(),
                  b = c.addNode(), g2 = c.addNode();

        c.addCapacitor (in, g1, 1 * uF);                // C16 (0,1 µF nel BD-2)
        c.addResistor (g1, vb, 220 * k);                // R23
        c.addNjfetSaturated (g1, d1, s1, jfetIdss, jfetVp);   // Q10 (sempre in saturazione: vds >= 1 V)
        c.addNjfetSaturated (f1, vcc, s1, jfetIdss, jfetVp);  // Q11
        c.addResistor (s1, 0, 4.7 * k);                 // R30
        c.addResistor (vcc, d1, 2.2 * k);               // R28
        c.addPnp (d1, x, vcc, pnpIs, pnpBf, pnpBr);     // Q9
        c.addCapacitor (d1, x, 47 * pF);                // C21
        c.addResistor (x, 0, 2.2 * k);                  // R32
        // retroazione: R29 22k + VR1A (reostato), C23 47p; R31 + C22 verso massa
        c.addResistor (f1, p1, 22 * k);                 // R29
        v.gainA = c.addResistor (p1, x, 125 * k);       // VR1A
        c.addCapacitor (f1, x, 47 * pF);                // C23
        c.addResistor (f1, q1, 1.2 * k);                // R31 (1k5 nel BD-2)
        c.addCapacitor (q1, 0, 0.15 * uF);              // C22
        // rete fissa
        c.addCapacitor (x, a1, 220 * pF);               // C26
        c.addResistor (a1, t, 330 * k);                 // R37
        c.addResistor (x, m, 100 * k);                  // R38
        c.addCapacitor (m, t, 0.1 * uF);                // C34
        c.addCapacitor (m, b, 0.047 * uF);              // C35
        c.addResistor (t, b, custom ? 1000 * k * 10 * k / (1000 * k + 10 * k) : 1000 * k);   // R50 (|| 10k: TIGHT)
        c.addResistor (b, 0, 15 * k);                   // R51
        c.addDiodePair (t, 0, diodeIs, diodeN);         // D7-D10
        c.addCapacitor (t, g2, custom ? 2.2 * nF + 6.8 * nF : 2.2 * nF);   // C27 (+ C41, valore scelto sulla misura di Chuck D. Bones)
        c.addResistor (g2, vb, 1000 * k);               // R35
        c.addOutput (g2);
        v.nodeX1 = x;
        v.nodeS1 = s1;
        v.nodeG2 = g2;
    }
    {
        auto& c = v.b;
        const int g2 = c.addNode(), vcc = c.addNode(), vb = c.addNode();
        c.addInput (g2);
        c.addInput (vcc);
        c.addInput (vb);
        const int s2 = c.addNode(), d2 = c.addNode(), y = c.addNode(), f2 = c.addNode(), p2 = c.addNode(),
                  q2 = c.addNode(), z = c.addNode(), tp = c.addNode(), tw = c.addNode(), tb = c.addNode(),
                  vw = c.addNode(), o = c.addNode();

        c.addNjfetSaturated (g2, d2, s2, jfetIdss, jfetVp);   // Q14
        c.addNjfetSaturated (f2, vcc, s2, jfetIdss, jfetVp);  // Q13
        c.addResistor (s2, 0, 4.7 * k);                 // R36
        c.addResistor (vcc, d2, 2.2 * k);               // R33
        c.addPnp (d2, y, vcc, pnpIs, pnpBf, pnpBr);     // Q12
        c.addCapacitor (d2, y, 47 * pF);                // C20 (100p nel BD-2)
        c.addResistor (y, 0, 2.2 * k);                  // R25
        c.addResistor (f2, p2, 33 * k);                 // R27
        v.gainB = c.addResistor (p2, y, 125 * k);       // VR1B
        c.addCapacitor (f2, y, 100 * pF);               // C25
        c.addResistor (f2, q2, 2.2 * k);                // R34
        c.addCapacitor (q2, 0, 1 * uF);                 // C24
        // passa-basso, TONE, LEVEL
        c.addResistor (y, z, 5.6 * k);                  // R26
        c.addCapacitor (y, z, 6.8 * nF);                // C17 (5n6 nel BD-2)
        c.addCapacitor (z, 0, custom ? 4.7 * nF + 4.7 * nF : 4.7 * nF);    // C19 (+ C43, valore scelto)
        c.addCapacitor (z, tp, custom ? 18 * nF + 22 * nF : 18 * nF);     // C100 (+ C44: 40 nF in tutto)
        v.toneTop = c.addResistor (tp, tw, 5 * k);      // VR2 10k B
        v.toneBottom = c.addResistor (tw, tb, 5 * k);
        c.addCapacitor (tb, 0, 18 * nF);                // C101
        v.levelTop = c.addResistor (tw, vw, 50 * k);    // VR3 100k A
        v.levelBottom = c.addResistor (vw, 0, 50 * k);
        c.addCapacitor (vw, o, 47 * nF);                // C10
        c.addResistor (o, vb, 470 * k);                 // R13
        c.addOutput (o);
        v.nodeY2 = y;
        v.nodeS2 = s2;
        v.nodeOut = o;
    }
}

void DiscreteOpAmpDrive::applyControls (Variant& v)
{
    const double g = 250 * k * Taper::audio (gainSmoothed.getCurrentValue()) + minimumOhms;
    v.a.setResistance (v.gainA, g);
    v.b.setResistance (v.gainB, g);

    const double t = toneSmoothed.getCurrentValue() / 10.0;   // 10 = cursore verso C100 = acuti
    v.b.setResistance (v.toneTop, 10 * k * (1.0 - t) + minimumOhms);
    v.b.setResistance (v.toneBottom, 10 * k * t + minimumOhms);

    const double l = Taper::audio (levelSmoothed.getCurrentValue());
    v.b.setResistance (v.levelTop, 100 * k * (1.0 - l) + minimumOhms);
    v.b.setResistance (v.levelBottom, 100 * k * l + minimumOhms);
    v.a.update();
    v.b.update();
}

void DiscreteOpAmpDrive::prepareCircuit (double newRate)
{
    rate = newRate;
    for (auto* s : { &gainSmoothed, &toneSmoothed, &levelSmoothed })
        s->reset (rate, 0.05);
    gainSmoothed.setCurrentAndTargetValue (gain->get());
    toneSmoothed.setCurrentAndTargetValue (tone->get());
    levelSmoothed.setCurrentAndTargetValue (level->get());

    for (auto& v : variants)
    {
        v.a.prepare (rate);
        v.b.prepare (rate);
        v.a.setTolerance (1e-6);
        v.b.setTolerance (1e-6);
        applyControls (v);
        const double inA[] { 0.0, supply, vref };
        const bool okA = v.a.setOperatingPoint (inA);
        v.g2Rest = v.a.getOperatingVoltage (v.nodeG2);
        const double inB[] { v.g2Rest, supply, vref };
        const bool okB = v.b.setOperatingPoint (inB);
        v.restA = v.a.getState();
        v.restB = v.b.getState();
        v.outRest = v.b.getOperatingVoltage (v.nodeOut);
        v.operatingPoint = "stage 1 out " + String (v.a.getOperatingVoltage (v.nodeX1), 3)
                         + " S " + String (v.a.getOperatingVoltage (v.nodeS1), 3)
                         + ", stage 2 out " + String (v.b.getOperatingVoltage (v.nodeY2), 3)
                         + " S " + String (v.b.getOperatingVoltage (v.nodeS2), 3)
                         + ", op-amp in " + String (v.outRest, 3)
                         + (okA && okB ? String() : String (" (NON CONVERGE)"));
    }
    output.prepare (rate);

    active = roundToInt (mode->get());
    declick = 1.0;
    declickStep = 0.0;
    untilUpdate = 0;
}

void DiscreteOpAmpDrive::processCircuit (float* samples, int n)
{
    gainSmoothed.setTargetValue (gain->get());
    toneSmoothed.setTargetValue (tone->get());
    levelSmoothed.setTargetValue (level->get());

    // modo cambiato: l'uscita scende in 5 ms, poi il circuito nuovo riparte dal suo punto di lavoro e
    // l'uscita risale in 20 ms
    if (roundToInt (mode->get()) != active && declickStep >= 0.0)
        declickStep = -1.0 / (0.005 * rate);

    auto& v = variants[(size_t) active];
    for (int i = 0; i < n; ++i)
    {
        const bool moving = gainSmoothed.isSmoothing() || toneSmoothed.isSmoothing() || levelSmoothed.isSmoothing();
        gainSmoothed.getNextValue();
        toneSmoothed.getNextValue();
        levelSmoothed.getNextValue();
        if (--untilUpdate <= 0)
        {
            if (moving)
                applyControls (v);
            untilUpdate = updateInterval;
        }

        const double inA[] { (double) samples[i] * inputVolts, supply, vref };
        double g2 = 0.0;
        v.a.process (inA, &g2);
        const double inB[] { g2, supply, vref };
        double o = 0.0;
        v.b.process (inB, &o);
        newtonIterations += v.a.getLastIterations() + v.b.getLastIterations();
        newtonMax = jmax (newtonMax, v.a.getLastIterations() + v.b.getLastIterations());
        ++newtonSamples;

        const double inC[] { o - vref };
        double y = 0.0;
        output.process (inC, &y);
        y = rail (y);

        if (declickStep != 0.0)
        {
            declick = jlimit (0.0, 1.0, declick + declickStep);
            if (declick >= 1.0)
                declickStep = 0.0;
        }
        // rampa a coseno: con quella lineare gli spigoli all'inizio e alla fine si vedevano (seconda differenza
        // 12 volte quella a regime su un'uscita quasi sinusoidale)
        const double fade = declick >= 1.0 ? 1.0 : 0.5 - 0.5 * std::cos (MathConstants<double>::pi * declick);
        samples[i] = (float) (y * fade * outputScale);

        if (declickStep < 0.0 && declick <= 0.0)
        {
            active = roundToInt (mode->get());
            auto& next = variants[(size_t) active];
            next.a.setState (next.restA);
            next.b.setState (next.restB);
            applyControls (next);
            declickStep = 1.0 / (0.02 * rate);
            processCircuit (samples + i + 1, n - i - 1);   // resto del blocco col circuito nuovo (una volta sola)
            return;
        }
    }
}

const std::vector<PedalProcessor::FactoryPreset>& DiscreteOpAmpDrive::getFactoryPresets() const
{
    static const std::vector<FactoryPreset> presets {
        { "Standard Drive",    { { "level", 4.0f }, { "tone", 5.0f }, { "gain", 5.0f }, { "mode", 0.0f } } },
        { "Custom Drive",      { { "level", 3.7f }, { "tone", 5.0f }, { "gain", 5.0f }, { "mode", 1.0f } } },
        { "Edge of Breakup",   { { "level", 4.7f }, { "tone", 6.0f }, { "gain", 2.5f }, { "mode", 0.0f } } },
        { "Fat Crunch",        { { "level", 3.6f }, { "tone", 5.0f }, { "gain", 6.5f }, { "mode", 1.0f } } },
        { "Singing Lead",      { { "level", 3.3f }, { "tone", 6.5f }, { "gain", 9.0f }, { "mode", 1.0f } } },
        { "Dark Blues",        { { "level", 4.0f }, { "tone", 2.0f }, { "gain", 6.0f }, { "mode", 0.0f } } },
    };
    return presets;
}

String DiscreteOpAmpDrive::getDiagnostics() const
{
    String s;
    const char* names[] { "Standard", "Custom" };
    for (int i = 0; i < 2; ++i)
        s << names[i] << ": " << variants[(size_t) i].operatingPoint << "\n";
    if (newtonSamples > 0)
        s << "Newton: average " << String (newtonIterations / (double) newtonSamples, 2) << ", max " << newtonMax << "\n";
    return s;
}
