#include "TransistorFuzz.h"
#include "Taper.h"

using namespace juce;

namespace
{
    constexpr double k = 1e3, nF = 1e-9, pF = 1e-12;
    constexpr double potMin = 1.0;
    constexpr int updateInterval = 32;

    // NPN: Is ricavata dalle tensioni misurate da madbean (VBE 0,598 V a 0,42 mA), beta 420 dalle
    // correnti di Q1 (vedi la scheda); beta inverso 4 (scelta: conta solo in saturazione)
    constexpr double bjtIs = 3.7e-14, betaF = 420.0, betaR = 4.0;
    // 1N914 (modello SPICE comune)
    constexpr double diodeIs = 2.52e-9, diodeN = 1.752;

    // ingresso di Q4 visto dal tono (blocco C): rpi + (beta + 1) Re verso circa VBE
    constexpr double q4InputOhms = 26.0 * k + (betaF + 1.0) * 2.7 * k;

    // uscita: 6 dB sopra la scala fisica, come gli altri pedali; il livello vicino al bypass lo dà
    // il VOLUME predefinito (il fuzz comprime: l'uscita cambia poco con l'ingresso)
    constexpr double outputScale = 0.8;
}

TransistorFuzz::Info TransistorFuzz::getInfo()
{
    Info i;
    i.identifier = "ChainRig Four-Transistor Fuzz";
    i.name = "Big Muff Pi";   // nome scelto dall'utente; identificatore neutro
    i.descriptiveName = "Four-transistor sustaining fuzz with mid-scoop tone (built-in)";
    i.category = "Distortion";
    i.menuCategory = "Fuzz";
    i.uniqueId = 0x54465a31;   // "TFZ1"
    i.oversamplingOrder = 1;   // 2x. Corde pizzicate a -12 dBFS (Mi 82, Sol 196, Mi 330 Hz; SUSTAIN 5 e 10): residuo non
                               // armonico -82…-96 dB già a 2x, tranne il Mi basso a SUSTAIN 10: aliasing circa -53 dB
                               // a 2x, -61 a 4x (oltre resta un fondo di -60 dB uguale a 4x, 8x, 16x e nel modello
                               // intero: non aliasing, origine non verificata). 4x costava circa 4 punti di CPU in più.

    i.look.enclosureTop = Colour (0xffeeebe4);
    i.look.enclosureBottom = Colour (0xffd6d1c7);
    i.look.ink = Colour (0xff5b2a86);
    i.look.knob = Colour (0xff141414);
    i.look.pointer = Colour (0xfff0ece2);
    i.look.led = Colour (0xffff3b2f);
    i.look.subtitle = "SUSTAINING FUZZ";
    i.look.emblem = Artwork::fuzzyEarmuffs();
    i.look.wear = 0.45f;
    return i;
}

