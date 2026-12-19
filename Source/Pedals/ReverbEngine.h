#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <cmath>
#include <vector>

//==============================================================================
/** Riverbero algoritmico (progetto originale): pre-delay, filtro d'ingresso, diffusori a passa-tutto
    in serie, rete di ritardi con retroazione (FDN) a 16 linee con matrice di Hadamard, assorbimento per
    linea con due scaffali del primo ordine (tempo di decadimento diverso per bassi, medi e acuti),
    un passa-tutto dentro ogni linea, modulazione lenta di tutte le linee (velocità diverse),
    uscite sinistra e destra prese con segni diversi (decorrelate).

    Tutto quello che caratterizza una modalità sta in `Voicing` (lunghezze, diffusione, rapporti dei
    tempi di decadimento, timbro): i valori vengono dalle misure delle IR di riferimento (nota locale). */
class ReverbEngine
{
public:
    static constexpr int lines = 16;

    struct Voicing
    {
        double preDelayMs = 0.0;                    // ritardo proprio della modalità (prima del PRE-DELAY dell'utente)
        double lineMinMs = 30.0, lineMaxMs = 90.0;  // lunghezze delle linee (distribuite in modo geometrico)
        std::array<double, 6> diffuserMs { 4.7, 3.6, 12.7, 9.3, 0.0, 0.0 };   // 0 = non usato
        double diffusion = 0.7;
        double lowRatio = 1.0, lowCornerHz = 300.0;     // T60 sotto il ginocchio / T60 medio
        double highRatio = 0.8, highCornerHz = 5000.0;  // T60 sopra il ginocchio / T60 medio
        double inputHighPassHz = 200.0, inputHighPassQ = 0.6;
        double toneShelfHz = 2000.0, toneShelfDb = 0.0;  // scaffale alto sul bagnato
        double wetGain = 1.0;                           // livello del bagnato con MIX al massimo
        double modulationMs = 0.25;                     // profondità con MOD al massimo
        double loopDiffusion = 0.5;                     // passa-tutto dentro ogni linea (0 = spento)
        // larghezza dello stereo: guadagno della differenza (L-R)/2 sopra e sotto sideSplitHz
        // (1 e 1 = uscite come escono dalla rete, del tutto scorrelate; meno di 1 = più stretto, più "dentro")
        double sideGain = 1.0, lowSideGain = 1.0, sideSplitHz = 250.0;
        // due campane sul bagnato (0 dB = spente)
        std::array<double, 2> peakHz { 1000.0, 1000.0 }, peakQ { 1.0, 1.0 }, peakDb { 0.0, 0.0 };
        // entrata lenta (0 = spenta): dopo i diffusori l'ingresso entra nella rete attraverso `swellTaps`
        // prese sparse nei primi swellMs, con ampiezza che cresce, ognuna in una linea diversa (una chiesa che
        // si riempie in qualche centinaio di ms). Sommate in un segnale solo davano un filtro a pettine fisso
        // (±6 dB) che restava su tutta la coda
        double swellMs = 0.0, swellCurve = 1.0;
    };

    static constexpr int swellTaps = 32;   // 2 per linea

    void prepare (double sampleRate)
    {
        rate = sampleRate;
        const int maxLine = (int) std::ceil (0.25 * rate) + 8;   // linee fino a ~240 ms   // fino a 250 ms (con la modulazione)
        for (auto& d : delays)
            d.assign ((size_t) juce::nextPowerOfTwo (maxLine), 0.0f);
        lineMask = (int) delays[0].size() - 1;
        preDelay.assign ((size_t) juce::nextPowerOfTwo ((int) std::ceil (0.6 * rate) + 8), 0.0f);
        preMask = (int) preDelay.size() - 1;
        swellBuffer.assign ((size_t) juce::nextPowerOfTwo ((int) std::ceil (0.3 * rate) + 8), 0.0f);
        swellMask = (int) swellBuffer.size() - 1;
        for (auto& a : diffusers)
            a.buffer.assign ((size_t) juce::nextPowerOfTwo ((int) std::ceil (0.05 * rate) + 4), 0.0f);
        for (auto& a : loopDiffusers)
            a.buffer.assign ((size_t) juce::nextPowerOfTwo ((int) std::ceil (0.06 * rate) + 4), 0.0f);
        reset();
        voicingDirty = true;
    }

