#include "AutoSwell.h"
#include "Taper.h"

using namespace juce;

namespace
{
    constexpr double R4 = 22e3, R6 = 470e3;

    // 2SK30A (fascia GR, scelta): Idss 3 mA, Vp -1,2 V -> Ron = |Vp| / (2 Idss) = 200 Ω (muto: -41 dB).
    // Il trimmer porta il gate appena oltre la soglia di interdizione (Vgs finale = 1,02 Vp): Rds cresce
    // in modo esponenziale e il volume sale lineare in dB, una dissolvenza regolare. Con 1,3 Vp la
    // resistenza esplodeva solo alla fine: quasi muto e poi aperto di colpo (-3 e -1 dB nello stesso istante)
    constexpr double ron = 200.0, trimmerOvershoot = 1.02;

    // rivelatore: C2 22n su SENS 100k (passa-alto ~72 Hz), op-amp non invertente 1 + R17 / (R16 + 1/sC10)
    constexpr double C2 = 22e-9, P1 = 100e3, R16 = 390.0, R17 = 1e6, C10 = 1e-6;
    constexpr double gbw = 1e6;                // op-amp tipo 741 (prodotto banda-guadagno)
    constexpr double threshold = 0.6;          // ampiezza all'uscita dell'op-amp che accende T5/T6 (V)
    constexpr double opAmpSwing = 3.0;         // uscita dell'op-amp a 9 V intorno a 4,5 V: satura a circa ±3 V
    constexpr double pulseSeconds = 1e-6 * 100e3;   // C13 1 µF x R22 100k: durata degli impulsi
    constexpr double recoverySeconds = 1e6 * 0.47e-6;   // R8 1M x C6 0,47 µF

    // ATTACK (20k lineare): costante di tempo della scarica di C6 (lo swell da muto a -1 dB dura circa
    // 3,9 costanti di tempo). Curva esponenziale: 50 ms a 0, 0,52 s a 5 (come la prima versione, i preset
    // non cambiano), 1,7 s a 7,5, 5,4 s a 10. Prima arrivava solo a 1 s ("attacca troppo veloce", 29/11)
    inline double attackSeconds (double knob) noexcept   { return 0.05 * std::pow (108.0, knob / 10.0) / 3.9; }

    inline double jfetGain (double gate) noexcept
    {
        const double drive = 1.0 - trimmerOvershoot * gate;       // (Vgs - Vp) / (-Vp)
        const double rds = drive > 1e-6 ? ron / drive : 1e12;
        const double shunt = rds * R6 / (rds + R6);
        return shunt / (R4 + shunt);
    }
}

namespace
{
    /** Guadagno per la curva scelta. gate = carica di C6 (1 - e^(-t/tau) mentre suona): il progresso
        lineare nel tempo è -ln(1 - gate) / 3,9 (lo swell dura 3,9 costanti di tempo, come con il JFET),
        così ogni curva dura quanto ATTACK e torna indietro con la stessa scarica quando la nota finisce. */
    double swellGain (double gate, int curve) noexcept
    {
        if (curve <= 0)
            return jfetGain (gate);
        const double open = jfetGain (1.0);   // livello a pedale aperto (R4 / R6: -0,4 dB)
        const double p = juce::jlimit (0.0, 1.0, -std::log (juce::jmax (1e-9, 1.0 - gate)) / 3.9);
        switch (curve)
        {
            case 1:  return open * p;                                                   // lineare in ampiezza
            case 2:  return p <= 0.0 ? 0.0 : open * std::pow (10.0, -3.0 * (1.0 - p)); // lineare in dB, -60 -> 0
            case 3:  return open * p * p * p;                                            // partenza lenta
            default: return open * p * p * (3.0 - 2.0 * p);                              // a S
        }
    }
}

AutoSwell::Info AutoSwell::getInfo()
{
    Info i;
    i.identifier = "ChainRig Auto Swell";
    i.name = "Slow Gear";   // nome vero chiesto dall'utente; identificatore neutro
    i.descriptiveName = "Auto swell (attack delay) with JFET volume control (built-in)";
    i.category = "Dynamics";
    i.menuCategory = "Dynamics";
    i.uniqueId = 0x53574c31;   // "SWL1"
    i.oversamplingOrder = 0;   // percorso audio lineare (volume comandato): niente armoniche da ripiegare

    i.look.enclosureTop = Colour (0xffa796b8);
    i.look.enclosureBottom = Colour (0xff76668a);
    i.look.ink = Colour (0xfff3efe8);
    i.look.knob = Colour (0xff151515);
    i.look.pointer = Colour (0xfff2efe6);
    i.look.subtitle = "ATTACK DELAY";
    i.look.emblem = Artwork::snail();
    i.look.wear = 0.08f;
    return i;
}

