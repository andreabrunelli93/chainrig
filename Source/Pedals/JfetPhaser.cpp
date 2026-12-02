#include "JfetPhaser.h"
#include "Taper.h"

using namespace juce;

namespace
{
    constexpr double k = 1e3, nF = 1e-9, uF = 1e-6;

    // alimentazione 9 V, Vref = zener da 5,1 V attraverso 10k (GGG misura 5,0 V sui source)
    constexpr double vref = 5.0;
    // uscita degli op-amp (741 / TL072 a 9 V singola): limiti scelti
    constexpr double railLow = 1.3, railHigh = 7.6;

    // 2N5952: quattro esemplari accoppiati misurati (forum PedalPCB, "This Week on the Breadboard: Phase 90"):
    // Idss 4,7-4,8 mA, Vp circa -1,75 V
    constexpr double jfetIdss = 4.75e-3, jfetVp = -1.75;

    // trimmer di taratura (250k tra Vref e massa) -> 1M sui gate. Il pedale vero si tara a orecchio
    // ("bias centra l'escursione"); scelta: gate medio 0,25 V sopra Vp (3,5 V), così i notch si spostano
    // di circa due ottave. GGG misura 2,5 V sui gate, ma con JFET dal Vp più basso
    constexpr double trimFraction = 0.629;
    constexpr double rTrim = 1000 * k, rLfo = 3900 * k, cGate = 47 * nF;

    // LFO: trigger di Schmitt (150k verso Vref, 470k dall'uscita), 15 µF caricato da SPEED + 4k7
    constexpr double lfoOutLow = 1.5, lfoOutHigh = 7.5, lfoDivider = 150.0 / 620.0, cLfo = 15 * uF;

    // mixer: emettitore del PNP a Vref; collettore a riposo 3 VEB sotto (NomNom: E 4,24, B 3,71, C 2,6)
    constexpr double mixerRest = vref - 3 * 0.53, mixerTop = vref - 0.15, mixerBottom = 0.05;

    // retroazione della versione block: 22k nell'ingresso invertente del secondo stadio (10k di retroazione)
    constexpr double blockRatio = 10.0 / 22.0;

    constexpr double outputScale = 1.0 / JfetPhaser::inputVolts;   // scala fisica
}

JfetPhaser::Info JfetPhaser::getInfo()
{
    Info i;
    i.identifier = "ChainRig JFET Phaser";
    i.name = "Phase 90";   // nome scelto dall'utente; identificatore neutro
    i.descriptiveName = "Four-stage JFET phaser with Speed and a Block switch (built-in)";
    i.category = "Modulation";
    i.menuCategory = "Modulation";
    i.uniqueId = 0x50485331;   // "PHS1"
    i.oversamplingOrder = 2;   // 4x: a 2x la bilineare spostava il secondo notch (6-10 kHz) del 3% e la sua curva fino a 3,8 dB

    i.look.enclosureTop = Colour (0xfff07a1a);
    i.look.enclosureBottom = Colour (0xffc85a0c);
    i.look.ink = Colour (0xff1b1410);
    i.look.knob = Colour (0xff141414);
    i.look.pointer = Colour (0xfff2ede4);
    i.look.led = Colour (0xffff3b2f);
    i.look.subtitle = "PHASE SHIFTER";
    i.look.emblem = Artwork::spiralGalaxy();
    i.look.wear = 0.4f;
    return i;
}

JfetPhaser::JfetPhaser() : PedalProcessor (getInfo())
{
    speed = addKnob ("speed", "Speed", 3.0f);
    block = addSwitch ("block", "Block", false);   // spento = versione script

}

