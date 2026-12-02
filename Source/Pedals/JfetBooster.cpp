#include "JfetBooster.h"
#include "Taper.h"

using namespace juce;

namespace
{
    constexpr double k = 1e3, nF = 1e-9, uF = 1e-6;
    constexpr int updateInterval = 32;

    // 2N5457: Idss e Vp scelti perché tornino le tensioni misurate su un esemplare (tagboardeffects:
    // source 1,08 V, drain 6,28 V a 8,2 V di alimentazione); lambda: scelta (r_ds ~ 400k a 0,23 mA)
    constexpr double jfetIdss = 3.0e-3, jfetVp = -1.5, jfetLambda = 0.01;

    // inseguitore (2SC1815, 10k sull'emettitore): VBE e limiti dell'emettitore
    constexpr double followerVbe = 0.6, followerHeadroom = 0.2;

    // uscita: C7 10 µF verso 100 Ω + 18k + 47k (passa-alto a 0,24 Hz)
    constexpr double r9 = 100.0, r10 = 18 * k, r11 = 47 * k, c7 = 10 * uF;

    // scala fisica (1,0 = 2,5 V anche in uscita): il guadagno del booster resta quello vero
    constexpr double outputScale = 1.0 / JfetBooster::inputVolts;
}

JfetBooster::Info JfetBooster::getInfo()
{
    Info i;
    i.identifier = "ChainRig JFET Booster";
    i.name = "EP Booster";   // nome scelto dall'utente; identificatore neutro
    i.descriptiveName = "Discrete JFET clean boost with bright and +3 dB switches (built-in)";
    i.category = "Drive";
    i.menuCategory = "Boost";
    i.uniqueId = 0x4a464231;   // "JFB1"
    i.oversamplingOrder = 1;   // 2x

    i.look.enclosureTop = Colour (0xff2b2b2e);
    i.look.enclosureBottom = Colour (0xff141416);
    i.look.ink = Colour (0xffe9e4d8);
    i.look.knob = Colour (0xff0e0e0e);
    i.look.pointer = Colour (0xffe9e4d8);
    i.look.led = Colour (0xff3d7bff);
    i.look.brushed = true;
    i.look.subtitle = "DISCRETE PRE-AMP";
    i.look.emblem = Artwork::tapeLoop();
    i.look.wear = 0.2f;
    return i;
}

JfetBooster::JfetBooster() : PedalProcessor (getInfo())
{
    boost  = addKnob ("boost", "Boost", 0.0f);     // 0 = minimo del manuale: +6,6 dB con +3dB acceso (manuale: +3 dB)
    plus3  = addSwitch ("plus3", "+3dB", true);     // predefiniti del manuale: +3dB e BRIGHT accesi
    bright = addSwitch ("bright", "Bright", true);

    auto& c = stage;
    const int in = c.addNode(), vcc = c.addNode(), vref = c.addNode();
    c.addInput (in);
    c.addInput (vcc);
    c.addInput (vref);
    const int a = c.addNode(), g = c.addNode(), d = c.addNode(), s = c.addNode(), x = c.addNode(),
              y = c.addNode(), z = c.addNode(), b = c.addNode();
    c.addResistor (in, 0, 1000 * k);                // R1
    c.addCapacitor (in, a, 47 * nF);                // C1
    c.addResistor (a, g, 33 * k);                   // R2
    c.addResistor (g, 0, 1000 * k);                 // R3
    c.addResistor (d, vcc, 8.2 * k);                // drain (tracciature dell'originale)
    c.addNjfet (g, d, s, jfetIdss, jfetVp, jfetLambda);
    c.addResistor (s, 0, 4.7 * k);                  // R4
    c.addCapacitor (s, x, 10 * uF);                 // C4
    boostResistor = c.addResistor (x, 0, 10 * k);   // BOOST C10k (reostato)
    c.addCapacitor (d, y, 10 * uF);                 // C2
    c.addResistor (y, z, 1 * k);                    // R5
    brightResistor = c.addResistor (z, b, 15 * k);  // R6, cortocircuitata da BRIGHT
    c.addResistor (b, vref, 1000 * k);              // R7
    c.addCapacitor (b, 0, 3.3 * nF);                // C6
    c.addOutput (b);
    nodeDrain = d;
    nodeSource = s;
    nodeBase = b;
}

