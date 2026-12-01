#include "AnalogDelay.h"

using namespace juce;

namespace
{
    constexpr double k = 1e3, nF = 1e-9, pF = 1e-12, u = 1e-6;
    constexpr int stages = 4 * 2048;   // 4 x BL3208

    // BBD: livello massimo (morbido) e rumore (S/N circa 76 dB per chip su ~0,78 V efficaci; 4 chip: +6 dB)
    constexpr double bbdLimit = 1.4;
    constexpr double bbdNoiseRms = 2.0 * 0.78 * 1.6e-4;

    constexpr double companderReference = 0.35;   // volt medi raddrizzati a guadagno unitario
    constexpr double regenWeight = 39.0 / 62.0;    // R31 39k (ingresso) contro R32 62k (REGEN)
    constexpr double maxClockSwing = 0.012;         // WIDTH 10: ±1,2% del periodo (scelta: trimmer interno)
    constexpr double outputScale = 0.4;             // scala fisica (1 / 2,5 V)

    // Perdite dei BBD (nessun dato dei BL3208: scelte dichiarate). Il bagnato del circuito ha un picco
    // di +12 dB a 2 kHz (filtri ad alto Q, calcolato dalla netlist) che serve a compensarle: senza, il
    // compander (che misura il livello dopo i filtri) raddoppiava il picco e il REGEN auto-oscillava già
    // a 3. Due parti:
    //  - fissa: taglio a campana a 2 kHz (bbdDipDb, Q 1,3), lascia una presenza di qualche dB;
    //  - inefficienza di trasferimento, che dipende dal clock: |H| = exp(-a (1 - cos(2 pi f / f_clock))),
    //    più scuro a ritardi lunghi; approssimata con 4 poli uguali f0 = f_clock sqrt(4 / (4 pi^2 a)).
    constexpr double bbdDipHz = 2000.0, bbdDipQ = 1.3, bbdDipDb = -9.0;
    constexpr double transferLoss = 0.7;
    const double lossPoleRatio = std::sqrt (4.0 / (4.0 * MathConstants<double>::pi * MathConstants<double>::pi * transferLoss));

    inline double softLimit (double x, double limit) noexcept
    {
        const double t = (x / limit) * (x / limit);
        return x / std::sqrt (std::sqrt (1.0 + t * t));
    }
}

AnalogDelay::Info AnalogDelay::getInfo()
{
    Info i;
    i.identifier = "ChainRig BBD Delay";
    i.name = "Carbon Copy";   // nome del pedale di riferimento (scelto dall'utente); identificatore neutro
    i.descriptiveName = "Bucket-brigade analog delay with compander and modulation (built-in)";
    i.category = "Delay";
    i.menuCategory = "Delay";
    i.uniqueId = 0x42424431;   // "BBD1"
    i.oversamplingOrder = 0;   // il bagnato è limitato a ~3 kHz; l'asciutto è lineare

    i.look.enclosureTop = Colour (0xff2f4f3a);
    i.look.enclosureBottom = Colour (0xff1b3024);
    i.look.ink = Colour (0xfff0eee6);
    i.look.knob = Colour (0xff121212);
    i.look.pointer = Colour (0xfff0eee6);
    i.look.led = Colour (0xff4aa8ff);
    i.look.subtitle = "ANALOG DELAY";
    i.look.emblem = Artwork::diamondEchoes();
    i.look.wear = 0.15f;
    i.look.knobRows = { 3, 2 };
    i.look.knobScale = { 1.0f, 1.0f, 1.0f, 0.75f, 0.75f };   // SPEED e WIDTH: trimmer piccoli
    return i;
}

