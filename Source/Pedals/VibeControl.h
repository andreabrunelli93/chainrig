#pragma once

#include <algorithm>
#include <array>
#include <cmath>

//==============================================================================
/** Percorso di comando dell'Uni-Vibe (scheda `.claude/circuits/uni-vibe.md`): LFO a sfasamento, driver della
    lampada, filamento, quattro fotoresistenze. Solo C++ standard (lo usano anche i prototipi di misura).

    LFO (dallo schema, simulato nel tempo): Q11 Darlington inseguitore (R44 4k7, esponenziale con Vbe 1,2 V
    a 2,5 mA, beta² 1e4), scala C19-C20-C21 1 µF dalla base a massa, due gambe dall'emettitore ai nodi
    intermedi (R52/R53 1k8 + 220k || metà del pot doppio 100k), D5/D6 1N914 in antiparallelo su C20 (fissano
    l'ampiezza), base da R39 3k3 / R40 4k7 attraverso R41 2M2. Trapezio + Newton a 4 incognite (2 iterazioni
    a regime). R52/R53 1k8 invece di 4k7 (scelta dell'utente): con 4k7 la simulazione arriva a 3,9 Hz,
    con 1k8 a 7,7 Hz come l'originale misurato da DAFx 2019 (0-7,6 Hz).

    Lampada: C22 10 µF -> INTENSITY 50k B -> cursore -> C23 10 µF -> R45 4k7 -> base di Q12 (Darlington),
    base polarizzata 100k dal collettore e 47k verso massa, R46 150 ohm, lampada da VC 22 V al collettore.
    CANCEL = base a massa. Filamento: R = Rfredda (T/300)^1,21, perdita per irraggiamento (T^4), capacità
    termica dalla costante di tempo `lampTau` al punto nominale (28 V / 40 mA). Lampada e LDR originali erano
    fatti su misura e non hanno dati: parametri scelti e tarati sugli intervalli della Tabella 1 di DAFx 2019
    e sulla forma della Figura 8 (vedi la scheda).

    LDR: luce relativa exp(-theta/T) (Wien a 550 nm), conduttanza = 1/Rbuio + (1/Rmin) (luce/luceRif)^gamma
    con gamma per LDR dai valori minimo e massimo della Tabella 1; verso il bersaglio veloce quando la luce
    sale (`ldrOn`), lento quando scende (`ldrOff`).

    Gira a passo fisso (~8 kHz, `step` campioni dell'audio): le resistenze vanno interpolate dal chiamante. */
class VibeControl
{
public:
    // parametri della lampada e degli LDR (scelti e tarati: vedi la scheda)
    double lampTau = 0.02, ldrOn = 0.004, ldrOff = 0.02;
    double lightRefK = 1650.0, lightLowK = 1100.0, darkOhms = 4.0e6;
    double limitOhms = 1.8e3;   // R52/R53

    static constexpr std::array<double, 4> ldrMin { 12.7e3, 6.86e3, 7.69e3, 6.22e3 };
    static constexpr std::array<double, 4> ldrMax { 2.79e6, 2.59e6, 3.32e6, 4.16e6 };

    /** rate = frequenza dell'audio che chiama `advance`; `warmUpSeconds` = LFO portato a regime prima di cominciare. */
    void prepare (double audioRate, double speedKnob, double intensityKnob, bool cancelOn, double warmUpSeconds = 2.0)
    {
        step = std::max (1, (int) std::lround (audioRate / 8000.0));
        dt = step / audioRate;
        g = 2.0 * capLfo / dt;
        g23 = 2.0 * 10e-6 / dt;
        hp22 = std::exp (-dt / (10e-6 * 50e3));
        const double rated = 300.0 * std::pow (700.0 / lampCold, 1.0 / 1.21);
        sigma = 1.12 / (std::pow (rated, 4) - std::pow (300.0, 4));
        thermalMass = lampTau * 4.0 * sigma * std::pow (rated, 3);
        lightRef = std::exp (-theta / lightRefK);
        for (size_t i = 0; i < 4; ++i)
            gammaLdr[i] = std::log (ldrMax[i] / ldrMin[i]) / std::log (lightRef / std::exp (-theta / lightLowK));

        setControls (speedKnob, intensityKnob, cancelOn);
        speedNow = speedTarget;

        // punto di lavoro DC dell'LFO (nessuna corrente nei condensatori: n1 = n2 = e)
        x0 = vbias;
        e = vbias - 1.2;
        for (int it = 0; it < 200; ++it)
        {
            x0 = vbias - darlingtonCurrent (x0 - e) / beta2 * r41;
            e = std::max (0.0, x0 - 2.0 * vt * std::log (std::max (e / 4.7e3, 1e-12) / isDarlington));
        }
        n1 = n2 = e;
        h19 = g * (x0 - n1) - g * 0.1;   // spinta di 0,1 V su C19: l'oscillazione parte
        h20 = 0.0;
        h21 = g * n2;
        eDc = e;
        h23 = 0.0;
        lampAmps = 0.0;
        tempK = 300.0;
        for (auto& c : conductance)
            c = 1.0 / darkOhms;
        newtonIterations = 0;
        newtonSteps = 0;

        for (int i = (int) (warmUpSeconds / dt); --i >= 0;)
            tick();
        counter = 0;
        for (size_t i = 0; i < 4; ++i)
            previous[i] = conductance[i];
    }