void JfetBooster::applyControls (bool force)
{
    if (! force && ! boostSmoothed.isSmoothing() && lastBright == (bright->get() > 0.5f))
        return;

    // C10k collegato a reostato. Curva misurata (2/12) su 7 catture NAM di un esemplare (gpso, BOOST 0-100%):
    // frazione dei 10k che dà al modello lo stesso guadagno relativo a 1 kHz. Il pedale catturato resta
    // quasi fermo fino a un quarto della corsa e sale tra 4 e 5; al minimo lascia 6,4k (escursione 12,1 dB
    // invece dei 13,3 del pot intero). Con la curva C teorica (Taper::audio (10 - x)) il guadagno saliva subito.
    static constexpr double x[] { 0.0, 2.5, 4.0, 5.0, 6.0, 7.5, 10.0 };
    static constexpr double y[] { 0.64094, 0.58329, 0.22269, 0.0592, 0.03683, 0.0189, 0.0 };
    static constexpr double m[] { -0.01193, -0.06814, -0.20194, -0.06599, -0.01219, -0.00976, -0.00756 };
    stage.setResistance (boostResistor, 10 * k * Taper::measured (x, y, m, boostSmoothed.getCurrentValue()) + 1.0);
    lastBright = bright->get() > 0.5f;
    stage.setResistance (brightResistor, lastBright ? 1.0e-3 : 15 * k);
    stage.update();
}

void JfetBooster::prepareCircuit (double rate)
{
    boostSmoothed.reset (rate, 0.05);
    boostSmoothed.setCurrentAndTargetValue (boost->get());

    stage.prepare (rate);
    stage.setTolerance (1e-6);
    applyControls (true);

    const double in[] { 0.0, supply, supply * 0.5 };
    const bool ok = stage.setOperatingPoint (in);
    baseRest = stage.getOperatingVoltage (nodeBase);

    hpCoeff = std::exp (-1.0 / ((r9 + r10 + r11) * c7 * rate));
    hpState = 0.0;

    operatingPoint = "DC " + String (supply, 2) + " V: JFET D " + String (stage.getOperatingVoltage (nodeDrain), 2)
                   + " S " + String (stage.getOperatingVoltage (nodeSource), 3) + ", base " + String (baseRest, 2)
                   + (ok ? String() : String (" (NON CONVERGE)"));
    untilUpdate = 0;
}

void JfetBooster::processCircuit (float* samples, int n)
{
    boostSmoothed.setTargetValue (boost->get());

    // +3dB: toglie la 18k dal partitore d'uscita su 47k
    const double r = plus3->get() > 0.5f ? r9 : r9 + r10;
    outGain = r11 / (r + r11);

    const double emitterRest = baseRest - followerVbe;
    for (int i = 0; i < n; ++i)
    {
        if (--untilUpdate <= 0)
        {
            applyControls (false);
            untilUpdate = updateInterval;
        }
        boostSmoothed.getNextValue();

        const double in[] { (double) samples[i] * inputVolts, supply, supply * 0.5 };
        double vb = 0.0;
        stage.process (in, &vb);
        newtonIterations += stage.getLastIterations();
        newtonMax = jmax (newtonMax, stage.getLastIterations());
        ++newtonSamples;

        // inseguitore: l'emettitore non scende sotto massa e non sale oltre l'alimentazione
        const double e = jlimit (0.0, supply - followerHeadroom, vb - followerVbe) - emitterRest;
        // C7 e il carico d'uscita: passa-alto del primo ordine (toglie anche quello che resta in continua)
        hpState = hpCoeff * hpState + (1.0 - hpCoeff) * e;
        samples[i] = (float) ((e - hpState) * outGain * outputScale);
    }
}

String JfetBooster::getDiagnostics() const
{
    return operatingPoint + " | Newton " + String (newtonIterations / jmax ((int64) 1, newtonSamples), 2)
         + " iterazioni medie per campione, massimo " + String (newtonMax);
}
