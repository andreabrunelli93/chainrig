#include "GraphicEqualizer.h"

using namespace juce;

namespace
{
    constexpr double k = 1e3, uF = 1e-6, nF = 1e-9;
    constexpr double potMin = 1.0, slider = 10 * k;   // cursori 10k lineari
    constexpr int updateInterval = 64;   // a 2x: 0,67 ms. Con il cursore in movimento ricalcolare le matrici costa (7% del blocco ogni 32)
    constexpr double railVolts = 3.2;   // 4558 a 9 V, Vref 4,5 V (come il Tube Screamer)

    inline double rail (double x) noexcept
    {
        const double t = (x / railVolts) * (x / railVolts);
        const double t4 = t * t;
        return x / std::sqrt (std::sqrt (std::sqrt (1.0 + t4 * t4)));
    }

    // giratori: C in serie, C piccolo, resistenza verso Vref (l'altra è 330 Ω): L = R · 330 · C piccolo
    struct Band { const char* id; const char* name; double cSeries, cSmall, r; };
    constexpr Band gyrators[] = {
        { "b100",  "100",  1.5 * uF,  56 * nF,  100 * k },   //  95,6 Hz
        { "b200",  "200",  0.68 * uF, 33 * nF,  82 * k },    //  204 Hz
        { "b400",  "400",  0.33 * uF, 15 * nF,  100 * k },   //  394 Hz
        { "b800",  "800",  0.15 * uF, 8.2 * nF, 100 * k },   //  790 Hz
        { "b1k6",  "1.6k", 0.1 * uF,  3.9 * nF, 82 * k },    // 1550 Hz
        { "b3k2",  "3.2k", 39 * nF,   2.2 * nF, 82 * k },    // 3303 Hz
    };

    // posizione del cursore (0 = verso l'ingresso del sommatore = taglio) dalla scala incisa
    inline double position (float db) noexcept   { return jlimit (0.0, 1.0, ((double) db + 15.0) / 30.0); }

    constexpr double outputScale = 1.0 / GraphicEqualizer::inputVolts;   // scala fisica: piatto = bypass
}

GraphicEqualizer::Info GraphicEqualizer::getInfo()
{
    Info i;
    i.identifier = "ChainRig Graphic Equalizer";
    i.name = "GE-7";   // nome scelto dall'utente; identificatore neutro
    i.descriptiveName = "Seven-band graphic EQ with gyrator bands and a level slider (built-in)";
    i.category = "EQ";
    i.menuCategory = "EQ";
    i.uniqueId = 0x47455131;   // "GEQ1"
    i.oversamplingOrder = 1;   // 2x: a 1x la bilineare spostava le bande alte (fino a 1,5 dB a 14 kHz)

    i.look.enclosureTop = Colour (0xfff2f1ec);
    i.look.enclosureBottom = Colour (0xffcfcdc6);
    i.look.ink = Colour (0xff1c1c1e);
    i.look.knob = Colour (0xff2a2a2c);
    i.look.pointer = Colour (0xfff2f1ec);
    i.look.led = Colour (0xffff3b2f);
    i.look.subtitle = "GRAPHIC EQUALIZER";
    i.look.emblem = Artwork::tulipRow();
    i.look.wear = 0.25f;
    return i;
}

