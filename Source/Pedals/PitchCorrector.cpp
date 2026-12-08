#include "PitchCorrector.h"

using namespace juce;

namespace
{
    // Scelte dichiarate (nessun riferimento pubblicato da copiare)
    constexpr double speedSlowS = 0.4, speedFastS = 0.002;  // SPEED 0 … 10 (3 = 81 ms)
    constexpr double releaseS = 0.06;                       // senza nota la correzione torna a 0
    constexpr double hysteresis = 0.3;                      // semitoni: il vibrato non fa saltare la nota
    constexpr double minDelayS = 0.0015;
    constexpr double unvoicedMaxDelayS = 0.015;             // in pausa si salta solo per non accumulare latenza

    const StringArray keyNames { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    constexpr int scaleMasks[3] = { 0xfff,                                                       // cromatica
                                    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11),   // maggiore
                                    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10) }; // minore naturale

    inline double speedSeconds (float knob) noexcept   { return speedSlowS * std::pow (speedFastS / speedSlowS, knob / 10.0); }
    inline double coeff (double tau, double rate) noexcept { return 1.0 - std::exp (-1.0 / (tau * rate)); }
}

PitchCorrector::Info PitchCorrector::getInfo()
{
    Info i;
    i.identifier = "ChainRig Pitch Corrector";
    i.name = "Vocal Tune";
    i.descriptiveName = "Live pitch correction for the voice, natural to robotic (built-in)";
    i.category = "Voice";
    i.menuCategory = "Voice";
    i.uniqueId = 0x50544331;   // "PTC1"
    i.oversamplingOrder = 0;

    i.look.enclosureTop = Colour (0xffe9e4d8);
    i.look.enclosureBottom = Colour (0xffcfc8b8);
    i.look.ink = Colour (0xff1f3a5f);
    i.look.knob = Colour (0xff1a1c20);
    i.look.pointer = Colour (0xffe9e4d8);
    i.look.led = Colour (0xff4fa3ff);
    i.look.subtitle = "PITCH CORRECTION";
    i.look.emblem = Artwork::tunedWave();
    i.look.wear = 0.1f;
    return i;
}

PitchCorrector::PitchCorrector() : PedalProcessor (getInfo())
{
    speed  = addKnob ("speed",  "Speed",  3.0f);    // 81 ms: naturale, il vibrato passa
    amount = addKnob ("amount", "Amount", 10.0f);
    key    = addSelector ("key", "Key", keyNames, 0);
    scale  = addSelector ("scale", "Scale", { "Chromatic", "Major", "Minor" }, 0);   // nuove scale solo in fondo
}

void PitchCorrector::prepareCircuit (double rate)
{
    sampleRate = rate;
    pitch.prepare (rate);
    targetMidi = -1.0;
    desired = correction = 0.0;

    minDelay = minDelayS * rate;
    line.assign ((size_t) nextPowerOfTwo ((int) std::ceil ((minDelayS + 0.04) * rate) + 16), 0.0f);
    lineMask = (int) line.size() - 1;
    lineWrite = 0;
    delay = minDelay + 0.0025 * rate;
    fadePos = -1;

    latencyMin = 1e9; latencyMax = 0.0; latencySum = 0.0; maxCorrection = 0.0;
    latencyCount = splices = 0;
}

double PitchCorrector::nearestAllowed (double midi) const
{
    const int mask = scaleMasks[jlimit (0, 2, roundToInt (scale->get()))];
    const int root = jlimit (0, 11, roundToInt (key->get()));
    double best = std::round (midi), bestDistance = 1e9;
    for (int n = (int) std::floor (midi) - 2; n <= (int) std::ceil (midi) + 2; ++n)
        if ((mask >> (((n - root) % 12 + 12) % 12)) & 1)
            if (const double dist = std::abs (midi - n); dist < bestDistance)
            {
                best = n;
                bestDistance = dist;
            }
    return best;
}

void PitchCorrector::updateTarget()
{
    if (! pitch.isVoiced())
    {
        desired = 0.0;
        if (pitch.isLongPause())
            targetMidi = -1.0;
        return;
    }

    const double smoothedMidi = pitch.getSmoothedMidi();

    // nota bersaglio con isteresi; da capo se la nota attuale non è nella scala o è lontana (nota nuova)
    const double candidate = nearestAllowed (smoothedMidi);
    if (targetMidi < 0.0 || std::abs (smoothedMidi - targetMidi) > 1.5 || std::abs (nearestAllowed (targetMidi) - targetMidi) > 0.5
        || (std::abs (candidate - targetMidi) > 0.5 && std::abs (smoothedMidi - candidate) < std::abs (smoothedMidi - targetMidi) - hysteresis))
        targetMidi = candidate;

    desired = jlimit (-1.0, 1.0, amount->get() / 10.0 * (targetMidi - smoothedMidi));
}