TransistorFuzz::TransistorFuzz() : PedalProcessor (getInfo())
{
    volume  = addKnob ("volume",  "Volume",  6.0f);   // 6: corda pizzicata a -12 dBFS +3,4 dB sul bypass, sinusoide a -18 da -1 a -5 dB
    tone    = addKnob ("tone",    "Tone",    5.0f);
    sustain = addKnob ("sustain", "Sustain", 6.0f);

    // Q1 e la sua rete: tra base (b) e collettore (c), emettitore (e), alimentazione (vcc)
    const auto addQ1Stage = [] (auto& c, int b, int cl, int e, int vcc)
    {
        c.addResistor (b, 0, 100 * k);              // R3 base-massa
        c.addResistor (b, cl, 470 * k);             // R4 retroazione
        c.addCapacitor (b, cl, 470 * pF);           // C2
        c.addResistor (cl, vcc, 12 * k);            // R6 collettore
        c.addResistor (e, 0, 100);                  // R5 emettitore
        c.addNpn (b, cl, e, bjtIs, betaF, betaR);
    };
    // stadio di saturazione (Q2 o Q3): base, collettore, emettitore, nodo tra C e diodi
    const auto addClipStage = [] (auto& c, int b, int cl, int e, int kd, int vcc)
    {
        c.addResistor (b, 0, 100 * k);              // R9 / R14
        c.addResistor (b, cl, 470 * k);             // R10 / R15
        c.addCapacitor (b, cl, 470 * pF);           // C5 / C8
        c.addCapacitor (cl, kd, 100 * nF);          // C6 / C9 in serie ai diodi
        c.addDiodePair (kd, b, diodeIs, diodeN);    // D1-D2 / D3-D4
        c.addResistor (cl, vcc, 12 * k);            // R12 / R17
        c.addResistor (e, 0, 100);                  // R11 / R16
        c.addNpn (b, cl, e, bjtIs, betaF, betaR);
    };
    // dal collettore di Q1 alla base di Q2: C3, SUSTAIN (100k) su R7, C4, R8
    const auto addSustain = [] (auto& c, int from, int to, Pot& pot)
    {
        const int st = c.addNode(), sw = c.addNode(), sb = c.addNode(), d = c.addNode();
        c.addCapacitor (from, st, 100 * nF);        // C3
        pot.top = c.addResistor (st, sw, 50 * k);   // SUSTAIN: alto -> cursore
        pot.bottom = c.addResistor (sw, sb, 50 * k);
        c.addResistor (sb, 0, 560);                 // R7
        c.addCapacitor (sw, d, 100 * nF);           // C4
        c.addResistor (d, to, 8.2 * k);             // R8
    };
    // collettore di Q2 -> C7 -> R13 -> base di Q3
    const auto addCoupling = [] (auto& c, int from, int to)
    {
        const int f = c.addNode();
        c.addCapacitor (from, f, 100 * nF);         // C7
        c.addResistor (f, to, 8.2 * k);             // R13
    };
    // collettore di Q3 -> C10 -> tono; restituisce il cursore
    const auto addTone = [] (auto& c, int from, Pot& pot)
    {
        const int t = c.addNode(), lp = c.addNode(), hp = c.addNode(), tw = c.addNode();
        c.addCapacitor (from, t, 100 * nF);         // C10
        c.addResistor (t, lp, 33 * k);              // R18 passa-basso
        c.addCapacitor (lp, 0, 10 * nF);            // C14
        c.addCapacitor (t, hp, 3.9 * nF);           // C13 passa-alto
        c.addResistor (hp, 0, 33 * k);              // R19
        pot.top = c.addResistor (lp, tw, 50 * k);   // TONE: passa-basso -> cursore
        pot.bottom = c.addResistor (tw, hp, 50 * k);
        return tw;
    };
    // Q4 dalla base: R22, R23, Rc, Re, C16, VOLUME; restituisce l'uscita
    const auto addQ4Stage = [] (auto& c, int b, int vcc, Pot& pot)
    {
        const int cl = c.addNode(), e = c.addNode(), v = c.addNode(), out = c.addNode();
        c.addResistor (b, vcc, 470 * k);            // R22
        c.addResistor (b, 0, 100 * k);              // R23
        c.addResistor (cl, vcc, 12 * k);            // R24
        c.addResistor (e, 0, 2.7 * k);              // R25
        c.addNpn (b, cl, e, bjtIs, betaF, betaR);
        c.addCapacitor (cl, v, 100 * nF);           // C16
        pot.top = c.addResistor (v, out, 50 * k);   // VOLUME
        pot.bottom = c.addResistor (out, 0, 50 * k);
        return out;
    };
    // ingresso: R1, R2, C1
    const auto addInput = [] (auto& c, int in, int b)
    {
        const int a = c.addNode();
        c.addResistor (in, 0, 1000 * k);            // R1
        c.addResistor (in, a, 33 * k);              // R2
        c.addCapacitor (a, b, 100 * nF);            // C1
    };

    // A: ingresso, Q1, sustain fino alla base di Q2 (sorgente: tensione di b2 del campione prima)
    {
        auto& c = stageA;
        const int in = c.addNode(), vcc = c.addNode(), b2 = c.addNode(), b = c.addNode(), cl = c.addNode(), e = c.addNode();
        c.addInput (in);
        c.addInput (vcc);
        c.addInput (b2);
        addInput (c, in, b);
        addQ1Stage (c, b, cl, e, vcc);
        addSustain (c, cl, b2, sustainA);
        c.addOutput (cl);
    }

    // B: dal collettore di Q1, sustain, Q2, fino alla base di Q3 (campione prima)
    {
        auto& c = stageB;
        const int c1 = c.addNode(), vcc = c.addNode(), b3 = c.addNode(), b = c.addNode(), cl = c.addNode(), e = c.addNode(),
                  kd = c.addNode();
        c.addInput (c1);
        c.addInput (vcc);
        c.addInput (b3);
        addSustain (c, c1, b, sustainB);
        addClipStage (c, b, cl, e, kd, vcc);
        addCoupling (c, cl, b3);
        c.addOutput (cl);
        c.addOutput (b);
        nodeB2 = b;
    }

    // C: dal collettore di Q2, Q3, tono, C15 e l'ingresso di Q4 come carico lineare
    {
        auto& c = stageC;
        const int c2 = c.addNode(), vcc = c.addNode(), vq = c.addNode(), b = c.addNode(), cl = c.addNode(), e = c.addNode(),
                  kd = c.addNode(), b4 = c.addNode();
        c.addInput (c2);
        c.addInput (vcc);
        c.addInput (vq);
        addCoupling (c, c2, b);
        addClipStage (c, b, cl, e, kd, vcc);
        const int tw = addTone (c, cl, toneC);
        c.addCapacitor (tw, b4, 100 * nF);          // C15
        c.addResistor (b4, vcc, 470 * k);           // R22
        c.addResistor (b4, 0, 100 * k);             // R23
        c.addResistor (b4, vq, q4InputOhms);        // Q4 linearizzato
        c.addOutput (tw);
        c.addOutput (b);
        nodeB3 = b;
    }

    // D: dal cursore del tono, C15, Q4, volume
    {
        auto& c = stageD;
        const int tw = c.addNode(), vcc = c.addNode(), b = c.addNode();
        c.addInput (tw);
        c.addInput (vcc);
        c.addCapacitor (tw, b, 100 * nF);           // C15
        c.addOutput (addQ4Stage (c, b, vcc, volumeD));
    }

    // riferimento: tutto insieme
    {
        auto& c = full;
        const int in = c.addNode(), vcc = c.addNode();
        c.addInput (in);
        c.addInput (vcc);
        int b[4], cl[4], e[4];
        for (int q = 0; q < 4; ++q) { b[q] = c.addNode(); cl[q] = c.addNode(); e[q] = c.addNode(); }
        const int k2 = c.addNode(), k3 = c.addNode();
        addInput (c, in, b[0]);
        addQ1Stage (c, b[0], cl[0], e[0], vcc);
        addSustain (c, cl[0], b[1], sustainFull);
        addClipStage (c, b[1], cl[1], e[1], k2, vcc);
        addCoupling (c, cl[1], b[2]);
        addClipStage (c, b[2], cl[2], e[2], k3, vcc);
        const int tw = addTone (c, cl[2], toneFull);
        c.addCapacitor (tw, b[3], 100 * nF);        // C15
        c.addResistor (b[3], vcc, 470 * k);         // R22
        c.addResistor (b[3], 0, 100 * k);           // R23
        c.addResistor (cl[3], vcc, 12 * k);         // R24
        c.addResistor (e[3], 0, 2.7 * k);           // R25
        c.addNpn (b[3], cl[3], e[3], bjtIs, betaF, betaR);
        const int v = c.addNode(), out = c.addNode();
        c.addCapacitor (cl[3], v, 100 * nF);        // C16
        volumeFull.top = c.addResistor (v, out, 50 * k);
        volumeFull.bottom = c.addResistor (out, 0, 50 * k);
        c.addOutput (out);
        for (int q = 0; q < 4; ++q) { nodeFullB[q] = b[q]; nodeFullC[q] = cl[q]; nodeFullE[q] = e[q]; }
    }
}

