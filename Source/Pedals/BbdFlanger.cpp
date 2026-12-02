#include "BbdFlanger.h"
#include "Taper.h"

using namespace juce;

namespace
{
    constexpr double k = 1e3, uF = 1e-6, nF = 1e-9, pF = 1e-12;
    constexpr double potMin = 1.0;
    constexpr int updateInterval = 32;

    // 18 V regolati a 15, VB 7,6 V: uscite degli op-amp a circa ±6 V
    constexpr double railVolts = 6.0;
    inline double rail (double x) noexcept
    {
        const double t = (x / railVolts) * (x / railVolts);
        const double t4 = t * t;
        return x / std::sqrt (std::sqrt (std::sqrt (1.0 + t4 * t4)));
    }

    // ramo ritardato: guadagno del BBD con il trimmer LVL. Tarato come dice il clone: REGEN al massimo,
    // appena sotto l'auto-oscillazione (guadagno d'anello 0,95 sul picco, a ~1,3 kHz; con 1 era 0,81)
    constexpr double wetGain = 1.17;

    // MN3007: 1024 stadi. Clock riportato per il 117: 30-50 kHz … circa 1 MHz (scelti 35 kHz e 1 MHz)
    constexpr int bbdStages = 1024;
    constexpr double clockMin = 35.0e3, clockMax = 1.0e6;

    // tensioni di comando (dallo schema): MANUAL 0-15 V -> 1,16 … 11,7 V (100k contro 470k / 470k e il
    // riferimento di 7,75 V); triangolo attorno a 7,75 V, ampiezza = onda quadra (±6 V) x 75k / 100k
    constexpr double vRef = 7.75, triangleAmplitude = 4.5;
    constexpr double controlLow = 1.16, controlHigh = vRef + triangleAmplitude;

    // LFO: integratore 500k C + 4k7 su 15 µF || 15 µF in serie (7,5 µF); comparatore 100k / 75k
    constexpr double lfoCap = 7.5 * uF, lfoRatio = 100.0 / 75.0;

    constexpr double outputScale = 1.0 / BbdFlanger::inputVolts;   // scala fisica
}

BbdFlanger::Info BbdFlanger::getInfo()
{
    Info i;
    i.identifier = "ChainRig BBD Flanger";
    i.name = "M-117 Flanger";   // nome scelto dall'utente; identificatore neutro
    i.descriptiveName = "BBD flanger with Manual, Width, Speed and Regen (built-in)";
    i.category = "Modulation";
    i.menuCategory = "Modulation";
    i.uniqueId = 0x464c4731;   // "FLG1"
    i.oversamplingOrder = 1;

    i.look.enclosureTop = Colour (0xff3d3f44);
    i.look.enclosureBottom = Colour (0xff25272b);
    i.look.ink = Colour (0xffe9e4d8);
    i.look.knob = Colour (0xff141414);
    i.look.pointer = Colour (0xffe9e4d8);
    i.look.led = Colour (0xffff3b2f);
    i.look.subtitle = "ANALOG FLANGER";
    i.look.emblem = Artwork::jetContrail();
    i.look.wear = 0.4f;
    i.look.knobRows = { 2, 2 };
    return i;
}

