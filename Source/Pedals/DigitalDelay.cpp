#include "DigitalDelay.h"

using namespace juce;

namespace
{
    // banda del manuale: 40 Hz - 7 kHz (-3 dB). Passa-basso Butterworth del 4° ordine a 7 kHz e passa-alto
    // del 2° a 40 Hz, nell'anello: le ripetizioni si scuriscono un po' a ogni giro, come nei delay digitali
    // con i convertitori nel percorso di retroazione
    constexpr double lowPassHz = 7000.0, highPassHz = 40.0;

    // F.BACK 10: guadagno d'anello 0,98 (ripetizioni quasi infinite, senza auto-oscillazione: scelta)
    constexpr double maxFeedback = 0.98;
    // E.LEVEL 10: ripetizione a +2 dB sull'asciutto (scelta); curva quadratica
    constexpr double maxEchoGain = 1.26;

    const StringArray modeNames { "S", "M", "L", "1/4", "1/8.", "1/8" };

    void setLowPass (auto& f, double fc, double q, double rate)
    {
        const double w = MathConstants<double>::twoPi * fc / rate, al = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + al;
        f.b0 = f.b2 = (1.0 - c) * 0.5 / a0; f.b1 = (1.0 - c) / a0; f.a1 = -2.0 * c / a0; f.a2 = (1.0 - al) / a0;
    }
    void setHighPass (auto& f, double fc, double q, double rate)
    {
        const double w = MathConstants<double>::twoPi * fc / rate, al = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + al;
        f.b0 = f.b2 = (1.0 + c) * 0.5 / a0; f.b1 = -(1.0 + c) / a0; f.a1 = -2.0 * c / a0; f.a2 = (1.0 - al) / a0;
    }
}

DigitalDelay::Info DigitalDelay::getInfo()
{
    Info i;
    i.identifier = "ChainRig Digital Delay";
    i.name = "DD-3";   // nome del pedale di riferimento (scelto dall'utente); identificatore neutro
    i.descriptiveName = "Digital delay with tempo sync (built-in)";
    i.category = "Delay";
    i.menuCategory = "Delay";
    i.uniqueId = 0x44444c31;   // "DDL1"
    i.oversamplingOrder = 0;

    i.look.enclosureTop = Colour (0xfff2f2ee);
    i.look.enclosureBottom = Colour (0xffd8d8d2);
    i.look.ink = Colour (0xff1c1c1c);
    i.look.knob = Colour (0xff141414);
    i.look.pointer = Colour (0xfff2f2ee);
    i.look.led = Colour (0xffff3b2f);
    i.look.subtitle = "DIGITAL DELAY";
    i.look.emblem = Artwork::pixelBounce();
    i.look.wear = 0.15f;
    return i;
}

DigitalDelay::DigitalDelay() : PedalProcessor (getInfo())
{
    level    = addKnob ("level",    "E.Level", 5.0f);
    feedback = addKnob ("feedback", "F.Back",  4.0f);
    time     = addKnob ("time",     "D.Time",  5.0f);
    mode     = addSelector ("mode", "Mode", modeNames, 2);   // nuovi modi solo in fondo: i preset salvano l'indice
    duck     = addKnob ("duck",     "Duck",    0.0f);   // dopo tutti gli altri: l'ordine dei parametri non cambia
}

double DigitalDelay::delaySeconds (int m, double knob, double bpm) noexcept
{
    const double t = jlimit (0.0, 10.0, knob) / 10.0;
    switch (m)
    {
        case 0:  return 0.0125 * std::pow (4.0, t);   // S: 12,5-50 ms
        case 1:  return 0.050 * std::pow (4.0, t);    // M: 50-200 ms
        case 2:  return 0.200 * std::pow (4.0, t);    // L: 200-800 ms
        default: break;
    }
    // modi a tempo: la suddivisione del battito; D.TIME non conta. Sopra 800 ms (BPM lenti) si dimezza
    const double beat = 60.0 / jlimit (30.0, 300.0, bpm);
    double d = beat * (m == 3 ? 1.0 : m == 4 ? 0.75 : 0.5);
    while (d > 0.8) d *= 0.5;
    return d;
}