void TransistorFuzz::setSustain (double fraction)
{
    // fraction: resistenza tra cursore e il lato basso (log: 10% a metà corsa)
    const double top = 100 * k * (1.0 - fraction) + potMin, bottom = 100 * k * fraction + potMin;
    stageA.setResistance (sustainA.top, top);
    stageA.setResistance (sustainA.bottom, bottom);
    stageB.setResistance (sustainB.top, top);
    stageB.setResistance (sustainB.bottom, bottom);
    if (useFull)
    {
        full.setResistance (sustainFull.top, top);
        full.setResistance (sustainFull.bottom, bottom);
    }
}

void TransistorFuzz::applyKnobs (bool force)
{
    if (! force && ! volumeSmoothed.isSmoothing() && ! toneSmoothed.isSmoothing() && ! sustainSmoothed.isSmoothing())
        return;

    setSustain (Taper::audio (sustainSmoothed.getCurrentValue()));

    // TONE lineare: 10 = cursore sul passa-alto (acuti), come il pedale originale
    const double t = toneSmoothed.getCurrentValue() / 10.0;
    stageC.setResistance (toneC.top, 100 * k * t + potMin);
    stageC.setResistance (toneC.bottom, 100 * k * (1.0 - t) + potMin);
    full.setResistance (toneFull.top, 100 * k * t + potMin);
    full.setResistance (toneFull.bottom, 100 * k * (1.0 - t) + potMin);

    const double vl = Taper::audio (volumeSmoothed.getCurrentValue());
    stageD.setResistance (volumeD.top, 100 * k * (1.0 - vl) + potMin);
    stageD.setResistance (volumeD.bottom, 100 * k * vl + potMin);
    full.setResistance (volumeFull.top, 100 * k * (1.0 - vl) + potMin);
    full.setResistance (volumeFull.bottom, 100 * k * vl + potMin);

    if (useFull)
        full.update();
    else
    {
        stageA.update();
        stageB.update();
        stageC.update();
        stageD.update();
    }
}