AnalogDelay::AnalogDelay() : PedalProcessor (getInfo())
{
    regen = addKnob ("regen", "Regen", 5.0f);
    mix   = addKnob ("mix",   "Mix",   5.0f);
    delay = addKnob ("delay", "Delay", 5.0f);
    speed = addKnob ("speed", "Speed", 5.0f);   // trimmer interno nel pedale
    width = addKnob ("width", "Width", 5.0f);   // trimmer interno nel pedale
    modOn = addSwitch ("mod", "Mod", false);

    // U8A: R46 47k, C35 6,8n + R47 10k in parallelo, R45 47k in retroazione
    {
        auto& c = emphasis;
        const int in = c.addNode(), a = c.addNode(), n = c.addNode(), o = c.addNode();
        c.addInput (in);
        c.addResistor (in, n, 47 * k);        // R46
        c.addCapacitor (in, a, 6.8 * nF);     // C35
        c.addResistor (a, n, 10 * k);         // R47
        c.addOpAmp (n, 0, o);                 // U8A
        c.addResistor (n, o, 47 * k);         // R45
        c.addOutput (o);
    }

    // anti-aliasing: R36 10k, C26 6,8n, R28 10k, C25 82n verso l'emettitore di Q7, R27 10k, C20 330p
    {
        auto& c = antiAlias;
        const int in = c.addNode(), n1 = c.addNode(), n2 = c.addNode(), n3 = c.addNode(), q = c.addNode();
        c.addInput (in);
        c.addResistor (in, n1, 10 * k);       // R36
        c.addCapacitor (n1, 0, 6.8 * nF);     // C26
        c.addResistor (n1, n2, 10 * k);       // R28
        c.addCapacitor (n2, q, 82 * nF);      // C25
        c.addResistor (n2, n3, 10 * k);       // R27
        c.addCapacitor (n3, 0, 330 * pF);     // C20
        c.addOpAmp (q, n3, q);                // Q7 inseguitore
        c.addOutput (q);
    }

    // ricostruzione 1: R69 10k, C47 2,2n, R68 10k, C45 33n verso l'emettitore di Q14, R66 10k, C48 1n
    {
        auto& c = recon1;
        const int in = c.addNode(), n1 = c.addNode(), n2 = c.addNode(), n3 = c.addNode(), q = c.addNode();
        c.addInput (in);
        c.addResistor (in, n1, 10 * k);       // R69
        c.addCapacitor (n1, 0, 2.2 * nF);     // C47
        c.addResistor (n1, n2, 10 * k);       // R68
        c.addCapacitor (n2, q, 33 * nF);      // C45
        c.addResistor (n2, n3, 10 * k);       // R66
        c.addCapacitor (n3, 0, 1 * nF);       // C48
        c.addOpAmp (q, n3, q);                // Q14
        c.addOutput (q);
    }

    // ricostruzione 2: R53 10k, C37 39n verso l'emettitore di Q9, R49 10k, C36 330p
    {
        auto& c = recon2;
        const int in = c.addNode(), n1 = c.addNode(), n2 = c.addNode(), q = c.addNode();
        c.addInput (in);
        c.addResistor (in, n1, 10 * k);       // R53
        c.addCapacitor (n1, q, 39 * nF);      // C37
        c.addResistor (n1, n2, 10 * k);       // R49
        c.addCapacitor (n2, 0, 330 * pF);     // C36
        c.addOpAmp (q, n2, q);                // Q9
        c.addOutput (q);
    }

    // U8B: asciutto R48 43k, bagnato R38 43k (dopo MIX), R40 47k || (C31 6,8n + R39 10k); R41 1k, C7 1µ, R52 47k
    {
        auto& c = output;
        const int dry = c.addNode(), wetIn = c.addNode(), m = c.addNode(), x = c.addNode(), o = c.addNode(),
                  r = c.addNode(), out = c.addNode();
        c.addInput (dry);
        c.addInput (wetIn);
        c.addResistor (dry, m, 43 * k);       // R48
        c.addResistor (wetIn, m, 43 * k);     // R38
        c.addOpAmp (m, 0, o);                 // U8B
        c.addResistor (m, o, 47 * k);         // R40
        c.addCapacitor (m, x, 6.8 * nF);      // C31
        c.addResistor (x, o, 10 * k);         // R39
        c.addResistor (o, r, 1 * k);          // R41
        c.addCapacitor (r, out, 1 * u);       // C7
        c.addResistor (out, 0, 47 * k);       // R52
        c.addOutput (out);
    }

    path = SystemStats::getEnvironmentVariable ("CHAINRIG_LAB_PATH", "0").getIntValue();
}