BbdFlanger::BbdFlanger() : PedalProcessor (getInfo())
{
    manual = addKnob ("manual", "Manual", 5.0f);
    width  = addKnob ("width",  "Width",  5.0f);
    speed  = addKnob ("speed",  "Speed",  3.0f);
    regen  = addKnob ("regen",  "Regen",  5.0f);

    // ingresso, IC1A inseguitore, IC2A enfasi
    {
        auto& c = input;
        const int in = c.addNode(), n1 = c.addNode(), n2 = c.addNode(), f1 = c.addNode(), n3 = c.addNode(),
                  m2 = c.addNode(), n4 = c.addNode(), a = c.addNode();
        c.addInput (in);
        c.addCapacitor (in, n1, 33 * nF);    // C1
        c.addResistor (n1, n2, 1 * k);       // R2
        c.addCapacitor (n2, 0, 51 * pF);     // C2
        c.addResistor (n2, 0, 470 * k);      // R3
        c.addOpAmp (f1, n2, f1);             // IC1A
        c.addCapacitor (f1, n3, 1 * uF);     // C3
        c.addResistor (n3, 0, 10 * k);       // R4
        c.addOpAmp (m2, n3, a);              // IC2A
        c.addResistor (a, m2, 10 * k);       // R5
        c.addResistor (m2, n4, 1 * k);       // R6
        c.addCapacitor (n4, 0, 33 * nF);     // C4
        c.addOutput (a);
    }

    // IC2B: pulito (150k) e REGEN (100 nF, 50kB, 15 nF, 120k); 100k || 100 pF || (27k + 1N914) in retroazione
    {
        auto& c = summer;
        const int a = c.addNode(), w = c.addNode(), rt = c.addNode(), rw = c.addNode(), rx = c.addNode(),
                  s = c.addNode(), b = c.addNode(), dk = c.addNode(), bb = c.addNode(), bin = c.addNode();
        c.addInput (a);
        c.addInput (w);
        c.addCapacitor (w, rt, 100 * nF);               // C17
        regenTop = c.addResistor (rt, rw, 25 * k);      // REGEN, sopra il cursore
        regenBottom = c.addResistor (rw, 0, 25 * k);    // REGEN, sotto
        c.addCapacitor (rw, rx, 15 * nF);               // C18
        c.addResistor (rx, s, 120 * k);                 // R28
        c.addResistor (a, s, 150 * k);                  // R7
        c.addOpAmp (s, 0, b);                           // IC2B
        c.addResistor (b, s, 100 * k);                  // R15
        c.addCapacitor (b, s, 100 * pF);                // C7
        c.addResistor (s, dk, 27 * k);                  // R16
        c.setDiodePair (dk, b, 2.52e-9, 1.752);         // D1, D2
        c.addResistor (b, bb, 1 * k);                   // R17
        c.addCapacitor (bb, 0, 10 * nF);                // C8
        c.addCapacitor (bb, bin, 100 * nF);             // C9
        c.addResistor (bin, 0, 100 * k);                // R18 (polarizzazione del BBD)
        c.addOutput (bin);
    }

    // dopo il BBD: retroazione multipla (IC4B) e Sallen-Key (IC4A)
    {
        auto& c = filters;
        const int l = c.addNode(), n5 = c.addNode(), y = c.addNode(), m4 = c.addNode(), w1 = c.addNode(),
                  z = c.addNode(), p = c.addNode(), w = c.addNode();
        c.addInput (l);
        c.addCapacitor (l, n5, 100 * nF);    // C12
        c.addResistor (n5, y, 30 * k);       // R21
        c.addCapacitor (y, 0, 6.8 * nF);     // C13
        c.addResistor (w1, y, 30 * k);       // R23
        c.addResistor (y, m4, 5.1 * k);      // R22
        c.addCapacitor (m4, w1, 150 * pF);   // C14
        c.addOpAmp (m4, 0, w1);              // IC4B
        c.addResistor (w1, z, 7.5 * k);      // R25
        c.addCapacitor (z, w, 6.8 * nF);     // C15
        c.addResistor (z, p, 2.4 * k);       // R26
        c.addCapacitor (p, 0, 3.3 * nF);     // C16
        c.addOpAmp (w, p, w);                // IC4A
        c.addOutput (w);
    }

    // IC1B: mixer invertente con de-enfasi, poi 1 µF, 10k e 1k
    {
        auto& c = mixer;
        const int a = c.addNode(), w = c.addNode(), mx = c.addNode(), o = c.addNode(), q = c.addNode();
        c.addInput (a);
        c.addInput (w);
        c.addResistor (a, mx, 150 * k);      // R8
        c.addResistor (w, mx, 82 * k);       // R27
        c.addOpAmp (mx, 0, o);               // IC1B
        c.addResistor (o, mx, 100 * k);      // R10
        c.addResistor (o, q, 10 * k);        // R11
        c.addCapacitor (q, mx, 3.3 * nF);    // C5
        c.addOutput (o);
    }
}