    void reset()
    {
        for (auto& d : delays) std::fill (d.begin(), d.end(), 0.0f);
        std::fill (preDelay.begin(), preDelay.end(), 0.0f);
        for (auto& a : diffusers) { std::fill (a.buffer.begin(), a.buffer.end(), 0.0f); a.pos = 0; }
        for (auto& f : lowShelf)  f.reset();
        for (auto& f : highShelf) f.reset();
        sideLow = 0.0;
        std::fill (swellBuffer.begin(), swellBuffer.end(), 0.0f);
        swellWrite = 0;
        for (auto& f : peakL) f.reset();
        for (auto& f : peakR) f.reset();
        inputHp.reset(); toneL.reset(); toneR.reset(); userToneL.reset(); userToneR.reset();
        write = 0; preWrite = 0;
        for (int i = 0; i < lines; ++i)
            lfoPhase[(size_t) i] = (double) i / lines;
        for (auto& a : loopDiffusers) { std::fill (a.buffer.begin(), a.buffer.end(), 0.0f); a.pos = 0; }
    }

    void setVoicing (const Voicing& v)   { voicing = v; voicingDirty = true; }

    /** decay: T60 a 1 kHz in secondi; preDelaySeconds: aggiunto a quello della modalità;
        tone: -1 … +1 (inclinazione del bagnato, ±6 dB agli estremi); modulation: 0 … 1. */
    void setControls (double decaySeconds, double preDelaySeconds, double tone, double modulation)
    {
        if (! juce::exactlyEqual (decaySeconds, decay) || ! juce::exactlyEqual (tone, userTone))
            voicingDirty = true;
        decay = decaySeconds;
        userTone = tone;
        userPreDelay = preDelaySeconds;
        modDepth = modulation;
    }