void AnalogDelay::prepareCircuit (double rate)
{
    sampleRate = rate;
    for (auto [s, p] : { std::pair { &regenSmoothed, regen }, std::pair { &mixSmoothed, mix } })
    {
        s->reset (rate, 0.05);
        s->setCurrentAndTargetValue (p->get());
    }
    delaySmoothed.reset (rate, 0.15);   // come girare il potenziometro: il ritardo scorre, le ripetizioni cambiano altezza
    delaySmoothed.setCurrentAndTargetValue (delay->get());

    emphasis.prepare (rate);
    antiAlias.prepare (rate);
    recon1.prepare (rate);
    recon2.prepare (rate);
    output.prepare (rate);
    compressor.prepare (CompanderSection::Mode::compress, rate, 0.22 * u, companderReference);   // C5
    expander.prepare (CompanderSection::Mode::expand, rate, 0.22 * u, companderReference);       // C4
    bbd.prepare (rate, 0.65, stages);
    bbd.reset();
    lfo.prepare (rate);
    lfo.reset();
    wet = 0.0;
    lossPoles.fill (0.0);
    noise.setSeed (1);
    {
        // campana (RBJ) a bbdDipHz
        const double A = std::pow (10.0, bbdDipDb / 40.0), w = MathConstants<double>::twoPi * bbdDipHz / rate;
        const double al = std::sin (w) / (2.0 * bbdDipQ), cw = std::cos (w), a0 = 1.0 + al / A;
        bbdDip.b0 = (1.0 + al * A) / a0; bbdDip.b1 = -2.0 * cw / a0; bbdDip.b2 = (1.0 - al * A) / a0;
        bbdDip.a1 = -2.0 * cw / a0; bbdDip.a2 = (1.0 - al / A) / a0;
        bbdDip.z1 = bbdDip.z2 = 0.0;
    }
}

void AnalogDelay::processCircuit (float* samples, int n)
{
    regenSmoothed.setTargetValue (regen->get());
    mixSmoothed.setTargetValue (mix->get());
    delaySmoothed.setTargetValue (delay->get());
    const bool modulate = modOn->isOn();
    const double lfoHz = speedHz (speed->get());
    const double swing = maxClockSwing * width->get() / 10.0;
    const bool linear = path == 3;

    double e, v, in2[2], y;
    for (int i = 0; i < n; ++i)
    {
        const double x = (double) samples[i] * inputVolts;
        emphasis.process (&x, &e);   // TP7 (invertito, acuti enfatizzati)

        // compressore: ingresso + REGEN (partitore lineare sul bagnato) attraverso 62k
        // (partitore 100k B caricato da R32 62k attraverso C17)
        const double r = regenSmoothed.getNextValue() / 10.0;
        const double rg = r * 62 * k / (62 * k + 100 * k * r * (1.0 - r));
        const double c = e + regenWeight * rg * wet;
        double cv = linear ? c : compressor.process (c);
        antiAlias.process (&cv, &v);

        // clock: periodo proporzionale a DELAY, modulato dall'LFO
        const double tri = lfo.process (lfoHz);
        const double d = delaySeconds (delaySmoothed.getNextValue()) * (1.0 + (modulate ? swing * tri : 0.0));
        minDelay = jmin (minDelay, d);
        maxDelay = jmax (maxDelay, d);

        double b = (double) bbd.process ((float) (linear ? v : softLimit (v, bbdLimit)), d);
        peakBbd = jmax (peakBbd, std::abs (v));
        {
            const double clock = (double) stages / (2.0 * d);
            const double coeff = 1.0 - std::exp (-MathConstants<double>::twoPi * lossPoleRatio * clock / sampleRate);
            for (auto& p : lossPoles)
                b = (p += coeff * (b - p));
            b = bbdDip.process (b);
        }
        if (! linear)
            b += bbdNoiseRms * (noise.nextFloat() * 2.0 - 1.0) * 1.732;
        recon1.process (&b, &v);
        recon2.process (&v, &b);
        wet = linear ? b : expander.process (b);   // TP2

        // MIX: partitore 100k B sul bagnato, il cursore vede 43k (R38) attraverso C19
        const double m = mixSmoothed.getNextValue() / 10.0;
        const double rw = 100 * k * m * (1.0 - m);
        const double mixed = wet * m * (43 * k / (43 * k + rw));

        in2[0] = path == 2 || path == 3 ? 0.0 : e;
        in2[1] = path == 1 ? 0.0 : (path >= 2 ? wet : mixed);
        output.process (in2, &y);
        samples[i] = (float) (y * outputScale);
    }
}

String AnalogDelay::getDiagnostics() const
{
    return "ritardo " + String (minDelay * 1e3, 1) + " … " + String (maxDelay * 1e3, 1) + " ms, picco al BBD "
         + String (peakBbd, 2) + " V";
}
