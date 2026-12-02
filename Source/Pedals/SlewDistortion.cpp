#include "SlewDistortion.h"
#include "Taper.h"

using namespace juce;

namespace
{
    constexpr double k = 1e3, uF = 1e-6, nF = 1e-9, pF = 1e-12;
    constexpr double potMin = 1.0;
    constexpr int updateInterval = 32;

    // LM308 con 30 pF di compensazione: slew rate 0,3 V/µs (ElectroSmash, dal datasheet). Coppia
    // differenziale senza degenerazione: corrente sul condensatore = I tanh (vd / 2 Vt), quindi il prodotto
    // guadagno-banda segue dallo slew rate: 0,3 V/µs / (2 pi · 2 Vt) = 0,92 MHz (scelta dichiarata)
    constexpr double slewRate = 0.3e6, vLin = 2.0 * 0.02585;
    // uscita a 9 V singola: circa da 1 a 8 V, cioè ±3,5 V attorno a Vref (GGG: Vref 4,5 V sui pin)
    constexpr double railVolts = 3.5;

    // rete in retroazione: 100 pF in parallelo a DISTORTION; verso massa 47 + 2,2 µF e 560 + 4,7 µF
    constexpr double c4 = 100 * pF, r4 = 47.0, c5 = 2.2 * uF, r5 = 560.0, c6 = 4.7 * uF;

    // JFET d'uscita 2N5458 (Idss 2-9 mA, Vp da -1 a -7 V a datasheet): scelti 4 mA e -3 V; 10k sul source
    constexpr double jfetIdss = 4.0e-3, jfetVp = -3.0, rSource = 10 * k;
    constexpr double jfetBeta = jfetIdss / (jfetVp * jfetVp);

    // inseguitore a JFET (saturazione, Shichman-Hodges): Rs beta x^2 + x - (Vg - Vp) = 0, x = Vgs - Vp
    inline double jfetSource (double gate) noexcept
    {
        const double vov = gate - jfetVp;
        if (vov <= 0.0)
            return 0.0;   // interdetto: il source scende a massa
        return vov - 2.0 * vov / (1.0 + std::sqrt (1.0 + 4.0 * rSource * jfetBeta * vov));
    }

    struct Diodes { double is, n, limit; };
    // 1N914 (modello SPICE comune), LED rosso (scelto: 1,8 V a 1 mA), nessun diodo
    constexpr Diodes diodeTypes[] = { { 2.52e-9, 1.752, 1.5 }, { 5.0e-19, 2.0, 4.0 }, { 0.0, 1.752, 10.0 } };

    // uscita: 6 dB sopra la scala fisica (come Tube Screamer e ShredMaster), VOLUME predefinito vicino al bypass
    constexpr double outputScale = 2.0 / SlewDistortion::inputVolts;
}

SlewDistortion::Info SlewDistortion::getInfo()
{
    Info i;
    i.identifier = "ChainRig Slew-Limited Distortion";
    i.name = "RAT2";   // nome scelto dall'utente; identificatore neutro
    i.descriptiveName = "Op-amp distortion with a slow op-amp, hard diode clipping and a tone control (built-in)"; // niente "filter": il posto diventerebbe EQ
    i.category = "Distortion";
    i.menuCategory = "Distortion / Overdrive";
    i.uniqueId = 0x534c4431;   // "SLD1"
    i.oversamplingOrder = 2;

    i.look.enclosureTop = Colour (0xff2a2a2c);
    i.look.enclosureBottom = Colour (0xff151516);
    i.look.ink = Colour (0xfff2f0ea);
    i.look.knob = Colour (0xff0c0c0c);
    i.look.pointer = Colour (0xfff2f0ea);
    i.look.led = Colour (0xffff3b2f);
    i.look.subtitle = "DISTORTION";
    i.look.emblem = Artwork::cheeseWedge();
    i.look.wear = 0.45f;
    return i;
}