    /** Un campione mono in ingresso, due uscite (solo bagnato). */
    void process (float input, float& outL, float& outR) noexcept
    {
        if (voicingDirty)
            applyVoicing();

        // pre-delay
        preDelay[(size_t) preWrite] = input;
        const int pd = juce::jlimit (0, preMask - 1, (int) std::lround ((voicing.preDelayMs * 0.001 + userPreDelay) * rate));
        double x = preDelay[(size_t) ((preWrite - pd) & preMask)];
        preWrite = (preWrite + 1) & preMask;

        // filtro d'ingresso: passa-alto del secondo ordine (il bagnato di riferimento ha pochi bassi)
        x = inputHp.process (x);

        // diffusori in serie
        for (auto& a : diffusers)
            if (a.length > 0)
                x = a.process (x, voicing.diffusion);

        if (swellOn)
            swellBuffer[(size_t) swellWrite] = (float) x;

        // FDN: lettura delle linee, tutte modulate (una base fissa piccola + MOD): i modi della rete non
        // restano fermi e non si sentono come risonanze metalliche (misurato contro le IR di riferimento)
        std::array<double, lines> y {};
        for (int i = 0; i < lines; ++i)
        {
            auto& ph = lfoPhase[(size_t) i];
            ph += lfoRate[(size_t) i] / rate;
            if (ph >= 1.0) ph -= 1.0;
            const double len = (double) lengths[(size_t) i]
                             + (baseModSamples + modDepth * modSamples) * std::sin (juce::MathConstants<double>::twoPi * ph);
            double v = readFractional (i, len);
            if (loopDiffusers[(size_t) i].length > 0)
                v = loopDiffusers[(size_t) i].process (v, voicing.loopDiffusion);
            // assorbimento: guadagno dei medi + due scaffali
            y[(size_t) i] = highShelf[(size_t) i].process (lowShelf[(size_t) i].process (v * midGain[(size_t) i]));
        }

        // uscite prima del mescolamento: segni diversi a sinistra e a destra
        double l = 0.0, r = 0.0;
        for (int i = 0; i < lines; ++i)
        {
            l += outSignL[(size_t) i] * y[(size_t) i];
            r += outSignR[(size_t) i] * y[(size_t) i];
        }

        // Hadamard veloce (normalizzata: matrice unitaria, senza perdite). Provata anche una matrice
        // ortogonale densa casuale: risonanze peggiori, tolta
        hadamard (y);
        for (int i = 0; i < lines; ++i)
            delays[(size_t) i][(size_t) write] = (float) (y[(size_t) i] + (swellOn ? swellInput (i) : inSign[(size_t) i] * x));
        if (swellOn)
            swellWrite = (swellWrite + 1) & swellMask;
        write = (write + 1) & lineMask;

        l = userToneL.process (toneL.process (l)) * outScale;
        r = userToneR.process (toneR.process (r)) * outScale;
        for (int k = 0; k < 2; ++k)
            if (peaking[(size_t) k])
            {
                l = peakL[(size_t) k].process (l);
                r = peakR[(size_t) k].process (r);
            }
        if (narrowing)
        {
            const double m = 0.5 * (l + r);
            double d = 0.5 * (l - r);
            sideLow = sideLowA * sideLow + (1.0 - sideLowA) * d;   // passa-basso del primo ordine della differenza
            d = voicing.sideGain * d + (voicing.lowSideGain - voicing.sideGain) * sideLow;
            l = m + d;
            r = m - d;
        }
        outL = (float) l;
        outR = (float) r;
    }

private:
    struct OnePoleShelf   // scaffale del primo ordine (bilineare)
    {
        double b0 = 1, b1 = 0, a1 = 0, x1 = 0, y1 = 0;
        // guadagno g sopra (high = true) o sotto il ginocchio fc, 1 dall'altra parte
        void set (double fc, double g, double sampleRate, bool high)
        {
            const double k = std::tan (juce::MathConstants<double>::pi * juce::jmin (fc, 0.45 * sampleRate) / sampleRate);
            const double s = std::sqrt (g);
            if (high)
            {
                // H(s) = (g s + w sqrt g) / (s + w sqrt g)  ->  1 a DC, g all'infinito
                const double a0 = 1.0 + k * s;
                b0 = (g + k * s) / a0;
                b1 = (k * s - g) / a0;
                a1 = (k * s - 1.0) / a0;
            }
            else
            {
                // H(s) = (s + w sqrt g) / (s + w / sqrt g)  ->  g a DC, 1 all'infinito
                const double a0 = 1.0 + k / s;
                b0 = (1.0 + k * s) / a0;
                b1 = (k * s - 1.0) / a0;
                a1 = (k / s - 1.0) / a0;
            }
        }
        double process (double x) noexcept { const double y = b0 * x + b1 * x1 - a1 * y1; x1 = x; y1 = y; return y; }
        void reset() noexcept { x1 = y1 = 0; }
    };

    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void setHighPass (double fc, double q, double sampleRate)
        {
            const double w = juce::MathConstants<double>::twoPi * fc / sampleRate;
            const double al = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + al;
            b0 = b2 = (1.0 + c) * 0.5 / a0;
            b1 = -(1.0 + c) / a0;
            a1 = -2.0 * c / a0;
            a2 = (1.0 - al) / a0;
        }
        void setPeak (double fc, double q, double db, double sampleRate)   // campana RBJ
        {
            const double a = std::pow (10.0, db / 40.0);
            const double w = juce::MathConstants<double>::twoPi * juce::jmin (fc, 0.45 * sampleRate) / sampleRate;
            const double al = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + al / a;
            b0 = (1.0 + al * a) / a0;
            b1 = -2.0 * c / a0;
            b2 = (1.0 - al * a) / a0;
            a1 = -2.0 * c / a0;
            a2 = (1.0 - al / a) / a0;
        }
        double process (double x) noexcept { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
        void reset() noexcept { z1 = z2 = 0; }
    };

    struct Allpass
    {
        std::vector<float> buffer;
        int pos = 0, length = 0;
        double process (double x, double g) noexcept
        {
            const int mask = (int) buffer.size() - 1;
            const double d = buffer[(size_t) ((pos - length) & mask)];
            const double v = x + g * d;
            buffer[(size_t) pos] = (float) v;
            pos = (pos + 1) & mask;
            return d - g * v;
        }
    };

