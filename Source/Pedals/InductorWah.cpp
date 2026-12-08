#include "InductorWah.h"
#include "Expression.h"
#include "Taper.h"

using namespace juce;

namespace
{
    constexpr double k = 1e3, nF = 1e-9, uF = 1e-6;
    constexpr double potOhms = 100 * k, potMin = 1.0;

    // MPSA18: Is e beta scelti (hFE 500-1500 da datasheet); la polarizzazione la decide la
    // retroazione, controllata contro le tensioni misurate da R.G. Keen (Q1 C 4,14 V, Q2 B 3,64 V)
    constexpr double bjtIs = 2.0e-14, betaF = 500.0, betaR = 4.0;
    // induttanza: 660 mH (schema Dunlop di schematicheaven; scelta dell'utente il 2/12 dopo il confronto con
    // la cattura del GCB-95F, il cui tallone a 347 Hz con 500 mH non si raggiunge), 60 Ω (geofex: 40-75 Ω)
    constexpr double inductorHenry = 0.66, inductorOhms = 60.0;

    // il pedale d'espressione ha 128 passi: filtro a un polo sulla posizione, come il pitch shifter
    constexpr double smoothSeconds = 0.015;
    // pedale fermo: matrici ricontrollate ogni 32 campioni (con l'oversampling 2x: 0,33 ms a 48 kHz)
    constexpr int updateInterval = 32;
    // mentre il pedale si muove (pedale d'espressione, AUTO) ogni 4 campioni: ogni 32 gli scalini della
    // resistenza davano sopra 8 kHz -37…-68 dB (segnale pulito; pedale fermo -110), ogni 8 -48…-80, ogni 4
    // -65…-91. CPU: AUTO suonando 2%, pedale d'espressione 0-127-0 in 1 s senza sosta 5,6% (ogni 32: 2,4%)
    constexpr int movingInterval = 4;

    // scala fisica (1,0 = 2,5 V anche in uscita): il wah vero sta sotto il bypass fuori dal picco
    constexpr double outputScale = 1.0 / InductorWah::inputVolts;
}

double InductorWah::wiperForTreadle (double t) noexcept
{
    // curva del pedale tarata (2/12) sulle 10 posizioni di un GCB-95F catturato (Tone Monks, NAM): picco a
    // 347, 402, 478, 588, 729, 890, 1040, 1258, 1548, 1732 Hz a passi uguali del pedale (il tallone del
    // modello si ferma a 352 Hz). Frazione al cursore ricavata con mna_ac dal circuito con 660 mH.
    // La punta non arriva al cursore a massa (1948 Hz): il pedale vero non gira il pot fino in fondo.
    static constexpr double x[] { 0.0, 1.1111, 2.2222, 3.3333, 4.4444, 5.5556, 6.6667, 7.7778, 8.8889, 10.0 };
    static constexpr double y[] { 1.0, 0.74224, 0.49719, 0.30031, 0.17729, 0.10758, 0.07017, 0.03852, 0.01603, 0.00723 };
    static constexpr double m[] { -0.23198, -0.22626, -0.19887, -0.14395, -0.08673, -0.04820, -0.03108, -0.02436, -0.01408,
                                  -0.00792 };
    return Taper::measured (x, y, m, t * 10.0);
}

InductorWah::Info InductorWah::getInfo()
{
    Info i;
    i.identifier = "ChainRig Inductor Wah";
    i.name = "Cry Baby";   // nome scelto dall'utente; identificatore neutro
    i.descriptiveName = "Inductor wah with expression-pedal treadle (built-in)";
    i.category = "Filter";
    i.menuCategory = "Filter";
    i.uniqueId = 0x57414831;   // "WAH1"
    i.oversamplingOrder = 1;   // 2x

    i.look.enclosureTop = Colour (0xff2a2a2c);
    i.look.enclosureBottom = Colour (0xff111112);
    i.look.ink = Colour (0xffd9d4c8);
    i.look.knob = Colour (0xff141414);
    i.look.pointer = Colour (0xffd9d4c8);
    i.look.led = Colour (0xffff3b2f);
    i.look.subtitle = "WAH WAH";
    i.look.emblem = Artwork::cryingMoon();
    i.look.wear = 0.35f;
    return i;
}

