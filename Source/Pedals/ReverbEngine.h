#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <cmath>
#include <vector>

//==============================================================================
/** Riverbero algoritmico (progetto originale): pre-delay, filtro d'ingresso, diffusori a passa-tutto
    in serie, rete di ritardi con retroazione (FDN) a 16 linee con matrice di Hadamard, assorbimento per
    linea con due scaffali del primo ordine (tempo di decadimento diverso per bassi, medi e acuti),
    modulazione lenta di 4 linee, uscite sinistra e destra prese con segni diversi (decorrelate).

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
        std::array<double, 4> diffuserMs { 4.7, 3.6, 12.7, 9.3 };
        double diffusion = 0.7;
        double lowRatio = 1.0, lowCornerHz = 300.0;     // T60 sotto il ginocchio / T60 medio
        double highRatio = 0.8, highCornerHz = 5000.0;  // T60 sopra il ginocchio / T60 medio
        double inputHighPassHz = 200.0, inputHighPassQ = 0.6;
        double toneShelfHz = 2000.0, toneShelfDb = 0.0;  // scaffale alto sul bagnato
        double wetGain = 1.0;                           // livello del bagnato con MIX al massimo
        double modulationMs = 0.25;                     // profondità con MOD al massimo
    };

    void prepare (double sampleRate)
    {
        rate = sampleRate;
        const int maxLine = (int) std::ceil (0.25 * rate) + 8;   // fino a 250 ms (con la modulazione)
        for (auto& d : delays)
            d.assign ((size_t) juce::nextPowerOfTwo (maxLine), 0.0f);
        lineMask = (int) delays[0].size() - 1;
        preDelay.assign ((size_t) juce::nextPowerOfTwo ((int) std::ceil (0.6 * rate) + 8), 0.0f);
        preMask = (int) preDelay.size() - 1;
        for (auto& a : diffusers)
            a.buffer.assign ((size_t) juce::nextPowerOfTwo ((int) std::ceil (0.05 * rate) + 4), 0.0f);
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
        inputHp.reset(); toneL.reset(); toneR.reset(); userToneL.reset(); userToneR.reset();
        write = 0; preWrite = 0;
        for (int i = 0; i < 4; ++i)
            lfoPhase[(size_t) i] = 0.25 * i;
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
            x = a.process (x, voicing.diffusion);

        // FDN: lettura delle linee (4 modulate)
        std::array<double, lines> y {};
        for (int i = 0; i < lines; ++i)
        {
            double len = (double) lengths[(size_t) i];
            if (i < 4)
            {
                lfoPhase[(size_t) i] += lfoRate[(size_t) i] / rate;
                if (lfoPhase[(size_t) i] >= 1.0) lfoPhase[(size_t) i] -= 1.0;
                len += modDepth * modSamples * std::sin (juce::MathConstants<double>::twoPi * lfoPhase[(size_t) i]);
                y[(size_t) i] = readFractional (i, len);
            }
            else
            {
                y[(size_t) i] = delays[(size_t) i][(size_t) ((write - lengths[(size_t) i]) & lineMask)];
            }
            // assorbimento: guadagno dei medi + due scaffali
            y[(size_t) i] = highShelf[(size_t) i].process (lowShelf[(size_t) i].process (y[(size_t) i] * midGain[(size_t) i]));
        }

        // uscite prima del mescolamento: segni diversi a sinistra e a destra
        double l = 0.0, r = 0.0;
        for (int i = 0; i < lines; ++i)
        {
            l += outSignL[(size_t) i] * y[(size_t) i];
            r += outSignR[(size_t) i] * y[(size_t) i];
        }

        // Hadamard veloce (normalizzata: matrice unitaria, senza perdite)
        hadamard (y);
        for (int i = 0; i < lines; ++i)
            delays[(size_t) i][(size_t) write] = (float) (y[(size_t) i] + inSign[(size_t) i] * x);
        write = (write + 1) & lineMask;

        l = userToneL.process (toneL.process (l)) * outScale;
        r = userToneR.process (toneR.process (r)) * outScale;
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
        double process (double x) noexcept { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
        void reset() noexcept { z1 = z2 = 0; }
    };

    struct Allpass
    {
        std::vector<float> buffer;
        int pos = 0, length = 1;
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
            const double d = (double) lengths[(size_t) i];
            const double gMid = std::pow (10.0, -3.0 * d / (rate * t60));
            const double gLow = std::pow (10.0, -3.0 * d / (rate * t60 * v.lowRatio));
            const double gHigh = std::pow (10.0, -3.0 * d / (rate * t60 * v.highRatio));
            midGain[(size_t) i] = gMid;
            lowShelf[(size_t) i].set (v.lowCornerHz, gLow / gMid, rate, false);
            highShelf[(size_t) i].set (v.highCornerHz, gHigh / gMid, rate, true);
        }
        for (int i = 0; i < 4; ++i)
        {
            diffusers[(size_t) i].length = juce::jlimit (1, (int) diffusers[(size_t) i].buffer.size() - 2,
                                                         (int) std::lround (v.diffuserMs[(size_t) i] * 0.001 * rate));
        }
        inputHp.setHighPass (v.inputHighPassHz, v.inputHighPassQ, rate);
        toneL.set (v.toneShelfHz, juce::Decibels::decibelsToGain (v.toneShelfDb), rate, true);
        toneR = toneL;
        // TONE dell'utente: scaffale alto a 1,5 kHz, ±6 dB
        userToneL.set (1500.0, juce::Decibels::decibelsToGain (6.0 * userTone), rate, true);
        userToneR = userToneL;
        modSamples = v.modulationMs * 0.001 * rate;
        // livello: il bagnato di una FDN cresce con il T60 (energia ~ T60); il riferimento è a 1 s
        outScale = v.wetGain / std::sqrt ((double) lines);
    }

    // ordine delle lunghezze: corte e lunghe alternate tra le linee (le prime 4 sono modulate)
    static constexpr std::array<int, lines> order { 0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15 };
    static constexpr std::array<double, lines> inSign  {  1, -1,  1,  1, -1,  1, -1, -1,  1,  1, -1,  1, -1, -1,  1, -1 };
    static constexpr std::array<double, lines> outSignL {  1,  1, -1,  1, -1, -1,  1,  1, -1,  1,  1, -1,  1, -1, -1,  1 };
    static constexpr std::array<double, lines> outSignR {  1, -1,  1,  1,  1, -1, -1,  1, -1, -1,  1,  1, -1,  1, -1, -1 };
    static constexpr std::array<double, 4> lfoRate { 0.53, 0.71, 0.89, 1.13 };

    double rate = 48000.0, decay = 2.0, userTone = 0.0, userPreDelay = 0.0, modDepth = 0.3, modSamples = 0.0, outScale = 1.0;
    Voicing voicing;
    bool voicingDirty = true;

    std::array<std::vector<float>, lines> delays;
    std::array<int, lines> lengths {};
    std::array<double, lines> midGain {};
    std::array<OnePoleShelf, lines> lowShelf, highShelf;
    std::array<Allpass, 4> diffusers;
    std::array<double, 4> lfoPhase {};
    std::vector<float> preDelay;
    int write = 0, lineMask = 0, preWrite = 0, preMask = 0;
    Biquad inputHp;
    OnePoleShelf toneL, toneR, userToneL, userToneR;
};
