#include "VocalDoubler.h"

using namespace juce;

namespace
{
    // Scelte dichiarate (nessun pedale di riferimento): valori tipici di un doppio cantato.
    constexpr double timeMinMs = 8.0, timeMaxMs = 40.0;        // centro del ritardo della copia A
    constexpr double copyBScale = 1.45;                         // la copia B un po' più indietro
    constexpr double driftFraction = 0.3, driftMinMs = 2.0;     // quanto può derivare il ritardo
    constexpr double detuneMaxCents = 25.0;                     // DETUNE 10
    constexpr double segmentMinS = 0.4, segmentMaxS = 1.1;      // un bersaglio d'intonazione ogni 0,4-1,1 s
    constexpr double maxCopyGain = 0.7;                         // DOUBLE 10: ogni copia a -3 dB
    constexpr double minDelayMs = 1.0;
    constexpr int64 seeds[2] = { 0x5a17c0de, 0x2b93f00d };

    inline double centreMs (float knob) noexcept   { return timeMinMs + (timeMaxMs - timeMinMs) * knob / 10.0; }
}

VocalDoubler::Info VocalDoubler::getInfo()
{
    Info i;
    i.identifier = "ChainRig Vocal Doubler";
    i.name = "Vocal Doubler";
    // niente "delay", "chorus" o "modulat": il posto diventerebbe DELAY (coda al cambio preset) o MOD
    i.descriptiveName = "Vocal doubler: two drifting copies like a second take (built-in)";
    i.category = "Voice";
    i.menuCategory = "Voice";
    i.uniqueId = 0x44424c31;   // "DBL1"
    i.oversamplingOrder = 0;
    i.stereoOutput = true;

    i.look.enclosureTop = Colour (0xff6b1f2a);
    i.look.enclosureBottom = Colour (0xff3e0f17);
    i.look.ink = Colour (0xfff3e3c3);
    i.look.knob = Colour (0xff17100f);
    i.look.pointer = Colour (0xfff3e3c3);
    i.look.led = Colour (0xff4fa3ff);
    i.look.subtitle = "DOUBLE TRACKER";
    i.look.emblem = Artwork::twinNotes();
    i.look.wear = 0.2f;
    return i;
}

VocalDoubler::VocalDoubler() : PedalProcessor (getInfo())
{
    level  = addKnob ("double", "Double", 5.0f);   // ogni copia a -9 dB
    detune = addKnob ("detune", "Detune", 4.0f);   // fino a ±10 cent
    time   = addKnob ("time",   "Time",   4.0f);   // copia A intorno a 21 ms, B a 30
    width  = addKnob ("width",  "Width",  0.0f);   // 0 = le due copie su entrambi i canali
}

void VocalDoubler::prepareCircuit (double rate)
{
    sampleRate = rate;
    const double maxMs = timeMaxMs * copyBScale * (1.0 + driftFraction) + 20.0;
    buffer.assign ((size_t) nextPowerOfTwo ((int) std::ceil (maxMs * 1e-3 * rate) + 8), 0.0f);
    mask = (int) buffer.size() - 1;
    write = 0;

    levelSmoothed.reset (rate, 0.05);
    levelSmoothed.setCurrentAndTargetValue (level->get());
    timeSmoothed.reset (rate, 0.3);
    timeSmoothed.setCurrentAndTargetValue (time->get());
    widthSmoothed.reset (rate, 0.05);
    widthSmoothed.setCurrentAndTargetValue (width->get());

    for (int c = 0; c < 2; ++c)
    {
        auto& copy = copies[c];
        copy.random.setSeed (seeds[c]);
        copy.centreScale = c == 0 ? 1.0 : copyBScale;
        copy.offset = 0.0;
        copy.startCents = copy.targetCents = copy.cents = 0.0;
        copy.minCents = copy.maxCents = copy.maxOffset = 0.0;
        nextTarget (copy, 1.0);
    }
}

void VocalDoubler::nextTarget (Copy& copy, double driftLimit)
{
    // bersagli normalizzati (1 = DETUNE pieno): ampiezza 0,4-1, segno casuale; se il ritardo si è
    // allontanato dal centro, il segno lo riporta indietro (intonazione più alta = ritardo che si accorcia)
    copy.startCents = copy.cents;
    const double magnitude = 0.4 + 0.6 * copy.random.nextDouble();
    double sign = copy.random.nextBool() ? 1.0 : -1.0;
    if (copy.offset > 0.5 * driftLimit)  sign = 1.0;
    if (copy.offset < -0.5 * driftLimit) sign = -1.0;
    copy.targetCents = sign * magnitude;
    copy.segmentLength = jmax (1, (int) ((segmentMinS + (segmentMaxS - segmentMinS) * copy.random.nextDouble()) * sampleRate));
    copy.segmentPos = 0;
}