InductorWah::InductorWah() : PedalProcessor (getInfo())
{
    treadle = addKnob ("treadle", "Treadle", 10.0f);  // 10 (scelta dell'utente, 3/12): AUTO fa tutta la spazzata; senza AUTO né pedale d'espressione = punta
    sens    = addKnob ("sens",    "Sens",    5.0f);
    decay   = addKnob ("decay",   "Decay",   5.0f);
    autoWah = addSwitch ("auto",  "Auto",    false);

    auto& c = circuit;
    const int in = c.addNode(), vcc = c.addNode();
    c.addInput (in);
    c.addInput (vcc);
    const int a = c.addNode(), b1 = c.addNode(), m = c.addNode(), ln = c.addNode(), t = c.addNode(),
              c1 = c.addNode(), e1 = c.addNode(), o = c.addNode(), w = c.addNode(), b2 = c.addNode(),
              c2 = c.addNode(), e2 = c.addNode();
    c.addResistor (in, a, 68 * k);                  // resistenza d'ingresso
    c.addCapacitor (a, b1, 10 * nF);                // condensatore d'ingresso
    c.addResistor (b1, m, 1.5 * k);                 // 1,5k verso l'induttanza
    c.addInductor (m, ln, inductorHenry);           // induttanza
    c.addResistor (ln, t, inductorOhms);            // sua resistenza in continua
    c.addResistor (m, t, 33 * k);                   // 33k in parallelo
    c.addResistor (t, c1, 470 * k);                 // polarizzazione dal collettore
    c.addResistor (t, 0, 82 * k);                   // 82k
    c.addCapacitor (t, 0, 4.7 * uF);                // 4,7 µF
    c.addResistor (c1, vcc, 22 * k);                // collettore Q1
    c.addResistor (e1, 0, 390);                     // emettitore Q1
    c.addNpn (b1, c1, e1, bjtIs, betaF, betaR);
    c.addCapacitor (c1, o, 220 * nF);               // uscita
    potTop = c.addResistor (o, w, potOhms * 0.5);   // pedale 100k: alto -> cursore
    potBottom = c.addResistor (w, 0, potOhms * 0.5);
    c.addCapacitor (w, b2, 220 * nF);               // cursore -> base Q2
    c.addResistor (c1, b2, 470 * k);                // polarizzazione Q2
    c.addResistor (c2, vcc, 1 * k);                 // collettore Q2
    c.addResistor (e2, 0, 10 * k);                  // emettitore Q2
    c.addNpn (b2, c2, e2, bjtIs, betaF, betaR);
    c.addCapacitor (e2, m, 10 * nF);                // condensatore d'accordo
    c.addOutput (o);

    nodeC1 = c1; nodeB1 = b1; nodeE1 = e1; nodeB2 = b2; nodeE2 = e2; nodeOut = o;
}

float InductorWah::currentTreadle() const noexcept
{
    const float e = ExpressionPedal::value.load (std::memory_order_relaxed);
    return e >= 0.0f ? e : treadle->get() / 10.0f;
}

float InductorWah::getKnobDisplayValue (int index) const
{
    // con AUTO la manopola mostra dove sta il pedale in quel momento
    if (index == 0)
        return (autoWah->get() > 0.5f ? displayTreadle.load (std::memory_order_relaxed) : currentTreadle()) * 10.0f;
    return PedalProcessor::getKnobDisplayValue (index);
}

void InductorWah::setWiper (double fraction)
{
    circuit.setResistance (potTop, potOhms * (1.0 - fraction) + potMin);
    circuit.setResistance (potBottom, potOhms * fraction + potMin);
    circuit.update();
}