void JfetPhaser::prepareCircuit (double sampleRate)
{
    rate = sampleRate;
    speedSmoothed.reset (rate, 0.05);
    speedSmoothed.setCurrentAndTargetValue (speed->get());

    // solo prove: CHAINRIG_LAB_GATE = vgs fissa (LFO fermo)
    const auto lab = SystemStats::getEnvironmentVariable ("CHAINRIG_LAB_GATE", {});
    labFreeze = lab.isNotEmpty();
    labGate = lab.getDoubleValue();

    // ingresso: C1 10 nF con R1 10k + R2 470k (33 Hz); uscita: C 47 nF su 150k (23 Hz)
    inHpCoeff = std::exp (-1.0 / ((480 * k) * (10 * nF) * rate));
    outHpCoeff = std::exp (-1.0 / ((150 * k) * (47 * nF) * rate));
    inHpState = outHpState = 0.0;

    lfoCap = vref;
    lfoHigh = true;
    lfoToggles = 0;
    lfoSamples = 0;
    gateMin = 1e9;
    gateMax = -1e9;
    gate = labFreeze ? vref + labGate
                     : (trimFraction * vref / rTrim + lfoCap / rLfo) / (1.0 / rTrim + 1.0 / rLfo);
    lastY4 = vref;

    // stadi a riposo: nessuna tensione sul JFET, condensatori scarichi rispetto a Vref
    gc = 2.0 * 47 * nF * rate;
    for (auto& st : stages)
        st = {};
    lfoCoeff = 0.0;
    untilLfoUpdate = 0;
}

double JfetPhaser::jfetCurrent (double vgs, double v, double& slope) noexcept
{
    // stesso modello di NonlinearCircuit::addNjfet (Shichman-Hodges, simmetrico, senza lambda): corrente
    // dal drain (lato dello stadio) al source (Vref) con v = vds
    constexpr double beta = jfetIdss / (jfetVp * jfetVp);
    const auto f = [] (double vov, double vd, double& f1, double& f2)
    {
        if (vov <= 0.0) { f1 = f2 = 0.0; return 0.0; }
        if (vd < vov)   { f1 = 2.0 * beta * vd; f2 = 2.0 * beta * (vov - vd); return beta * (2.0 * vov * vd - vd * vd); }
        f1 = 2.0 * beta * vov; f2 = 0.0; return beta * vov * vov;
    };
    double f1 = 0.0, f2 = 0.0;
    const double vov = vgs - jfetVp;
    if (v >= 0.0)
    {
        const double i = f (vov, v, f1, f2);
        slope = f2;
        return i;
    }
    const double i = -f (vov - v, -v, f1, f2);   // drain e source scambiati
    slope = f1 + f2;
    return i;
}

double JfetPhaser::runStage (int index, double x, double feedback, bool withFeedback)
{
    // un'incognita: v = tensione sul JFET (v+ - Vref). Trapezio sul condensatore da 47 nF:
    // gc (x - Vref - v) - h = v / 22k + id (v); Newton scalare dal campione prima
    auto& st = stages[(size_t) index];
    const double xr = x - vref, vgs = gate - vref;
    double v = st.v;
    for (int it = 0; it < 12; ++it)
    {
        double slope = 0.0;
        const double id = jfetCurrent (vgs, v, slope);
        const double fv = gc * (xr - v) - st.h - v / (22 * k) - id;
        const double step = fv / (gc + 1.0 / (22 * k) + slope);
        v += step;
        ++newtonIterations;
        if (std::abs (step) < 1e-8)
            break;
    }
    st.v = v;
    st.h = 2.0 * gc * (xr - v) - st.h;

    const double p = vref + v;
    double y = 2.0 * p - x;
    if (withFeedback)
        y += (p - feedback) * blockRatio;   // 22k nell'ingresso invertente (10k di retroazione)
    return jlimit (railLow, railHigh, y);
}

