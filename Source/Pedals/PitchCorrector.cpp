#include "PitchCorrector.h"

using namespace juce;

namespace
{
    // Scelte dichiarate (nessun riferimento pubblicato da copiare)
    constexpr double analysisTargetRate = 24000.0;          // copia sottocampionata per YIN
    constexpr double detectorLowPassHz = 1500.0;            // le fondamentali della voce stanno sotto
    constexpr double windowS = 0.020, hopS = 0.005;
    constexpr double minHz = 70.0, maxHz = 1100.0;
    constexpr double yinThreshold = 0.15;
    constexpr double gateDb = -50.0;                        // sotto: non intonato (pause, respiri)
    constexpr double speedSlowS = 0.4, speedFastS = 0.002;  // SPEED 0 … 10 (3 = 81 ms)
    // altezza media su un periodo di vibrato (5,5 Hz): la correzione guarda il centro della nota, non il
    // vibrato. Con una media più corta (lisciatura fino a 50 ms) la correzione inseguiva il vibrato in ritardo
    // e lo amplificava: ±40 cent uscivano ±47 (SPEED 3) e ±56 (SPEED 6). Un salto oltre 0,7 semitoni è una
    // nota nuova: la media riparte da lì (altrimenti trascinava l'inizio della nota verso quella prima)
    constexpr double averageS = 0.18, newNoteJump = 0.7;
    constexpr double releaseS = 0.06;                       // senza nota la correzione torna a 0
    constexpr double forgetS = 0.15;                        // dopo una pausa la nota si sceglie da capo
    constexpr double hysteresis = 0.3;                      // semitoni: il vibrato non fa saltare la nota
    constexpr double minDelayS = 0.0015;
    constexpr double unvoicedMaxDelayS = 0.015;             // in pausa si salta solo per non accumulare latenza

    const StringArray keyNames { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    constexpr int scaleMasks[3] = { 0xfff,                                                       // cromatica
                                    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11),   // maggiore
                                    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10) }; // minore naturale

    inline double speedSeconds (float knob) noexcept   { return speedSlowS * std::pow (speedFastS / speedSlowS, knob / 10.0); }
    inline double coeff (double tau, double rate) noexcept { return 1.0 - std::exp (-1.0 / (tau * rate)); }

    void setLowPass (auto& f, double fc, double q, double rate)
    {
        const double w = MathConstants<double>::twoPi * fc / rate, al = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + al;
        f.b0 = f.b2 = (1.0 - c) * 0.5 / a0; f.b1 = (1.0 - c) / a0; f.a1 = -2.0 * c / a0; f.a2 = (1.0 - al) / a0;
    }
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
    decimation = jmax (1, roundToInt (rate / analysisTargetRate));
    analysisRate = rate / decimation;
    for (auto& f : antiAlias)
        f.reset();
    setLowPass (antiAlias[0], detectorLowPassHz, 0.5412, rate);   // Butterworth 4° ordine
    setLowPass (antiAlias[1], detectorLowPassHz, 1.3066, rate);
    decimationPhase = 0;

    windowLength = roundToInt (windowS * analysisRate);
    minTau = jmax (2, (int) (analysisRate / maxHz));
    maxTau = (int) std::ceil (analysisRate / minHz);
    hop = jmax (1, roundToInt (hopS * analysisRate));
    const int span = windowLength + maxTau + 2;
    history.assign ((size_t) nextPowerOfTwo (span + hop + 4), 0.0f);
    historyMask = (int) history.size() - 1;
    historyWrite = 0;
    window.assign ((size_t) span, 0.0f);
    diff.assign ((size_t) maxTau + 2, 0.0f);
    untilAnalysis = hop;

    recentCount = 0;
    voiced = false;
    unvoicedHops = 0;
    periodSamples = 0.0;
    smoothedMidi = 0.0;
    averageRing.assign ((size_t) jmax (1, roundToInt (averageS / (hop / analysisRate))), 0.0);
    averagePos = 0;
    averageSum = 0.0;
    averageCount = (int) averageRing.size();
    targetMidi = -1.0;
    desired = correction = 0.0;

    minDelay = minDelayS * rate;
    line.assign ((size_t) nextPowerOfTwo ((int) std::ceil ((minDelayS + 0.04) * rate) + 16), 0.0f);
    lineMask = (int) line.size() - 1;
    lineWrite = 0;
    delay = minDelay + 0.0025 * rate;
    fadePos = -1;

    latencyMin = 1e9; latencyMax = 0.0; latencySum = 0.0; maxCorrection = 0.0;
    latencyCount = analyses = voicedAnalyses = splices = 0;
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