    void setControls (double speedKnob, double intensityKnob, bool cancelOn) noexcept
    {
        speedTarget = std::clamp (speedKnob, 0.0, 10.0);
        intensity = std::clamp (intensityKnob, 0.0, 10.0) / 10.0;
        cancel = cancelOn;
    }

    /** Un campione dell'audio. Restituisce true quando è appena stato calcolato un passo nuovo. */
    bool advance() noexcept
    {
        if (++counter < step)
            return false;
        counter = 0;
        previous = conductance;
        tick();
        return true;
    }

    /** Resistenza dell'LDR i, interpolata tra gli ultimi due passi. */
    double ldrOhms (size_t i) const noexcept
    {
        const double t = (counter + 1.0) / step;
        return 1.0 / (previous[i] + t * (conductance[i] - previous[i]));
    }

    double emitterVolts() const noexcept   { return e; }
    double lampMilliamps() const noexcept  { return lampAmps * 1e3; }
    double filamentKelvin() const noexcept { return tempK; }
    double averageNewton() const noexcept  { return newtonSteps > 0 ? (double) newtonIterations / (double) newtonSteps : 0.0; }
    int getStep() const noexcept           { return step; }

private:
    static constexpr double vc = 22.0, capLfo = 1e-6, vt = 0.02585, beta2 = 1e4;
    static constexpr double vbias = vc * 4.7 / 8.0, r41 = 2.2e6 + 3.3e3 * 4.7e3 / 8.0e3;
    static constexpr double diodeIs = 2.52e-9, diodeNVt = 1.752 * vt;   // 1N914, come nel Tube Screamer
    static constexpr double lampCold = 70.0, theta = 26160.0;
    static constexpr double rFeedback = 100e3, rGround = 47e3, r46 = 150.0, isQ12 = 1e-12;
    const double isDarlington = 2.5e-3 * std::exp (-1.2 / (2.0 * vt));

    double darlingtonCurrent (double vbe) const noexcept
    {
        return isDarlington * std::exp (std::clamp (vbe / (2.0 * vt), -80.0, 80.0));
    }

    void tick() noexcept
    {
        // SPEED: pot doppio 100k (log al contrario: 10 = 0 ohm = veloce), filtrato 30 ms
        speedNow += (speedTarget - speedNow) * (1.0 - std::exp (-dt / 0.03));
        const double knob = 1.0 - speedNow / 10.0;
        const double pot = 100e3 * (std::pow (81.0, knob) - 1.0) / 80.0;
        const double leg = limitOhms + 1.0 / (1.0 / 220e3 + (pot > 0.0 ? 1.0 / pot : 1e12));
        stepLfo (1.0 / leg);

        // C22 nel pot INTENSITY da 50k: passa-alto, cursore a `intensity` con la sua resistenza di Thevenin
        eDc = hp22 * eDc + (1.0 - hp22) * e;
        const double wiper = (e - eDc) * intensity;
        const double rSeries = 4.7e3 + 50e3 * intensity * (1.0 - intensity);
        stepLamp (wiper, rSeries);

        // LDR
        const double light = std::exp (-theta / tempK);
        for (size_t i = 0; i < 4; ++i)
        {
            const double target = 1.0 / darkOhms + std::pow (light / lightRef, gammaLdr[i]) / ldrMin[i];
            const double tc = target > conductance[i] ? ldrOn : ldrOff;
            conductance[i] += (target - conductance[i]) * (1.0 - std::exp (-dt / tc));
        }
    }

