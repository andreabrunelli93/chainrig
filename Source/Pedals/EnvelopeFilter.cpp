#include "EnvelopeFilter.h"
#include "Taper.h"

using namespace juce;

namespace
{
    constexpr double k = 1e3, nF = 1e-9, uF = 1e-6;

    // op-amp a ±9 V: uscita limitata a ±7 V (manuale: 3,6 V rms indistorti in uscita)
    constexpr double rail = 7.0;

    // inviluppo: raddrizzatore 1M / 12k (Up) o 1M / 22k (Down), C9 4,7 µF, carica da 330 Ω, scarica da 47k a -9 V;
    // uscita del raddrizzatore limitata dall'op-amp meno il diodo
    constexpr double c9 = 4.7 * uF, rCharge = 330.0, rDischarge = 47 * k, negSupply = -9.0, rectMax = rail - 0.6;
    // pilota in Down: invertitore attorno al partitore 180k / 120k da +9 V (3,6 V)
    constexpr double downReference = 9.0 * 120.0 / 300.0;

    // LED e fotoresistenza (scelte, tipo VTL5C3): LED con 1,8 V di soglia e 2k2 in serie; resistenza
    // 26,2k a 1 mA con pendenza -0,75 in scala logaritmica (circa 15k con l'inviluppo pieno); buio 10 MΩ;
    // accensione 2,5 ms, spegnimento 54 ms (sul logaritmo della conduttanza: da acceso a 100k in circa 35 ms)
    constexpr double ledThreshold = 1.8, ledKnee = 0.05, ledResistor = 2.2 * k;
    constexpr double ldrAt1mA = 26.2 * k, ldrSlope = 0.75, ldrDark = 10.0e6;
    constexpr double tauOn = 0.0025, tauOff = 0.054;

    constexpr double rFixed = 220 * k;                     // R8, R9 in parallelo alle fotoresistenze
    constexpr double cHigh = 1.8 * nF, cLow = 4.0 * nF;    // 1,8 nF; Low: + 2,2 nF

    constexpr double outputScale = 1.0 / EnvelopeFilter::inputVolts;   // scala fisica
}

EnvelopeFilter::Info EnvelopeFilter::getInfo()
{
    Info i;
    i.identifier = "ChainRig Envelope Filter";
    i.name = "Mu-Tron III";   // nome scelto dall'utente; identificatore neutro
    i.descriptiveName = "Optical envelope-controlled state-variable filter (built-in)";
    i.category = "Filter";
    i.menuCategory = "Filter";
    i.uniqueId = 0x454e5631;   // "ENV1"
    i.oversamplingOrder = 1;   // 2x: picchi fino a 15-20 kHz con RANGE High

    i.look.enclosureTop = Colour (0xff2f7fc1);
    i.look.enclosureBottom = Colour (0xff1d5b93);
    i.look.ink = Colour (0xfff4f0e6);
    i.look.knob = Colour (0xff141414);
    i.look.pointer = Colour (0xfff4f0e6);
    i.look.led = Colour (0xffff3b2f);
    i.look.subtitle = "ENVELOPE FILTER";
    i.look.emblem = Artwork::singingBird();
    i.look.wear = 0.3f;
    return i;
}

EnvelopeFilter::EnvelopeFilter() : PedalProcessor (getInfo())
{
    // predefinite come la riga "Funky Rhythm" del manuale: BP, PEAK 9, GAIN 1-4, LOW, UP
    gain  = addKnob ("gain",  "Gain",  3.0f);
    peak  = addKnob ("peak",  "Peak",  9.0f);
    level = addKnob ("level", "Level", 10.0f);
    mode  = addSelector ("mode",  "Mode",  { "LP", "BP", "HP" }, 1);
    range = addSelector ("range", "Range", { "Low", "High" }, 0);
    drive = addSelector ("drive", "Drive", { "Down", "Up" }, 1);
}

void EnvelopeFilter::prepareCircuit (double sampleRate)
{
    rate = sampleRate;
    for (auto [s, p] : { std::pair { &gainSmoothed, gain }, std::pair { &peakSmoothed, peak }, std::pair { &levelSmoothed, level } })
    {
        s->reset (rate, 0.05);
        s->setCurrentAndTargetValue (p->get());
    }

    // solo prove: CHAINRIG_LAB_LDR = resistenza fissa delle fotoresistenze (inviluppo staccato)
    labLdr = SystemStats::getEnvironmentVariable ("CHAINRIG_LAB_LDR", "0").getDoubleValue();

    onCoeff = 1.0 - std::exp (-1.0 / (tauOn * rate));
    offCoeff = 1.0 - std::exp (-1.0 / (tauOff * rate));
    outHpCoeff = std::exp (-1.0 / ((560.0 + 100 * k) * (15 * uF) * rate));   // C14 su 560 Ω + carico (scelto 100k)

    bp = lp = i1 = i2 = 0.0;
    outHpState = 0.0;
    // a riposo: Up = LED spento (buio), Down = LED acceso dal riferimento (vedi processCircuit)
    envelope = 0.0;
    logConductance = std::log (1.0 / ldrDark);
    ldrMin = 1e12;
    ldrMax = 0.0;
    untilControls = 0;
}