double VocalDoubler::read (double d) const noexcept
{
    const double pos = (double) write - jlimit (2.0, (double) mask - 4.0, d);
    const auto i = (int) std::floor (pos);
    const double t = pos - i;
    const double y0 = buffer[(size_t) ((i - 1) & mask)], y1 = buffer[(size_t) (i & mask)],
                 y2 = buffer[(size_t) ((i + 1) & mask)], y3 = buffer[(size_t) ((i + 2) & mask)];
    const double c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

void VocalDoubler::processCircuit (float* samples, int n)
{
    // non usato: il pedale è stereo (PedalProcessor chiama processCircuitStereo)
    std::vector<float> right ((size_t) n);
    processCircuitStereo (samples, right.data(), n);
}

void VocalDoubler::processCircuitStereo (float* left, float* right, int n)
{
    levelSmoothed.setTargetValue (level->get());
    timeSmoothed.setTargetValue (time->get());
    widthSmoothed.setTargetValue (width->get());
    const double detuneCents = detuneMaxCents * detune->get() / 10.0;

    for (int i = 0; i < n; ++i)
    {
        const double x = left[i];
        buffer[(size_t) write] = (float) x;

        const double centre = centreMs (timeSmoothed.getNextValue()) * 1e-3 * sampleRate;
        double out[2];
        for (int c = 0; c < 2; ++c)
        {
            auto& copy = copies[c];
            const double copyCentre = centre * copy.centreScale;
            const double driftLimit = jmax (driftMinMs * 1e-3 * sampleRate, driftFraction * copyCentre);

            // intonazione: incrocio a coseno verso il bersaglio; il ritardo segue (ratio > 1: si accorcia)
            const double w = 0.5 - 0.5 * std::cos (MathConstants<double>::pi * copy.segmentPos / copy.segmentLength);
            copy.cents = copy.startCents + (copy.targetCents - copy.startCents) * w;
            const double ratio = std::exp2 (copy.cents * detuneCents / 1200.0);
            copy.offset = jlimit (-2.0 * driftLimit, 2.0 * driftLimit, copy.offset - (ratio - 1.0));   // rete di sicurezza: con TIME 4 la deriva arriva a 1,6 volte, con TIME 0 e DETUNE 10 tocca il 2 (ritardo minimo 3,2 ms)

            // bersaglio nuovo a fine tratto, o subito (tratto corto) se il ritardo è oltre il limite e il
            // bersaglio non lo riporta indietro (solo una volta: prima ripartiva a ogni campione e restava fermo)
            const bool needsReturn = (copy.offset > driftLimit && copy.targetCents <= 0.0)
                                     || (copy.offset < -driftLimit && copy.targetCents >= 0.0);
            if (++copy.segmentPos >= copy.segmentLength || needsReturn)
            {
                nextTarget (copy, driftLimit);
                if (needsReturn)
                    copy.segmentLength = jmax (1, (int) (segmentMinS * sampleRate));
            }

            const double delay = jmax (minDelayMs * 1e-3 * sampleRate, copyCentre + copy.offset);
            out[c] = read (delay);

            copy.minCents = jmin (copy.minCents, copy.cents * detuneCents);
            copy.maxCents = jmax (copy.maxCents, copy.cents * detuneCents);
            copy.maxOffset = jmax (copy.maxOffset, std::abs (copy.offset) / sampleRate * 1e3);
        }
        write = (write + 1) & mask;

        // DOUBLE lineare; WIDTH: 0 = entrambe le copie su entrambi i canali, 10 = A solo a sinistra, B solo a destra
        const double g = maxCopyGain * levelSmoothed.getNextValue() / 10.0;
        const double spread = 1.0 - widthSmoothed.getNextValue() / 10.0;
        left[i]  = (float) (x + g * (out[0] + spread * out[1]));
        right[i] = (float) (x + g * (out[1] + spread * out[0]));
    }
}

String VocalDoubler::getDiagnostics() const
{
    String s;
    for (int c = 0; c < 2; ++c)
        s << (c == 0 ? "copia A" : "; copia B") << ": intonazione " << String (copies[c].minCents, 1) << " … "
          << String (copies[c].maxCents, 1) << " cent, deriva del ritardo fino a " << String (copies[c].maxOffset, 1) << " ms";
    return s;
}