    static void hadamard (std::array<double, lines>& v) noexcept
    {
        for (int h = 1; h < lines; h *= 2)
            for (int i = 0; i < lines; i += 2 * h)
                for (int j = i; j < i + h; ++j)
                {
                    const double a = v[(size_t) j], b = v[(size_t) (j + h)];
                    v[(size_t) j] = a + b;
                    v[(size_t) (j + h)] = a - b;
                }
        for (auto& x : v) x *= 0.25;   // 1 / sqrt(16)
    }

    double readFractional (int line, double len) const noexcept
    {
        const auto& d = delays[(size_t) line];
        const double pos = (double) write - len;
        const auto i = (int) std::floor (pos);
        const double t = pos - i;
        const double y0 = d[(size_t) ((i - 1) & lineMask)], y1 = d[(size_t) (i & lineMask)],
                     y2 = d[(size_t) ((i + 1) & lineMask)], y3 = d[(size_t) ((i + 2) & lineMask)];
        const double c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }

    void applyVoicing() noexcept
    {
        voicingDirty = false;
        const auto& v = voicing;
        const double t60 = juce::jmax (0.05, decay);
        for (int i = 0; i < lines; ++i)
        {
            // lunghezze in progressione geometrica, poi spostate al dispari più vicino (niente divisori comuni piccoli)
            const double ms = v.lineMinMs * std::pow (v.lineMaxMs / v.lineMinMs, (double) i / (lines - 1));
            int len = (int) std::lround (ms * 0.001 * rate) | 1;
            lengths[(size_t) order[(size_t) i]] = juce::jlimit (8, lineMask - 8, len);
        }
        for (int i = 0; i < lines; ++i)
        {
            // passa-tutto nella linea: circa un quarto della linea, rapporti diversi per ogni linea
            auto& ap = loopDiffusers[(size_t) i];
            ap.length = v.loopDiffusion > 0.0
                      ? juce::jlimit (1, (int) ap.buffer.size() - 2, (int) std::lround (lengths[(size_t) i] * (0.19 + 0.011 * i)))
                      : 0;
        }
        for (int i = 0; i < lines; ++i)
        {
            // il passa-tutto allunga il giro (ritardo di gruppo medio = la sua lunghezza)
            const double d = (double) (lengths[(size_t) i] + loopDiffusers[(size_t) i].length);
            const double gMid = std::pow (10.0, -3.0 * d / (rate * t60));
            const double gLow = std::pow (10.0, -3.0 * d / (rate * t60 * v.lowRatio));
            const double gHigh = std::pow (10.0, -3.0 * d / (rate * t60 * v.highRatio));
            midGain[(size_t) i] = gMid;
            lowShelf[(size_t) i].set (v.lowCornerHz, gLow / gMid, rate, false);
            highShelf[(size_t) i].set (v.highCornerHz, gHigh / gMid, rate, true);
        }
        for (size_t i = 0; i < diffusers.size(); ++i)
            diffusers[i].length = v.diffuserMs[i] <= 0.0 ? 0
                                : juce::jlimit (1, (int) diffusers[i].buffer.size() - 2, (int) std::lround (v.diffuserMs[i] * 0.001 * rate));
        inputHp.setHighPass (v.inputHighPassHz, v.inputHighPassQ, rate);
        toneL.set (v.toneShelfHz, juce::Decibels::decibelsToGain (v.toneShelfDb), rate, true);
        toneR = toneL;
        // TONE dell'utente: scaffale alto a 1,5 kHz, ±6 dB
        userToneL.set (1500.0, juce::Decibels::decibelsToGain (6.0 * userTone), rate, true);
        userToneR = userToneL;
        swellOn = v.swellMs > 0.0;
        if (swellOn)
        {
            // prese a distanze quasi regolari (spostate di poco, sempre uguali), ampiezza (t/T)^curve con segni
            // alterni, energia totale 1
            double energy = 0.0;
            for (int k = 0; k < swellTaps; ++k)
            {
                const double u = ((double) k + 0.5 + 0.35 * std::sin (12.9898 * (k + 1))) / swellTaps;
                swellOffset[(size_t) k] = juce::jlimit (0, swellMask - 1, (int) std::lround (juce::jlimit (0.0, 1.0, u) * v.swellMs * 0.001 * rate));
                swellGain[(size_t) k] = std::pow (juce::jmax (0.02, u), v.swellCurve) * (k % 2 == 0 ? 1.0 : -1.0);
                energy += swellGain[(size_t) k] * swellGain[(size_t) k];
            }
            for (auto& g : swellGain) g *= std::sqrt ((double) lines / energy);   // energia per linea 1, come senza prese
        }
        for (size_t k = 0; k < 2; ++k)
        {
            peaking[k] = ! juce::exactlyEqual (v.peakDb[k], 0.0);
            peakL[k].setPeak (v.peakHz[k], v.peakQ[k], v.peakDb[k], rate);
            peakR[k].setPeak (v.peakHz[k], v.peakQ[k], v.peakDb[k], rate);   // non copiare: lo stato di R resta il suo
        }
        narrowing = ! juce::exactlyEqual (v.sideGain, 1.0) || ! juce::exactlyEqual (v.lowSideGain, 1.0);
        sideLowA = std::exp (-juce::MathConstants<double>::twoPi * v.sideSplitHz / rate);
        modSamples = v.modulationMs * 0.001 * rate;
        baseModSamples = 0.15 * 0.001 * rate;   // sempre: ±0,15 ms (circa 1 cent): sposta i modi della rete
        // livello: il bagnato di una FDN cresce con il T60 (energia ~ T60); il riferimento è a 1 s
        outScale = v.wetGain / std::sqrt ((double) lines);
    }

