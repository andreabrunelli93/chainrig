#pragma once

#include <cmath>
#include <juce_core/juce_core.h>

//==============================================================================
/** Ducking per delay e riverberi (manopola DUCK): mentre suoni o canti l'effetto si abbassa,
    nelle pause torna su. Guarda l'ingresso asciutto, agisce solo sul bagnato (dopo l'anello del
    delay: le ripetizioni continuano uguali, si sentono quando smetti).

    Rivelatore di picco sull'ingresso (attacco 5 ms, rilascio a 200 dB/s: con un rilascio esponenziale
    da 200 ms una voce a -6 dBFS impiegava circa 1 s a scendere sotto la soglia) in dBFS; la riduzione cresce
    da 0 a -50 dBFS fino al massimo a -30 dBFS (soglia assoluta: scelta dichiarata, un microfono
    che raccoglie molto palco intorno a -50 dBFS abbassa un poco l'effetto anche in pausa).
    DUCK 0 = spento (guadagno esattamente 1), 10 = -24 dB. Il guadagno scende in 10 ms e risale in 200 ms. */
class Ducker
{
public:
    void prepare (double rate)
    {
        const auto coeff = [rate] (double tau) { return 1.0 - std::exp (-1.0 / (tau * rate)); };
        envAttack = coeff (0.005);
        envRelease = std::pow (10.0, -releaseDbPerSecond / 20.0 / rate);
        gainDown = coeff (0.010);
        gainUp = coeff (0.200);
        reset();
    }

    void reset()   { envelope = 0.0; reductionDb = 0.0; }

    /** Un campione d'ingresso (asciutto) e la manopola 0-10: restituisce il guadagno per il bagnato. */
    double process (double dry, float knob) noexcept
    {
        const double level = std::abs (dry);
        if (level > envelope)
            envelope += envAttack * (level - envelope);
        else if ((envelope *= envRelease) < 1e-9)
            envelope = 0.0;   // niente numeri denormali nel silenzio

        double target = 0.0;
        if (knob > 0.0f)
        {
            const double envDb = 20.0 * std::log10 (envelope + 1e-12);
            target = maxDepthDb * (knob / 10.0) * juce::jlimit (0.0, 1.0, (envDb - startDb) / (fullDb - startDb));
        }
        reductionDb += (target > reductionDb ? gainDown : gainUp) * (target - reductionDb);

        if (reductionDb < 1e-6)
            return 1.0;
        return std::pow (10.0, -reductionDb / 20.0);
    }

    double getReductionDb() const noexcept   { return reductionDb; }

private:
    static constexpr double maxDepthDb = 24.0, startDb = -50.0, fullDb = -30.0, releaseDbPerSecond = 200.0;
    double envAttack = 0, envRelease = 0, gainDown = 0, gainUp = 0;
    double envelope = 0.0, reductionDb = 0.0;
};