SlewDistortion::SlewDistortion() : PedalProcessor (getInfo())
{
    distortion = addKnob ("distortion", "Distortion", 5.0f);
    filter     = addKnob ("filter",     "Filter",     5.0f);
    volume     = addKnob ("volume",     "Volume",     2.2f);   // 2,2 = bypass con DISTORTION e FILTER 5 (sinusoide a -18 dBFS): il RAT è forte
    clip       = addSelector ("clip", "Clip", { "1N914", "LED", "Off" }, 0);

    // ingresso: 22 nF, 1M verso Vref, 1k, 1 nF sul (+) dell'LM308
    {
        auto& c = input;
        const int in = c.addNode(), a = c.addNode(), p = c.addNode();
        c.addInput (in);
        c.addCapacitor (in, a, 22 * nF);   // C1
        c.addResistor (a, 0, 1000 * k);    // R2
        c.addResistor (a, p, 1 * k);       // R3
        c.addCapacitor (p, 0, 1 * nF);     // C2
        c.addOutput (p);
    }

    // dall'uscita dell'op-amp al gate del JFET
    {
        auto& c = clipper;
        const int o = c.addNode(), n1 = c.addNode(), d = c.addNode(), e = c.addNode(), t = c.addNode(), g = c.addNode();
        c.addInput (o);
        c.addCapacitor (o, n1, 4.7 * uF);          // C7
        c.addResistor (n1, d, 1 * k);              // R6
        clipNode = d;                              // D1, D2 verso massa
        c.addResistor (d, e, 1.5 * k);             // R7
        filterR = c.addResistor (e, t, 50 * k);    // FILTER 100k B a reostato
        c.addCapacitor (t, 0, 3.3 * nF);           // C8
        c.addCapacitor (t, g, 22 * nF);            // C9
        c.addResistor (g, 0, 1000 * k);            // R8 (gate verso massa come l'originale)
        c.addOutput (g);
    }
    applyClip (0);
}

void SlewDistortion::applyClip (int index)
{
    index = jlimit (0, 2, index);
    if (index == clipIndex)
        return;
    clipIndex = index;
    const auto& dt = diodeTypes[index];
    clipper.setDiodePair (clipNode, dt.is, dt.n);
    clipper.setDiodeLimit (dt.limit);
}

void SlewDistortion::applyKnobs (bool force)
{
    if (! force && ! distSmoothed.isSmoothing() && ! filterSmoothed.isSmoothing() && ! volumeSmoothed.isSmoothing())
        return;

    // DISTORTION in retroazione: in senso orario più resistenza = più guadagno
    gf = 1.0 / (100 * k * Taper::audio (distSmoothed.getCurrentValue()) + potMin);
    // FILTER: in senso orario più resistenza = più scuro. Lineare (B): ElectroSmash e GGG dicono A, ma 23 catture
    // NAM di un RAT2 vero tornano con frazione = manopola / 10 (vedi scheda del circuito)
    clipper.setResistance (filterR, 100 * k * filterSmoothed.getCurrentValue() / 10.0 + potMin);
    clipper.update();
    // VOLUME lineare anche lui (catture: da 5 a 6 +1,5 dB, come un B; un A darebbe +4,2)
    volumeGain = volumeSmoothed.getCurrentValue() / 10.0 * outputScale;
}

void SlewDistortion::prepareCircuit (double sampleRate)
{
    rate = sampleRate;
    step = 1.0 / rate;
    for (auto [s, p] : { std::pair { &distSmoothed, distortion }, std::pair { &filterSmoothed, filter },
                         std::pair { &volumeSmoothed, volume } })
    {
        s->reset (rate, 0.05);
        s->setCurrentAndTargetValue (p->get());
    }

    input.prepare (rate);
    clipper.prepare (rate);
    g4 = 2.0 * c4 * rate;
    g5 = 2.0 * c5 * rate;
    g6 = 2.0 * c6 * rate;
    vo = voPrev = h4 = h5 = h6 = 0.0;
    outHpCoeff = std::exp (-1.0 / ((100 * k) * (1 * uF) * rate));   // C10 sul VOLUME
    outHpState = jfetSource (0.0);   // a riposo: C10 già carico

    clipIndex = -1;
    applyClip (roundToInt (clip->get()));
    applyKnobs (true);
    untilUpdate = 0;
    newtonIterations = newtonSamples = slewSamples = railSamples = 0.0;
}