void BbdFlanger::applyKnobs (bool force)
{
    if (! force && ! manualSmoothed.isSmoothing() && ! widthSmoothed.isSmoothing()
        && ! speedSmoothed.isSmoothing() && ! regenSmoothed.isSmoothing())
        return;

    // MANUAL 50kB tra VR (15 V) e massa, poi 100k nel partitore 470k / 470k dal riferimento
    manualVolts = 1.157 + 0.7015 * 15.0 * manualSmoothed.getCurrentValue() / 10.0;
    widthFraction = widthSmoothed.getCurrentValue() / 10.0;   // 50kB tra MANUAL e il triangolo

    // SPEED 500k C a reostato: in senso orario la resistenza scende
    const double r = 500 * k * Taper::audio (10.0 - speedSmoothed.getCurrentValue()) + 4.7 * k;
    lfoHz = lfoRatio / (4.0 * r * lfoCap);

    const double g = regenSmoothed.getCurrentValue() / 10.0;   // 50kB, cursore verso C17 = più rigenerazione
    summer.setResistance (regenTop, 50 * k * (1.0 - g) + potMin);
    summer.setResistance (regenBottom, 50 * k * g + potMin);
    summer.update();
}

void BbdFlanger::prepareCircuit (double sampleRate)
{
    rate = sampleRate;
    for (auto [s, p] : { std::pair { &manualSmoothed, manual }, std::pair { &widthSmoothed, width },
                         std::pair { &speedSmoothed, speed }, std::pair { &regenSmoothed, regen } })
    {
        s->reset (rate, 0.05);
        s->setCurrentAndTargetValue (p->get());
    }

    // solo prove: CHAINRIG_LAB_DELAY = ritardo fisso in ms (LFO e MANUAL staccati)
    labDelay = SystemStats::getEnvironmentVariable ("CHAINRIG_LAB_DELAY", "0").getDoubleValue() * 1.0e-3;

    input.prepare (rate);
    summer.prepare (rate);
    filters.prepare (rate);
    mixer.prepare (rate);
    bbd.prepare (rate, 0.03, bbdStages);
    bbd.reset();
    lfo.prepare (rate);
    lfo.reset();
    applyKnobs (true);
    untilUpdate = 0;
    wet = 0.0;
    outHpCoeff = std::exp (-1.0 / ((11 * k) * (1 * uF) * rate));   // C6 su 10k + 1k
    outHpState = 0.0;
    delayMin = 1.0;
    delayMax = 0.0;
}

void BbdFlanger::processCircuit (float* samples, int n)
{
    manualSmoothed.setTargetValue (manual->get());
    widthSmoothed.setTargetValue (width->get());
    speedSmoothed.setTargetValue (speed->get());
    regenSmoothed.setTargetValue (regen->get());

    for (int i = 0; i < n; ++i)
    {
        if (--untilUpdate <= 0)
        {
            applyKnobs (false);
            untilUpdate = updateInterval;
        }
        manualSmoothed.getNextValue();
        widthSmoothed.getNextValue();
        speedSmoothed.getNextValue();
        regenSmoothed.getNextValue();

        // comando del clock: WIDTH dosa tra la tensione di MANUAL e il triangolo; legge esponenziale
        const double triangle = vRef + triangleAmplitude * lfo.process (lfoHz);
        const double control = manualVolts + widthFraction * (triangle - manualVolts);
        const double x = jlimit (0.0, 1.0, (control - controlLow) / (controlHigh - controlLow));
        const double clock = clockMin * std::pow (clockMax / clockMin, x);
        const double delay = labDelay > 0.0 ? labDelay : bbd.delayForClock (clock);
        delayMin = jmin (delayMin, delay);
        delayMax = jmax (delayMax, delay);

        const double xin = (double) samples[i] * inputVolts;
        double a = 0.0, bin = 0.0, o = 0.0;
        input.process (&xin, &a);
        a = rail (a);

        // ramo ritardato (letto prima di scrivere: la retroazione passa dal BBD)
        const double d = wetGain * (double) bbd.peek (delay);
        filters.process (&d, &wet);
        wet = rail (wet);

        const double toSummer[] = { a, wet };
        summer.process (toSummer, &bin);
        bbd.push ((float) rail (bin));

        mixer.process (toSummer, &o);
        o = rail (o);
        outHpState = outHpCoeff * outHpState + (1.0 - outHpCoeff) * o;
        samples[i] = (float) ((o - outHpState) * outputScale);
    }
}

String BbdFlanger::getDiagnostics() const
{
    return "ritardo " + String (delayMin * 1000.0, 2) + " … " + String (delayMax * 1000.0, 2) + " ms, LFO "
         + String (lfoHz, 3) + " Hz";
}