void InductorWah::prepareCircuit (double sampleRate)
{
    rate = sampleRate;
    smoothCoeff = 1.0 - std::exp (-1.0 / (smoothSeconds * rate));
    attackCoeff = 1.0 - std::exp (-1.0 / (0.002 * rate));   // AUTO: attacco del rivelatore 2 ms
    follower = 0.0;
    treadleMin = 1.0;
    treadleMax = 0.0;
    treadleNow = currentTreadle();
    autoTarget = treadleNow;

    circuit.prepare (sampleRate);
    circuit.setTolerance (1e-6);
    setWiper (wiperForTreadle (treadleNow));

    const double in[] { 0.0, supply };
    const bool ok = circuit.setOperatingPoint (in);
    outRest = circuit.getOperatingVoltage (nodeOut);

    operatingPoint = "DC " + String (supply, 2) + " V: Q1 C " + String (circuit.getOperatingVoltage (nodeC1), 2)
                   + " B " + String (circuit.getOperatingVoltage (nodeB1), 3)
                   + " E " + String (circuit.getOperatingVoltage (nodeE1), 3)
                   + "; Q2 B " + String (circuit.getOperatingVoltage (nodeB2), 2)
                   + " E " + String (circuit.getOperatingVoltage (nodeE2), 2)
                   + (ok ? String() : String (" (NON CONVERGE)"));
    untilUpdate = 0;
}

void InductorWah::processCircuit (float* samples, int n)
{
    const double base = currentTreadle();
    const bool automatic = autoWah->get() > 0.5f;

    // AUTO (aggiunta di ChainRig, non nel pedale vero): un rivelatore di livello sull'ingresso sposta il
    // pedale dal tallone fino a TREADLE (o al pedale d'espressione), che fa da escursione. SENS: la soglia va
    // da -20 dBFS (0) a -60 dBFS (10), il pedale arriva a TREADLE 30 dB sopra la soglia. DECAY: ritorno da
    // 50 ms (0) a 2 s (10). Prima (fino al 3/12) partiva da TREADLE verso la punta: con TREADLE 5 la spazzata
    // copriva un'ottava sola (890 Hz-1,7 kHz), "fa pochissimo wah" (l'utente)
    const double threshold = -20.0 - 4.0 * (double) sens->get();
    const double releaseCoeff = 1.0 - std::exp (-1.0 / (0.05 * std::pow (40.0, (double) decay->get() / 10.0) * rate));
    // il bersaglio resta da un blocco all'altro: ripartendo da TREADLE a ogni blocco il pedale veniva tirato
    // verso il tallone fino al primo aggiornamento (scalini di ~1 mV ai confini dei blocchi)
    if (! automatic)
        autoTarget = base;
    double& target = autoTarget;

    for (int i = 0; i < n; ++i)
    {
        const double x = std::abs ((double) samples[i]);
        follower += (x - follower) * (x > follower ? attackCoeff : releaseCoeff);

        if (--untilUpdate <= 0)
        {
            if (automatic)
            {
                const double db = 20.0 * std::log10 (follower + 1.0e-9);
                target = base * jlimit (0.0, 1.0, (db - threshold) / 30.0);
            }
            const bool moving = std::abs (treadleNow - target) >= 1e-5;
            if (! moving)
                treadleNow = target;
            setWiper (wiperForTreadle (treadleNow));
            untilUpdate = moving ? movingInterval : updateInterval;
        }
        treadleNow += smoothCoeff * (target - treadleNow);

        const double in[] { (double) samples[i] * inputVolts, supply };
        double y = 0.0;
        circuit.process (in, &y);
        newtonIterations += circuit.getLastIterations();
        newtonMax = jmax (newtonMax, circuit.getLastIterations());
        ++newtonSamples;
        samples[i] = (float) ((y - outRest) * outputScale);
    }
    treadleMin = jmin (treadleMin, treadleNow);
    treadleMax = jmax (treadleMax, treadleNow);
    displayTreadle.store ((float) treadleNow, std::memory_order_relaxed);
}

String InductorWah::getDiagnostics() const
{
    return operatingPoint + " | pedale " + String (treadleMin * 10.0, 1) + " … " + String (treadleMax * 10.0, 1) + " | Newton " + String (newtonIterations / jmax ((int64) 1, newtonSamples), 2)
         + " iterazioni medie per campione, massimo " + String (newtonMax);
}