double PitchCorrector::readTap (double d) const noexcept
{
    const double pos = (double) lineWrite - jlimit (2.0, (double) lineMask - 4.0, d);
    const auto i = (int) std::floor (pos);
    const double t = pos - i;
    const double y0 = line[(size_t) ((i - 1) & lineMask)], y1 = line[(size_t) (i & lineMask)],
                 y2 = line[(size_t) ((i + 1) & lineMask)], y3 = line[(size_t) ((i + 2) & lineMask)];
    const double c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

double PitchCorrector::refineJump (double from, double jump) const noexcept
{
    // il periodo viene dalla copia sottocampionata e da ~20 ms fa: si cerca attorno al salto il punto in
    // cui quello che leggerà il tap nuovo somiglia di più a quello che legge il vecchio (correlazione
    // normalizzata a posizioni intere, poi parabola per la frazione di campione). Prima il confronto era
    // a posizioni intere ma il salto restava frazionario: residuo -42 dB a 220 Hz
    constexpr int maxRange = 16;
    const int range = jlimit (2, maxRange, roundToInt (sampleRate / 12000.0));
    const int fromInt = roundToInt (from), centre = roundToInt (from + jump);
    const int length = jmax (8, jmin (roundToInt (0.001 * sampleRate), jmin (fromInt, centre) - range - 4));
    const int oldStart = lineWrite - fromInt;

    double scores[2 * maxRange + 1] {};
    int best = 0;
    for (int offset = -range; offset <= range; ++offset)
    {
        const int newStart = lineWrite - centre - offset;
        double xy = 0.0, xx = 1e-20, yy = 1e-20;
        for (int k = 0; k < length; ++k)
        {
            const double a = line[(size_t) ((oldStart + k) & lineMask)], b = line[(size_t) ((newStart + k) & lineMask)];
            xy += a * b; xx += a * a; yy += b * b;
        }
        scores[offset + range] = xy / std::sqrt (xx * yy);
        if (scores[offset + range] > scores[best + range] || offset == -range)
            best = offset;
    }

    double fraction = 0.0;
    if (best > -range && best < range)
    {
        const double l = scores[best + range - 1], c = scores[best + range], r = scores[best + range + 1];
        const double denom = l - 2.0 * c + r;
        if (std::abs (denom) > 1e-12)
            fraction = jlimit (-0.5, 0.5, 0.5 * (l - r) / denom);
    }
    return (double) (centre + best - fromInt) + fraction;
}

void PitchCorrector::processCircuit (float* samples, int n)
{
    const double speedCoeff = coeff (speedSeconds (speed->get()), sampleRate);
    const double releaseCoeff = coeff (releaseS, sampleRate);

    for (int i = 0; i < n; ++i)
    {
        const double x = samples[i];

        // rilevatore: un'analisi ogni 5 ms (VoicePitch)
        if (pitch.push (x))
            updateTarget();

        correction += (pitch.isVoiced() ? speedCoeff : releaseCoeff) * (desired - correction);
        const double ratio = std::exp2 (correction / 12.0);

        line[(size_t) lineWrite] = (float) x;

        // tap che scorre; durante un salto due tap incrociati a coseno
        delay += 1.0 - ratio;
        double out;
        if (fadePos >= 0)
        {
            newDelay += 1.0 - ratio;
            const double w = 0.5 - 0.5 * std::cos (MathConstants<double>::pi * fadePos / fadeLength);
            out = (1.0 - w) * readTap (delay) + w * readTap (newDelay);
            if (++fadePos >= fadeLength)
            {
                delay = newDelay;
                fadePos = -1;
            }
        }
        else
        {
            out = readTap (delay);

            // salto di un periodo quando il tap esce da [minimo, minimo + periodo]
            const double period = pitch.getPeriodSamples() > 0.0 ? pitch.getPeriodSamples() : 0.005 * sampleRate;
            double jump = 0.0;
            if (delay < minDelay)
                jump = period;
            else if (delay > minDelay + 1.15 * period && (pitch.isVoiced() || delay > unvoicedMaxDelayS * sampleRate))
                jump = -period;

            if (std::abs (jump) > 0.0)
            {
                newDelay = delay + refineJump (delay, jump);
                fadeLength = jlimit (roundToInt (0.001 * sampleRate), roundToInt (0.006 * sampleRate), roundToInt (0.5 * period));
                fadePos = 0;
                ++splices;
            }
        }
        samples[i] = (float) out;
        lineWrite = (lineWrite + 1) & lineMask;

        const double latencyMs = delay / sampleRate * 1e3;
        latencyMin = jmin (latencyMin, latencyMs);
        latencyMax = jmax (latencyMax, latencyMs);
        latencySum += latencyMs;
        ++latencyCount;
        maxCorrection = jmax (maxCorrection, std::abs (correction));
    }
}

String PitchCorrector::getDiagnostics() const
{
    return "latenza " + String (latencyMin, 2) + " … " + String (latencyMax, 2) + " ms (media "
           + String (latencyCount > 0 ? latencySum / (double) latencyCount : 0.0, 2) + "), correzione massima "
           + String (maxCorrection * 100.0, 1) + " cent, analisi intonate " + String (pitch.getVoicedAnalyses()) + "/" + String (pitch.getAnalyses())
           + ", salti " + String (splices);
}