void JfetPhaser::processCircuit (float* samples, int n)
{
    speedSmoothed.setTargetValue (speed->get());
    const bool blockOn = block->get() > 0.5f;
    const double gateCoeff = 1.0 - std::exp (-1.0 / (cGate * (rTrim * rLfo / (rTrim + rLfo)) * rate));

    for (int i = 0; i < n; ++i)
    {
        // LFO: SPEED 500k C a reostato (in senso orario la resistenza scende)
        speedSmoothed.getNextValue();
        if (--untilLfoUpdate <= 0)
        {
            const double r = 500 * k * Taper::audio (10.0 - speedSmoothed.getCurrentValue()) + 4.7 * k;
            lfoCoeff = 1.0 - std::exp (-1.0 / (r * cLfo * rate));
            untilLfoUpdate = 32;
        }
        const double target = lfoHigh ? lfoOutHigh : lfoOutLow;
        lfoCap += (target - lfoCap) * lfoCoeff;
        const double threshold = vref + (target - vref) * lfoDivider;
        if (lfoHigh ? lfoCap >= threshold : lfoCap <= threshold)
        {
            lfoHigh = ! lfoHigh;
            ++lfoToggles;
        }
        gateMin = jmin (gateMin, gate);
        gateMax = jmax (gateMax, gate);
        ++lfoSamples;

        if (! labFreeze)
        {
            const double g = (trimFraction * vref / rTrim + lfoCap / rLfo) / (1.0 / rTrim + 1.0 / rLfo);
            gate += gateCoeff * (g - gate);
        }

        // ingresso e buffer
        const double xin = (double) samples[i] * inputVolts * (470.0 / 480.0);
        inHpState = inHpCoeff * inHpState + (1.0 - inHpCoeff) * xin;
        const double x0 = jlimit (railLow, railHigh, vref + xin - inHpState);

        // quattro passa-tutto: uscita = 2 v+ - ingresso (10k / 10k)
        double x = x0;
        if (! blockOn)
        {
            for (int st = 0; st < 4; ++st)
                x = runStage (st, x, 0.0, false);
        }
        else
        {
            // retroazione dall'ultimo stadio al secondo: il ciclo si chiude nello stesso campione. Gli stadi 2-4
            // si fanno con due ipotesi sull'uscita finale (quella del campione prima e quella che ne risulta);
            // gli stadi sono quasi lineari, quindi uscita e stati per l'ipotesi che chiude il ciclo (secante) si
            // ottengono interpolando le due passate (contro mna_ac stessa risposta della versione a tre passate)
            const double x1 = runStage (0, x0, 0.0, false);
            for (int st = 1; st < 4; ++st)
                saved[(size_t) st] = stages[(size_t) st];
            const auto chain = [&] (double guess)
            {
                double y = runStage (1, x1, guess, true);
                y = runStage (2, y, 0.0, false);
                return runStage (3, y, 0.0, false);
            };
            const double g0 = lastY4, y0 = chain (g0);
            std::array<Stage, 4> first = stages;
            for (int st = 1; st < 4; ++st)
                stages[(size_t) st] = saved[(size_t) st];
            const double g1 = y0, y1 = chain (g1);
            const double f0 = y0 - g0, f1 = y1 - g1;
            const double t = std::abs (f1 - f0) > 1e-12 && std::abs (g1 - g0) > 1e-12 ? -f0 / (f1 - f0) : 1.0;
            for (int st = 1; st < 4; ++st)
            {
                auto& a = first[(size_t) st];
                auto& b = stages[(size_t) st];
                b.h = a.h + t * (b.h - a.h);
                b.v = a.v + t * (b.v - a.v);
            }
            x = y0 + t * (y1 - y0);
        }
        lastY4 = x;
        ++newtonSamples;

        // mixer invertente: pulito + sfasato
        const double collector = jlimit (mixerBottom, mixerTop, mixerRest - ((x0 - vref) + (x - vref)));
        const double out = collector - mixerRest;
        outHpState = outHpCoeff * outHpState + (1.0 - outHpCoeff) * out;
        samples[i] = (float) ((out - outHpState) * outputScale);
    }
}

String JfetPhaser::getDiagnostics() const
{
    return "LFO " + String (lfoToggles * 0.5 * rate / jmax ((int64) 1, lfoSamples), 3) + " Hz, vgs "
         + String (gateMin - vref, 3) + " … " + String (gateMax - vref, 3) + " V, Newton "
         + String (newtonIterations / jmax ((int64) 1, newtonSamples), 2) + " iterazioni per campione (4 stadi)";
}
