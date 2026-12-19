#pragma once

#include <cmath>
#include <complex>
#include <juce_core/juce_core.h>

//==============================================================================
/** Biquad in forma diretta II trasposta e coefficienti di Robert Bristow-Johnson (Audio EQ Cookbook).
    Solo header: i plugin AU/VST3 compilano il solo .cpp del pedale. (Il Vocal Strip ha una copia
    sua degli stessi filtri: lasciata com'è perché la sua uscita resti identica bit per bit.) */
namespace Rbj
{
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

        double process (double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void reset() noexcept   { z1 = z2 = 0; }

        /** H(f) (per le misure e la compensazione del livello). */
        std::complex<double> responseAt (double f, double rate) const noexcept
        {
            const auto z1inv = std::polar (1.0, -juce::MathConstants<double>::twoPi * f / rate);
            return (b0 + b1 * z1inv + b2 * z1inv * z1inv) / (1.0 + a1 * z1inv + a2 * z1inv * z1inv);
        }
    };

    struct Coeffs { double b0, b1, b2, a0, a1, a2; };

    inline void assign (Biquad& f, Coeffs c) noexcept
    {
        f.b0 = c.b0 / c.a0; f.b1 = c.b1 / c.a0; f.b2 = c.b2 / c.a0;
        f.a1 = c.a1 / c.a0; f.a2 = c.a2 / c.a0;
    }

    inline Coeffs highPass (double f, double q, double rate) noexcept
    {
        const double w = juce::MathConstants<double>::twoPi * f / rate, cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        return { (1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha };
    }

    /** Passa-banda con guadagno 1 al centro. */
    inline Coeffs bandPass (double f, double q, double rate) noexcept
    {
        const double w = juce::MathConstants<double>::twoPi * f / rate, cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        return { alpha, 0, -alpha, 1 + alpha, -2 * cw, 1 - alpha };
    }

    /** Passa-alto del primo ordine (bilineare con precompensazione). */
    inline Coeffs highPass1 (double f, double rate) noexcept
    {
        const double k = std::tan (juce::MathConstants<double>::pi * f / rate);
        return { 1, -1, 0, 1 + k, k - 1, 0 };
    }

    inline Coeffs notch (double f, double q, double rate) noexcept
    {
        const double w = juce::MathConstants<double>::twoPi * f / rate, cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        return { 1, -2 * cw, 1, 1 + alpha, -2 * cw, 1 - alpha };
    }

    inline Coeffs peak (double f, double q, double gainDb, double rate) noexcept
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = juce::MathConstants<double>::twoPi * f / rate, cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        return { 1 + alpha * A, -2 * cw, 1 - alpha * A, 1 + alpha / A, -2 * cw, 1 - alpha / A };
    }

    inline Coeffs shelf (bool high, double f, double gainDb, double rate) noexcept   // pendenza S = 1
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = juce::MathConstants<double>::twoPi * f / rate, cw = std::cos (w);
        const double alpha = std::sin (w) / 2.0 * juce::MathConstants<double>::sqrt2, ra = 2.0 * std::sqrt (A) * alpha;
        if (high)
            return { A * ((A + 1) + (A - 1) * cw + ra), -2 * A * ((A - 1) + (A + 1) * cw), A * ((A + 1) + (A - 1) * cw - ra),
                     (A + 1) - (A - 1) * cw + ra, 2 * ((A - 1) - (A + 1) * cw), (A + 1) - (A - 1) * cw - ra };
        return { A * ((A + 1) - (A - 1) * cw + ra), 2 * A * ((A - 1) - (A + 1) * cw), A * ((A + 1) - (A - 1) * cw - ra),
                 (A + 1) + (A - 1) * cw + ra, -2 * ((A - 1) + (A + 1) * cw), (A + 1) + (A - 1) * cw - ra };
    }
}