double SlewDistortion::runOpAmp (double vp) noexcept
{
    // nodo (-): v- = alpha vo + beta (rete lineare con i compagni del trapezio dei condensatori)
    const double d5 = 1.0 + g5 * r4, d6 = 1.0 + g6 * r5;
    const double sum = gf + g4 + g5 / d5 + g6 / d6;
    const double alpha = (gf + g4) / sum;
    const double beta = (h5 / d5 + h6 / d6 - h4) / sum;

    // integratore dell'op-amp con Eulero implicito: v = vo + T SR tanh ((vp - alpha v - beta) / vLin).
    // F(v) crescente; la radice sta entro T SR dal campione prima e l'uscita non va oltre le alimentazioni
    const double reach = step * slewRate, gain = reach * alpha / vLin;
    double lo = jmax (vo - reach, -railVolts), hi = jmin (vo + reach, railVolts);
    const auto residual = [&] (double x, double& slope)
    {
        const double th = std::tanh ((vp - alpha * x - beta) / vLin);
        slope = 1.0 + gain * (1.0 - th * th);
        return x - vo - reach * th;
    };

    // prima l'estremo verso cui spinge l'ingresso: contro l'alimentazione o in slew pieno la soluzione è lì
    double v, slope = 1.0;
    newtonIterations += 1.0;
    const bool rising = vp - alpha * vo - beta > 0.0;
    const double edge = rising ? hi : lo;
    const double fEdge = residual (edge, slope);
    if (rising ? fEdge <= 0.0 : fEdge >= 0.0)
    {
        v = edge;
        if (std::abs (v) >= railVolts)
            railSamples += 1.0;
        else
            slewSamples += 1.0;
    }
    else
    {
        if (rising) hi = edge; else lo = edge;
        v = jlimit (lo, hi, vo + (vo - voPrev));   // stima: la stessa pendenza del campione prima
        for (int it = 0; it < 30; ++it)
        {
            newtonIterations += 1.0;
            const double f = residual (v, slope);
            if (f > 0.0) hi = v; else lo = v;
            double next = v - f / slope;
            if (next <= lo || next >= hi)
                next = 0.5 * (lo + hi);
            const double change = std::abs (next - v);
            v = next;
            if (change < 1e-8)   // 10 nV
                break;
        }
    }

    // aggiornamento dei condensatori con l'uscita trovata
    const double vn = alpha * v + beta;
    h4 = 2.0 * g4 * (v - vn) - h4;
    const double u5 = (vn + h5 * r4) / d5;
    h5 = 2.0 * g5 * u5 - h5;
    const double u6 = (vn + h6 * r5) / d6;
    h6 = 2.0 * g6 * u6 - h6;
    voPrev = vo;
    vo = v;
    return v;
}

void SlewDistortion::processCircuit (float* samples, int n)
{
    distSmoothed.setTargetValue (distortion->get());
    filterSmoothed.setTargetValue (filter->get());
    volumeSmoothed.setTargetValue (volume->get());
    applyClip (roundToInt (clip->get()));

    for (int i = 0; i < n; ++i)
    {
        if (--untilUpdate <= 0)
        {
            applyKnobs (false);
            untilUpdate = updateInterval;
        }
        distSmoothed.getNextValue();
        filterSmoothed.getNextValue();
        volumeSmoothed.getNextValue();

        const double x = (double) samples[i] * inputVolts;
        double vp = 0.0, gate = 0.0;
        input.process (&x, &vp);
        const double o = runOpAmp (vp);
        clipper.process (&o, &gate);
        newtonSamples += 1.0;

        const double source = jfetSource (gate);

        // C10 e VOLUME
        outHpState = outHpCoeff * outHpState + (1.0 - outHpCoeff) * source;
        samples[i] = (float) ((source - outHpState) * volumeGain);
    }
}

String SlewDistortion::getDiagnostics() const
{
    const double ns = jmax (1.0, newtonSamples);
    return "Newton " + String (newtonIterations / ns, 2) + " iterazioni, slew " + String (100.0 * slewSamples / ns, 1)
         + "% dei campioni, alimentazioni " + String (100.0 * railSamples / ns, 1) + "%";
}