void DigitalDelay::prepareCircuit (double rate)
{
    sampleRate = rate;
    buffer.assign ((size_t) nextPowerOfTwo ((int) std::ceil (0.85 * rate) + 8), 0.0f);
    mask = (int) buffer.size() - 1;
    write = 0;
    setLowPass (lowPass1, lowPassHz, 0.5412, rate);   // Butterworth 4° ordine = due biquad
    setLowPass (lowPass2, lowPassHz, 1.3066, rate);
    setHighPass (highPass, highPassHz, 0.7071, rate);
    for (auto* f : { &lowPass1, &lowPass2, &highPass })
        f->reset();
    levelSmoothed.reset (rate, 0.05);
    levelSmoothed.setCurrentAndTargetValue (level->get());
    feedbackSmoothed.reset (rate, 0.05);
    feedbackSmoothed.setCurrentAndTargetValue (feedback->get());
    delaySmoothed.reset (rate, 0.12);
    delaySmoothed.setCurrentAndTargetValue (delaySeconds (roundToInt (mode->get()), time->get(), lastBpm) * rate);
    loopState = 0.0;
    fadeLength = jmax (1, roundToInt (tempoFadeSeconds * rate));
    fadeLeft = 0;
    lastMode = -1;
    ducker.prepare (rate);
}

double DigitalDelay::read (double d) const noexcept
{
    const double pos = (double) write - jlimit (2.0, (double) mask - 4.0, d);
    const auto i = (int) std::floor (pos);
    const double t = pos - i;
    const double y0 = buffer[(size_t) ((i - 1) & mask)], y1 = buffer[(size_t) (i & mask)],
                 y2 = buffer[(size_t) ((i + 1) & mask)], y3 = buffer[(size_t) ((i + 2) & mask)];
    const double c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

void DigitalDelay::processCircuit (float* samples, int n)
{
    // tempo dal BPM del preset (TempoPlayHead di ChainRig); senza, 120
    if (auto* head = getPlayHead())
        if (auto pos = head->getPosition())
            if (auto bpm = pos->getBpm())
                lastBpm = *bpm;

    const int m = roundToInt (mode->get());
    lastDelay = delaySeconds (m, time->get(), lastBpm);
    const double target = lastDelay * sampleRate;

    // nei modi a tempo, con MODE fermo, il ritardo cambia solo col BPM: dissolvenza invece della glissata.
    // Un altro cambio durante la dissolvenza aspetta la fine (al blocco dopo parte la successiva)
    if (m >= 3 && m == lastMode)
    {
        if (fadeLeft == 0 && std::abs (target - delaySmoothed.getTargetValue()) > 0.5)
        {
            fadeFromDelay = delaySmoothed.getCurrentValue();
            delaySmoothed.setCurrentAndTargetValue (target);
            fadeLeft = fadeLength;
        }
    }
    else
    {
        delaySmoothed.setTargetValue (target);   // manopola o MODE: si gira come un potenziometro
    }

    lastMode = m;
    levelSmoothed.setTargetValue (level->get());
    feedbackSmoothed.setTargetValue (feedback->get());
    const float duckKnob = duck->get();

    for (int i = 0; i < n; ++i)
    {
        const double x = samples[i];
        double echo = read (delaySmoothed.getNextValue());

        if (fadeLeft > 0)
        {
            const double a = MathConstants<double>::halfPi * (1.0 - (double) --fadeLeft / (double) fadeLength);
            echo = echo * std::sin (a) + read (fadeFromDelay) * std::cos (a);
        }

        // anello: ingresso + ripetizione (F.BACK), poi la banda dei convertitori, poi in memoria
        const double fb = maxFeedback * feedbackSmoothed.getNextValue() / 10.0;
        double w = x + fb * echo;
        w = highPass.process (lowPass2.process (lowPass1.process (w)));
        buffer[(size_t) write] = (float) w;
        write = (write + 1) & mask;

        const double e = levelSmoothed.getNextValue() / 10.0;
        samples[i] = (float) (x + maxEchoGain * e * e * echo * ducker.process (x, duckKnob));
    }
}

String DigitalDelay::getDiagnostics() const
{
    return "ritardo " + String (lastDelay * 1e3, 1) + " ms, BPM " + String (lastBpm, 1);
}
