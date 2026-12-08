#pragma once

#include <juce_core/juce_core.h>
#include <cmath>
#include <vector>

//==============================================================================
/** Rilevatore dell'altezza di una voce (prima dentro Vocal Tune, ora comune con il Vocal Harmonizer).

    YIN su una copia sottocampionata a ~24 kHz (passa-basso Butterworth 4° a 1,5 kHz), finestra 20 ms,
    un'analisi ogni 5 ms, tutto preallocato; mediana delle ultime tre frequenze contro gli errori
    d'ottava; sotto -50 dBFS o con YIN incerto il segnale è "non intonato" (consonanti, respiri).
    Altezza media sugli ultimi 180 ms (un periodo di vibrato), ripartita se salta oltre 0,7 semitoni.

    Solo header: i plugin AU/VST3 compilano il .cpp di un pedale solo. Vocal Tune deve restare
    identico bit per bit: l'ordine delle operazioni è quello di prima. */
class VoicePitch
{
public:
    // Scelte dichiarate (nessun riferimento pubblicato da copiare)
    static constexpr double analysisTargetRate = 24000.0;    // copia sottocampionata per YIN
    static constexpr double detectorLowPassHz = 1500.0;      // le fondamentali della voce stanno sotto
    static constexpr double windowS = 0.020, hopS = 0.005;
    static constexpr double defaultMinHz = 70.0, maxHz = 1100.0;
    static constexpr double yinThreshold = 0.15;
    static constexpr double gateDb = -50.0;                  // sotto: non intonato (pause, respiri)
    // altezza media su un periodo di vibrato (5,5 Hz); un salto oltre 0,7 semitoni è una nota nuova
    static constexpr double averageS = 0.18, newNoteJump = 0.7;
    static constexpr double forgetS = 0.15;                  // dopo una pausa la nota si sceglie da capo

    void prepare (double rate, double minHz = defaultMinHz)
    {
        sampleRate = rate;
        decimation = juce::jmax (1, juce::roundToInt (rate / analysisTargetRate));
        analysisRate = rate / decimation;
        for (auto& f : antiAlias)
            f.reset();
        setLowPass (antiAlias[0], detectorLowPassHz, 0.5412, rate);   // Butterworth 4° ordine
        setLowPass (antiAlias[1], detectorLowPassHz, 1.3066, rate);
        decimationPhase = 0;

        windowLength = juce::roundToInt (windowS * analysisRate);
        minTau = juce::jmax (2, (int) (analysisRate / maxHz));
        maxTau = (int) std::ceil (analysisRate / minHz);
        hop = juce::jmax (1, juce::roundToInt (hopS * analysisRate));
        const int span = windowLength + maxTau + 2;
        history.assign ((size_t) juce::nextPowerOfTwo (span + hop + 4), 0.0f);
        historyMask = (int) history.size() - 1;
        historyWrite = 0;
        window.assign ((size_t) span, 0.0f);
        diff.assign ((size_t) maxTau + 2, 0.0f);
        untilAnalysis = hop;

        recentCount = 0;
        voiced = false;
        unvoicedHops = 0;
        periodSamples = 0.0;
        midi = 0.0;
        smoothedMidi = 0.0;
        averageRing.assign ((size_t) juce::jmax (1, juce::roundToInt (averageS / (hop / analysisRate))), 0.0);
        averagePos = 0;
        averageSum = 0.0;
        averageCount = (int) averageRing.size();
        analyses = voicedAnalyses = 0;
    }

    /** Un campione a piena frequenza. Vero se è appena finita un'analisi (i risultati sono cambiati). */
    bool push (double x) noexcept
    {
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
                return true;
            }
        }
        return false;
    }

    bool isVoiced() const noexcept               { return voiced; }
    /** Pausa più lunga di forgetS: la nota si sceglie da capo. */
    bool isLongPause() const noexcept            { return ! voiced && unvoicedHops * (hop / analysisRate) > forgetS; }
    double getMidi() const noexcept              { return midi; }           // ultima altezza (mediana di 3)
    double getSmoothedMidi() const noexcept      { return smoothedMidi; }   // media sugli ultimi 180 ms
    double getPeriodSamples() const noexcept     { return periodSamples; }  // a piena frequenza, 0 = mai
    juce::int64 getAnalyses() const noexcept     { return analyses; }
    juce::int64 getVoicedAnalyses() const noexcept { return voicedAnalyses; }

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double process (double x) noexcept { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
        void reset() noexcept { z1 = z2 = 0; }
    };

    static void setLowPass (Biquad& f, double fc, double q, double rate)
    {
        const double w = juce::MathConstants<double>::twoPi * fc / rate, al = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + al;
        f.b0 = f.b2 = (1.0 - c) * 0.5 / a0; f.b1 = (1.0 - c) / a0; f.a1 = -2.0 * c / a0; f.a2 = (1.0 - al) / a0;
    }

    void analyse() noexcept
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
            // (con una somma sola la riduzione resta seriale: 2,5% del blocco)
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
            if (++unvoicedHops * hopSeconds > forgetS)
                recentCount = 0;
            return;
        }

        ++voicedAnalyses;
        unvoicedHops = 0;

        // mediana delle ultime tre (contro gli errori d'ottava isolati)
        recent[2] = recent[1]; recent[1] = recent[0]; recent[0] = hz;
        recentCount = juce::jmin (3, recentCount + 1);
        double used = hz;
        if (recentCount == 3)
            used = juce::jmax (juce::jmin (recent[0], recent[1]), juce::jmin (juce::jmax (recent[0], recent[1]), recent[2]));

        midi = 69.0 + 12.0 * std::log2 (used / 440.0);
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
    }

    double sampleRate = 48000.0, analysisRate = 24000.0;
    int decimation = 2, decimationPhase = 0;
    Biquad antiAlias[2];

    std::vector<float> history, window, diff;
    int historyMask = 0, historyWrite = 0, windowLength = 0, minTau = 0, maxTau = 0, hop = 0, untilAnalysis = 0;
    double recent[3] {};
    int recentCount = 0;
    bool voiced = false;
    int unvoicedHops = 0;
    double periodSamples = 0.0, midi = 0.0, smoothedMidi = 0.0;
    std::vector<double> averageRing;
    int averagePos = 0, averageCount = 1;
    double averageSum = 0.0;
    juce::int64 analyses = 0, voicedAnalyses = 0;
};