void EnvelopeFilter::processCircuit (float* samples, int n)
{
    gainSmoothed.setTargetValue (gain->get());
    peakSmoothed.setTargetValue (peak->get());
    levelSmoothed.setTargetValue (level->get());

    const int m = roundToInt (mode->get());
    const bool up = roundToInt (drive->get()) == 1;
    const double c = roundToInt (range->get()) == 1 ? cHigh : cLow;
    const double t = 1.0 / rate, half = t / (2.0 * c);
    const double rectGain = up ? 1000.0 / 12.0 : 1000.0 / 22.0;

    for (int i = 0; i < n; ++i)
    {
        gainSmoothed.getNextValue();
        peakSmoothed.getNextValue();
        levelSmoothed.getNextValue();
        if (--untilControls <= 0)
        {
            // GAIN: 1M antilog a reostato (in senso orario la resistenza scende); ingresso invertente
            g = 120 * k / (3.3 * k + 1000 * k * Taper::audio (10.0 - gainSmoothed.getCurrentValue()));
            const double rp = 12 * k + 150 * k * Taper::audio (peakSmoothed.getCurrentValue());
            a = rp / (4.7 * k + rp);
            b = 4.7 * k / (4.7 * k + rp);
            levelGain = Taper::audio (levelSmoothed.getCurrentValue()) * outputScale;
            untilControls = 32;
        }
        const double u = jlimit (-rail, rail, -g * (double) samples[i] * inputVolts);

        // inviluppo: il raddrizzatore carica C9 attraverso 330 Ω sulla semionda giusta; 47k lo scarica verso -9 V
        const double node = jmin (rectMax, jmax (0.0, -rectGain * u));
        const double charge = node > envelope ? (node - envelope) / rCharge : 0.0;
        envelope += t / c9 * (charge - (envelope - negSupply) / rDischarge);
        envelope = jmax (envelope, -0.1);   // sotto zero il raddrizzatore lo riporta su

        // pilota del LED e fotoresistenze
        const double driveOut = jlimit (-rail, rail, up ? envelope : 2.0 * downReference - envelope);
        const double x = (driveOut - ledThreshold) / ledKnee;
        const double ledCurrent = ledKnee * (x > 30.0 ? x : std::log1p (std::exp (x))) / ledResistor;
        const double targetG = std::pow (ledCurrent / 1.0e-3, ldrSlope) / ldrAt1mA + 1.0 / ldrDark;
        const double targetLog = std::log (targetG);
        logConductance += (targetLog - logConductance) * (targetLog > logConductance ? onCoeff : offCoeff);
        const double ldr = labLdr > 0.0 ? labLdr : std::exp (-logConductance);
        ldrMin = jmin (ldrMin, ldr);
        ldrMax = jmax (ldrMax, ldr);
        const double r = rFixed * ldr / (rFixed + ldr);

        // filtro a variabili di stato (op-amp ideali, trapezio sulle correnti degli integratori):
        // hp = 2 v+ - lp, v+ = a u + b bp; bp' = -hp / RC, lp' = -bp / RC
        const double kk = half / r;
        const double s1 = bp - i1, s2 = lp - i2;   // i1, i2 = (T / 2C) · corrente del campione prima
        double bpN = (s1 - kk * (2.0 * a * u - s2)) / (1.0 + kk * (2.0 * b + kk));
        double hpN = 2.0 * a * u - s2 + (2.0 * b + kk) * bpN;
        double lpN = s2 - kk * bpN;
        hpN = jlimit (-rail, rail, hpN);
        bpN = jlimit (-rail, rail, bpN);
        lpN = jlimit (-rail, rail, lpN);
        i1 = kk * hpN;
        i2 = kk * bpN;
        bp = bpN;
        lp = lpN;

        const double y = m == 0 ? lpN : (m == 1 ? bpN : hpN);
        outHpState = outHpCoeff * outHpState + (1.0 - outHpCoeff) * y;
        samples[i] = (float) ((y - outHpState) * levelGain);
    }
}

String EnvelopeFilter::getDiagnostics() const
{
    return "fotoresistenze " + String (ldrMin / 1000.0, 1) + " … " + String (ldrMax / 1000.0, 1) + " kOhm, inviluppo "
         + String (envelope, 2) + " V";
}