    // ordine delle lunghezze: corte e lunghe alternate tra le linee (le prime 4 sono modulate)
    static constexpr std::array<int, lines> order { 0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15 };
    static constexpr std::array<double, lines> inSign  {  1, -1,  1,  1, -1,  1, -1, -1,  1,  1, -1,  1, -1, -1,  1, -1 };
    static constexpr std::array<double, lines> outSignL {  1,  1, -1,  1, -1, -1,  1,  1, -1,  1,  1, -1,  1, -1, -1,  1 };
    static constexpr std::array<double, lines> outSignR {  1, -1,  1,  1,  1, -1, -1,  1, -1, -1,  1,  1, -1,  1, -1, -1 };
    static constexpr std::array<double, lines> lfoRate { 0.53, 0.71, 0.89, 1.13, 0.37, 0.61, 0.97, 1.31,
                                                         0.43, 0.79, 1.07, 1.43, 0.31, 0.67, 1.19, 1.51 };

    double rate = 48000.0, decay = 2.0, userTone = 0.0, userPreDelay = 0.0, modDepth = 0.3, modSamples = 0.0, baseModSamples = 0.0, outScale = 1.0;
    Voicing voicing;
    bool voicingDirty = true, narrowing = false;
    double sideLow = 0.0, sideLowA = 0.0;
    std::array<bool, 2> peaking { false, false };
    bool swellOn = false;
    std::array<double, swellTaps> swellGain {};
    std::array<int, swellTaps> swellOffset {};
    std::vector<float> swellBuffer;
    int swellWrite = 0, swellMask = 0;

    double swellInput (int line) const noexcept   // prese della linea: k = line, line + 16
    {
        double v = 0.0;
        for (int k = line; k < swellTaps; k += lines)
            v += swellGain[(size_t) k] * swellBuffer[(size_t) ((swellWrite - swellOffset[(size_t) k]) & swellMask)];
        return v;
    }
    std::array<Biquad, 2> peakL, peakR;

    std::array<std::vector<float>, lines> delays;
    std::array<int, lines> lengths {};
    std::array<double, lines> midGain {};
    std::array<OnePoleShelf, lines> lowShelf, highShelf;
    std::array<Allpass, 6> diffusers;
        std::array<double, lines> lfoPhase {};
    std::array<Allpass, lines> loopDiffusers;
    std::vector<float> preDelay;
    int write = 0, lineMask = 0, preWrite = 0, preMask = 0;
    Biquad inputHp;
    OnePoleShelf toneL, toneR, userToneL, userToneR;
};