void TransistorFuzz::prepareCircuit (double rate)
{
    // solo prove: CHAINRIG_LAB_PATH=1 usa il modello intero, CHAINRIG_LAB_VCC cambia l'alimentazione
    // (9,42 V = le tensioni misurate da madbean)
    useFull = SystemStats::getEnvironmentVariable ("CHAINRIG_LAB_PATH", "0").getIntValue() == 1;
    supply = SystemStats::getEnvironmentVariable ("CHAINRIG_LAB_VCC", "9").getDoubleValue();

    for (auto [s, p] : { std::pair { &volumeSmoothed, volume }, std::pair { &toneSmoothed, tone }, std::pair { &sustainSmoothed, sustain } })
    {
        s->reset (rate, 0.05);
        s->setCurrentAndTargetValue (p->get());
    }

    bool ok = true;
    String s;
    s << "DC " << String (supply, 2) << " V";

    if (useFull)
    {
        full.prepare (rate);
        full.setTolerance (1e-7);   // riferimento: stretto
        applyKnobs (true);
        const double inFull[] { 0.0, supply };
        ok = full.setOperatingPoint (inFull);
        for (int q = 0; q < 4; ++q)
            s << " Q" << (q + 1) << " C " << String (full.getOperatingVoltage (nodeFullC[q]), 2)
              << " B " << String (full.getOperatingVoltage (nodeFullB[q]), 3)
              << " E " << String (full.getOperatingVoltage (nodeFullE[q]), 3) << ";";
    }
    else
    {
        stageA.prepare (rate);
        stageB.prepare (rate);
        stageC.prepare (rate);
        stageD.prepare (rate);
        // residuo 10 µV: contro 1 µV la differenza d'uscita è a -83 dB (corda pizzicata), con il 10% di
        // iterazioni in meno
        stageA.setTolerance (1e-5);
        stageB.setTolerance (1e-5);
        stageC.setTolerance (1e-5);
        stageD.setTolerance (1e-5);
        applyKnobs (true);

        // punto di lavoro: prima con le basi stimate, poi di nuovo con quelle vere dei blocchi dopo
        vb2Last = vb3Last = 0.64;
        for (int pass = 0; pass < 2; ++pass)
        {
            const double inA[] { 0.0, supply, vb2Last };
            ok = stageA.setOperatingPoint (inA) && ok;
            const double inB[] { stageA.getOperatingVoltage (5), supply, vb3Last };
            ok = stageB.setOperatingPoint (inB) && ok;
            vb2Last = stageB.getOperatingVoltage (nodeB2);
            const double inC[] { stageB.getOperatingVoltage (5), supply, vbeQ4 };
            ok = stageC.setOperatingPoint (inC) && ok;
            vb3Last = stageC.getOperatingVoltage (nodeB3);
        }
        const double inD[] { 0.0, supply };
        ok = stageD.setOperatingPoint (inD) && ok;

        // nodi: A, B, C base 4, collettore 5, emettitore 6; D base 3, collettore 4, emettitore 5
        const auto q = [&s] (int n, double c, double b, double e)
        {
            s << " Q" << n << " C " << String (c, 2) << " B " << String (b, 3) << " E " << String (e, 3) << ";";
        };
        q (1, stageA.getOperatingVoltage (5), stageA.getOperatingVoltage (4), stageA.getOperatingVoltage (6));
        q (2, stageB.getOperatingVoltage (5), stageB.getOperatingVoltage (4), stageB.getOperatingVoltage (6));
        q (3, stageC.getOperatingVoltage (5), stageC.getOperatingVoltage (4), stageC.getOperatingVoltage (6));
        q (4, stageD.getOperatingVoltage (4), stageD.getOperatingVoltage (3), stageD.getOperatingVoltage (5));
    }

    if (! ok)
        s << " (NON CONVERGE)";
    operatingPoint = s;
    untilUpdate = 0;
}