    void stepLfo (double gLeg) noexcept
    {
        for (int it = 0; it < 30; ++it)
        {
            const double ie = darlingtonCurrent (x0 - e), gie = ie / (2.0 * vt);
            const double v20 = n1 - n2;
            const double ex = std::exp (std::clamp (v20 / diodeNVt, -60.0, 60.0)), exm = 1.0 / ex;
            const double id = diodeIs * (ex - exm), gd = diodeIs * (ex + exm) / diodeNVt;
            const double a19 = g * (x0 - n1) - h19, a20 = g * v20 - h20, a21 = g * n2 - h21;
            double m[4][5] = {
                { -1.0 / r41 - gie / beta2 - g, gie / beta2, g, 0.0, -((vbias - x0) / r41 - ie / beta2 - a19) },
                { gie, -gie - 1.0 / 4.7e3 - 2.0 * gLeg, gLeg, gLeg, -(ie - e / 4.7e3 - (e - n1) * gLeg - (e - n2) * gLeg) },
                { g, gLeg, -2.0 * g - gLeg - gd, g + gd, -(a19 + (e - n1) * gLeg - a20 - id) },
                { 0.0, gLeg, g + gd, -2.0 * g - gd - gLeg, -(a20 + id + (e - n2) * gLeg - a21) } };
            for (int c = 0; c < 4; ++c)
            {
                int p = c;
                for (int r = c + 1; r < 4; ++r)
                    if (std::abs (m[r][c]) > std::abs (m[p][c]))
                        p = r;
                if (p != c)
                    for (int q = 0; q < 5; ++q)
                        std::swap (m[c][q], m[p][q]);
                for (int r = c + 1; r < 4; ++r)
                {
                    const double f = m[r][c] / m[c][c];
                    for (int q = c; q < 5; ++q)
                        m[r][q] -= f * m[c][q];
                }
            }
            double d[4];
            for (int r = 3; r >= 0; --r)
            {
                double v = m[r][4];
                for (int q = r + 1; q < 4; ++q)
                    v -= m[r][q] * d[q];
                d[r] = std::clamp (v / m[r][r], -0.3, 0.3);
            }
            x0 += d[0]; e += d[1]; n1 += d[2]; n2 += d[3];
            ++newtonIterations;
            if (std::abs (d[0]) + std::abs (d[1]) + std::abs (d[2]) + std::abs (d[3]) < 1e-10)
                break;
        }
        ++newtonSteps;
        h19 = 2.0 * g * (x0 - n1) - h19;
        h20 = 2.0 * g * (n1 - n2) - h20;
        h21 = 2.0 * g * n2 - h21;
    }

    void stepLamp (double wiper, double rSeries) noexcept
    {
        // base: Vb = a0 + a1 Vc, con Vc = VC - I Rlampada; I = Is exp((Vb - I R46) / 2Vt) (Darlington)
        const double rLamp = lampCold * std::pow (tempK / 300.0, 1.21);
        const double gc = g23 / (1.0 + g23 * rSeries);
        const double total = gc + 1.0 / rFeedback + 1.0 / rGround;
        const double a0 = (gc * wiper - h23 / (1.0 + g23 * rSeries)) / total, a1 = (1.0 / rFeedback) / total;
        double vb = 0.0;
        if (cancel)
            lampAmps = 0.0;
        else
        {
            double lnI = std::log (std::max (lampAmps, 1e-9));
            for (int it = 0; it < 40; ++it)
            {
                const double ic = std::exp (lnI);
                const double f = a0 + a1 * (vc - ic * rLamp) - ic * r46 - 2.0 * vt * (lnI - std::log (isQ12));
                const double df = (-a1 * rLamp - r46) * ic - 2.0 * vt;
                const double s = std::clamp (-f / df, -2.0, 2.0);
                lnI += s;
                if (std::abs (s) < 1e-10)
                    break;
            }
            lampAmps = std::min (std::exp (lnI), (vc - 0.8) / (rLamp + r46));   // saturazione di Q12
            vb = a0 + a1 * (vc - lampAmps * rLamp);
        }
        const double i23 = (g23 * (wiper - vb) - h23) / (1.0 + g23 * rSeries);
        h23 = 2.0 * g23 * (wiper - (vb + i23 * rSeries)) - h23;

        const double power = lampAmps * lampAmps * rLamp;
        const double loss = sigma * (std::pow (tempK, 4) - std::pow (300.0, 4));
        tempK = std::max (300.0, tempK + dt * (power - loss) / thermalMass);
    }

    int step = 6, counter = 0;
    double dt = 1.0 / 8000.0, g = 0.0, g23 = 0.0, hp22 = 0.0;
    double sigma = 0.0, thermalMass = 0.0, lightRef = 0.0;
    std::array<double, 4> gammaLdr {}, conductance {}, previous {};
    double speedTarget = 5.0, speedNow = 5.0, intensity = 1.0;
    bool cancel = false;
    double x0 = 0.0, e = 0.0, n1 = 0.0, n2 = 0.0, h19 = 0.0, h20 = 0.0, h21 = 0.0;
    double eDc = 0.0, h23 = 0.0, lampAmps = 0.0, tempK = 300.0;
    long long newtonIterations = 0, newtonSteps = 0;
};