AutoSwell::AutoSwell() : PedalProcessor (getInfo())
{
    sens   = addKnob ("sens",   "Sens",   5.0f);
    attack = addKnob ("attack", "Attack", 5.0f);
    // curva dello swell: "Pedal" = legge del JFET (il pedale, predefinita); le altre sono scelte
    // dell'utente, sulla stessa durata: lineare in ampiezza, lineare in dB (da -60), partenza lenta
    // (cubica), a S. Nuove curve solo in fondo: i preset salvano l'indice
    curve = addSelector ("curve", "Curve", { "Pedal", "Linear", "Log", "Slow start", "S-curve" }, 0);
}

void AutoSwell::prepareCircuit (double rate)
{
    sampleRate = rate;
    for (auto [s, p] : { std::pair { &sensSmoothed, sens }, std::pair { &attackSmoothed, attack } })
    {
        s->reset (rate, 0.05);
        s->setCurrentAndTargetValue (p->get());
    }

    const double k = 2.0 * rate;   // bilineare
    {   // passa-alto C2 / P1 (il cursore divide dopo: il carico della resistenza totale è P1)
        const double tau = C2 * P1;
        detectorHighPass.b0 = k * tau / (1.0 + k * tau);
        detectorHighPass.b1 = -detectorHighPass.b0;
        detectorHighPass.a1 = (1.0 - k * tau) / (1.0 + k * tau);
    }
    {   // guadagno 1 + R17 C10 s / (1 + R16 C10 s) = (1 + (R16 + R17) C10 s) / (1 + R16 C10 s)
        const double tz = (R16 + R17) * C10, tp = R16 * C10;
        const double a0 = 1.0 + k * tp;
        gainStage.b0 = (1.0 + k * tz) / a0;
        gainStage.b1 = (1.0 - k * tz) / a0;
        gainStage.a1 = (1.0 - k * tp) / a0;
    }
    {   // banda dell'op-amp a guadagno pieno: polo a GBW / (1 + R17/R16)
        const double fc = gbw / (1.0 + R17 / R16);
        const double w = std::tan (MathConstants<double>::pi * fc / rate);
        bandwidth.b0 = bandwidth.b1 = w / (1.0 + w);
        bandwidth.a1 = (w - 1.0) / (1.0 + w);
    }
    for (auto* f : { &detectorHighPass, &gainStage, &bandwidth })
        f->reset();

    pulse = 0.0;
    pulseRelease = std::exp (-1.0 / (pulseSeconds * rate));
    recoveryCoeff = 1.0 - std::exp (-1.0 / (recoverySeconds * rate));
    gate = 0.0;   // si accende muto, come il pedale: aspetta la prima nota
    wasActive = false;
}

void AutoSwell::processCircuit (float* samples, int n)
{
    sensSmoothed.setTargetValue (sens->get());
    attackSmoothed.setTargetValue (attack->get());
    const int curveIndex = roundToInt (curve->get());

    for (int i = 0; i < n; ++i)
    {
        const double x = (double) samples[i] * inputVolts;

        // rivelatore: SENS (cursore del 100k log) -> op-amp -> ampiezza; i derivatori tengono acceso
        // T5/T6 per ~100 ms dopo l'ultimo superamento della soglia
        const double wiper = Taper::audio (sensSmoothed.getNextValue());
        // l'op-amp satura: senza questo limite l'inviluppo partiva da decine di volt e, smorzate le corde,
        // restava sopra la soglia 0,4-0,6 s più del circuito (serviva una pausa più lunga per ripartire)
        const double linear = bandwidth.process (gainStage.process (wiper * detectorHighPass.process (x)));
        const double amplified = opAmpSwing * std::tanh (linear / opAmpSwing);
        pulse = std::max (std::abs (amplified), pulse * pulseRelease);
        const bool active = pulse > threshold;

        if (active)
        {
            const double coeff = 1.0 - std::exp (-1.0 / (attackSeconds (attackSmoothed.getNextValue()) * sampleRate));
            gate += coeff * (1.0 - gate);
            ++activeSamples;
        }
        else
        {
            attackSmoothed.getNextValue();
            gate -= recoveryCoeff * gate;
        }

        if (active && ! wasActive)
            ++triggers;
        wasActive = active;

        samples[i] = (float) (x * swellGain (gate, curveIndex) / inputVolts);
    }
}

String AutoSwell::getDiagnostics() const
{
    return "inneschi " + String (triggers) + ", campioni con il rivelatore acceso " + String (activeSamples);
}