void TransistorFuzz::processCircuit (float* samples, int n)
{
    volumeSmoothed.setTargetValue (volume->get());
    toneSmoothed.setTargetValue (tone->get());
    sustainSmoothed.setTargetValue (sustain->get());

    for (int i = 0; i < n; ++i)
    {
        if (--untilUpdate <= 0)
        {
            applyKnobs (false);
            untilUpdate = updateInterval;
        }
        for (auto* s : { &volumeSmoothed, &toneSmoothed, &sustainSmoothed })
            s->getNextValue();

        const double x = (double) samples[i] * inputVolts;
        double y = 0.0;

        if (useFull)
        {
            const double in[] { x, supply };
            full.process (in, &y);
            newtonIterations += full.getLastIterations();
            newtonMax = jmax (newtonMax, full.getLastIterations());
        }
        else
        {
            double c1 = 0.0, outB[2], outC[2];
            const double inA[] { x, supply, vb2Last };
            stageA.process (inA, &c1);
            const double inB[] { c1, supply, vb3Last };
            stageB.process (inB, outB);
            const double inC[] { outB[0], supply, vbeQ4 };
            stageC.process (inC, outC);
            const double inD[] { outC[0], supply };
            stageD.process (inD, &y);
            vb2Last = outB[1];
            vb3Last = outC[1];
            const int it = stageA.getLastIterations() + stageB.getLastIterations() + stageC.getLastIterations()
                         + stageD.getLastIterations();
            newtonIterations += it;
            newtonMax = jmax (newtonMax, it);
        }
        ++newtonSamples;
        samples[i] = (float) (y * outputScale);
    }
}

String TransistorFuzz::getDiagnostics() const
{
    return operatingPoint + " | Newton " + String (newtonIterations / jmax ((int64) 1, newtonSamples), 2)
         + " iterazioni medie per campione (" + String (useFull ? "intero" : "somma dei 4 blocchi")
         + "), massimo " + String (newtonMax);
}