void PitchCorrector::analyse()
{
    ++analyses;

    // ultima finestra, dalla più vecchia alla più recente
    const int span = (int) window.size();
    double energy = 0.0;
    for (int i = 0; i < span; ++i)
    {
        const float v = history[(size_t) ((historyWrite - span + i) & historyMask)];
        window[(size_t) i] = v;
        energy += (double) v * v;
    }

    double hz = 0.0;
    if (10.0 * std::log10 (energy / span + 1e-30) > gateDb)
    {
        // YIN: differenza, differenza normalizzata cumulativa, primo minimo sotto la soglia
        const float* x = window.data();
        // otto somme parziali: il compilatore può vettorizzare senza cambiare l'ordine delle somme
        // (con una somma sola la riduzione resta seriale: 2,5% del blocco, ora vedi la nota locale)
        const int blocks = windowLength / 8;
        for (int tau = 1; tau <= maxTau; ++tau)
        {
            const float* y = x + tau;
            float acc[8] {};
            for (int b = 0; b < blocks; ++b)
                for (int k = 0; k < 8; ++k)
                {
                    const float delta = x[8 * b + k] - y[8 * b + k];
                    acc[k] += delta * delta;
                }
            float sum = ((acc[0] + acc[1]) + (acc[2] + acc[3])) + ((acc[4] + acc[5]) + (acc[6] + acc[7]));
            for (int j = 8 * blocks; j < windowLength; ++j)
            {
                const float delta = x[j] - y[j];
                sum += delta * delta;
            }
            diff[(size_t) tau] = sum;
        }
        diff[0] = 1.0f;
        float running = 0.0f;
        for (int tau = 1; tau <= maxTau; ++tau)
        {
            running += diff[(size_t) tau];
            diff[(size_t) tau] = running > 0.0f ? diff[(size_t) tau] * (float) tau / running : 1.0f;
        }

        int best = -1;
        for (int tau = minTau; tau <= maxTau; ++tau)
            if (diff[(size_t) tau] < yinThreshold)
            {
                while (tau + 1 <= maxTau && diff[(size_t) tau + 1] < diff[(size_t) tau])
                    ++tau;
                best = tau;
                break;
            }

        if (best > 0 && best < maxTau)
        {
            const double a = diff[(size_t) best - 1], b = diff[(size_t) best], c = diff[(size_t) best + 1];
            const double denom = a - 2.0 * b + c;
            const double refined = best + (std::abs (denom) > 1e-12 ? 0.5 * (a - c) / denom : 0.0);
            hz = analysisRate / refined;
        }
    }

    const double hopSeconds = hop / analysisRate;
    if (hz <= 0.0)
    {
        voiced = false;
        desired = 0.0;
        if (++unvoicedHops * hopSeconds > forgetS)
        {
            targetMidi = -1.0;
            recentCount = 0;
        }
        return;
    }

    ++voicedAnalyses;
    unvoicedHops = 0;

    // mediana delle ultime tre (contro gli errori d'ottava isolati)
    recent[2] = recent[1]; recent[1] = recent[0]; recent[0] = hz;
    recentCount = jmin (3, recentCount + 1);
    double used = hz;
    if (recentCount == 3)
        used = jmax (jmin (recent[0], recent[1]), jmin (jmax (recent[0], recent[1]), recent[2]));

    const double midi = 69.0 + 12.0 * std::log2 (used / 440.0);
    periodSamples = sampleRate / used;

    const int length = (int) averageRing.size();
    if (! voiced || std::abs (midi - averageSum / averageCount) > newNoteJump)
    {
        std::fill (averageRing.begin(), averageRing.end(), midi);
        averageSum = midi * length;
        averageCount = length;
    }
    else
    {
        averageSum += midi - averageRing[(size_t) averagePos];
        averageRing[(size_t) averagePos] = midi;
    }
    averagePos = (averagePos + 1) % length;
    smoothedMidi = averageSum / averageCount;
    voiced = true;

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

        // rilevatore: copia filtrata e sottocampionata; un'analisi ogni `hop` campioni sottocampionati
        const double filtered = antiAlias[1].process (antiAlias[0].process (x));
        if (++decimationPhase >= decimation)
        {
            decimationPhase = 0;
            history[(size_t) historyWrite] = (float) filtered;
            historyWrite = (historyWrite + 1) & historyMask;
            if (--untilAnalysis <= 0)
            {
                analyse();
                untilAnalysis = hop;
            }
        }

        correction += (voiced ? speedCoeff : releaseCoeff) * (desired - correction);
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
            const double period = periodSamples > 0.0 ? periodSamples : 0.005 * sampleRate;
            double jump = 0.0;
            if (delay < minDelay)
                jump = period;
            else if (delay > minDelay + 1.15 * period && (voiced || delay > unvoicedMaxDelayS * sampleRate))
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
           + String (maxCorrection * 100.0, 1) + " cent, analisi intonate " + String (voicedAnalyses) + "/" + String (analyses)
           + ", salti " + String (splices);
}