GraphicEqualizer::GraphicEqualizer() : PedalProcessor (getInfo())
{
    for (int b = 0; b < 6; ++b)
        bands[(size_t) b] = addFader (gyrators[b].id, gyrators[b].name, -15.0f, 15.0f, 0.0f, "dB");
    bands[6] = addFader ("b6k4", "6.4k", -15.0f, 15.0f, 0.0f, "dB");
    level = addFader ("level", "Level", -15.0f, 15.0f, 0.0f, "dB");

    // ingresso (U9): 47 nF e 470k verso Vref, non invertente con 4k7 / (470 + 15 nF)
    {
        auto& c = input;
        const int in = c.addNode(), p = c.addNode(), m = c.addNode(), z = c.addNode(), o = c.addNode();
        c.addInput (in);
        c.addCapacitor (in, p, 47 * nF);     // C22
        c.addResistor (p, 0, 470 * k);       // R49
        c.addOpAmp (m, p, o);
        c.addResistor (o, m, 4.7 * k);       // R47
        c.addResistor (m, z, 470);           // R48
        c.addCapacitor (z, 0, 15 * nF);      // C24
        c.addOutput (o);
    }

    // LEVEL (U1): 10k in serie, cursore tra (+) e (-), 10k di retroazione, cursore a massa con 2k2 + 10 µF
    {
        auto& c = levelStage;
        const int in = c.addNode(), p = c.addNode(), m = c.addNode(), w = c.addNode(), r = c.addNode(), o = c.addNode();
        c.addInput (in);
        c.addResistor (in, p, 10 * k);                          // R53
        c.addOpAmp (m, p, o);
        c.addResistor (o, m, 10 * k);                           // R54
        levelToFeedback = c.addResistor (m, w, 5 * k);          // cursore, lato (-)
        levelToInput = c.addResistor (w, p, 5 * k);             // cursore, lato (+)
        c.addResistor (w, r, 2.2 * k);                          // R3
        c.addCapacitor (r, 0, 10 * uF);                         // C2
        c.addOutput (o);
    }

    // sommatore (U2) e bande
    {
        auto& c = eq;
        const int in = c.addNode(), ei = c.addNode(), ef = c.addNode(), eo = c.addNode();
        c.addInput (in);
        c.addResistor (in, ei, 3.3 * k);     // R4
        c.addResistor (eo, ef, 3.3 * k);     // R5
        c.addOpAmp (ef, ei, eo);
        for (int b = 0; b < 6; ++b)
        {
            const auto& g = gyrators[b];
            const int w = c.addNode(), x = c.addNode(), p = c.addNode(), q = c.addNode();
            bandToFeedback[(size_t) b] = c.addResistor (ef, w, slider * 0.5);
            bandToInput[(size_t) b] = c.addResistor (w, ei, slider * 0.5);
            c.addCapacitor (w, x, g.cSeries);
            c.addCapacitor (x, p, g.cSmall);
            c.addResistor (p, 0, g.r);
            c.addOpAmp (q, p, q);            // inseguitore del giratore
            c.addResistor (q, x, 330);
        }
        const int w = c.addNode(), x = c.addNode();
        bandToFeedback[6] = c.addResistor (ef, w, slider * 0.5);
        bandToInput[6] = c.addResistor (w, ei, slider * 0.5);
        c.addCapacitor (w, x, 47 * nF);      // C21
        c.addResistor (x, 0, 820);           // R44
        c.addOutput (eo);
    }

    // uscita: 1 µF e 1M, de-enfasi 4k7 / (15 nF + 470), 47 nF e 1M sulla base, inseguitore, 1k, 1 µF, 100k
    {
        auto& c = output;
        const int in = c.addNode(), a = c.addNode(), d = c.addNode(), z = c.addNode(), b = c.addNode(),
                  e = c.addNode(), f = c.addNode(), o = c.addNode();
        c.addInput (in);
        c.addCapacitor (in, a, 1 * uF);      // C3
        c.addResistor (a, 0, 1000 * k);      // R6
        c.addResistor (a, d, 4.7 * k);       // R63
        c.addCapacitor (d, z, 15 * nF);      // C31
        c.addResistor (z, 0, 470);           // R62
        c.addCapacitor (d, b, 47 * nF);      // C30
        c.addResistor (b, 0, 1000 * k);      // R61
        c.addOpAmp (e, b, e);                // Q4
        c.addResistor (e, f, 1 * k);         // R59
        c.addCapacitor (f, o, 1 * uF);       // C29
        c.addResistor (o, 0, 100 * k);       // R58
        c.addOutput (o);
    }
}

void GraphicEqualizer::applySliders (bool force)
{
    bool moving = force;
    for (auto& s : smoothed)
        moving = moving || s.isSmoothing();
    if (! moving)
        return;

    labJitter = labMoving ? 1.0e-3 - labJitter : 0.0;   // nelle prove: valori sempre diversi, matrici sempre ricalcolate
    for (int b = 0; b < numBands; ++b)
    {
        const double s = position (smoothed[(size_t) b].getCurrentValue());
        eq.setResistance (bandToFeedback[(size_t) b], slider * (1.0 - s) + potMin + labJitter);
        eq.setResistance (bandToInput[(size_t) b], slider * s + potMin);
    }
    const double s = position (smoothed[numBands].getCurrentValue());
    levelStage.setResistance (levelToFeedback, slider * (1.0 - s) + potMin);
    levelStage.setResistance (levelToInput, slider * s + potMin);
    eq.update();
    levelStage.update();
}

void GraphicEqualizer::prepareCircuit (double rate)
{
    for (int i = 0; i <= numBands; ++i)
    {
        auto* p = i < numBands ? bands[(size_t) i] : level;
        smoothed[(size_t) i].reset (rate, 0.05);
        smoothed[(size_t) i].setCurrentAndTargetValue (p->get());
    }
    input.prepare (rate);
    levelStage.prepare (rate);
    eq.prepare (rate);
    output.prepare (rate);
    applySliders (true);
    untilUpdate = 0;

    // solo prove: CHAINRIG_LAB_MOVING = matrici ricalcolate sempre, come con un cursore in movimento
    labMoving = SystemStats::getEnvironmentVariable ("CHAINRIG_LAB_MOVING", {}).isNotEmpty();
}

void GraphicEqualizer::processCircuit (float* samples, int n)
{
    for (int i = 0; i <= numBands; ++i)
        smoothed[(size_t) i].setTargetValue ((i < numBands ? bands[(size_t) i] : level)->get());

    double v, w;
    for (int i = 0; i < n; ++i)
    {
        if (--untilUpdate <= 0)
        {
            applySliders (labMoving);
            untilUpdate = updateInterval;
        }
        for (auto& s : smoothed)
            s.getNextValue();

        const double x = (double) samples[i] * inputVolts;
        input.process (&x, &v);
        w = rail (v);
        levelStage.process (&w, &v);
        w = rail (v);
        eq.process (&w, &v);
        w = rail (v);
        output.process (&w, &v);
        samples[i] = (float) (v * outputScale);
    }
}
