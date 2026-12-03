#include "VocalStrip.h"

using namespace juce;

namespace
{
    // Scelte dichiarate (non c'è un pedale di riferimento): valori tipici di un canale per la voce dal vivo.
    constexpr double lowCutMinHz = 20.0, lowCutMaxHz = 300.0;      // 0 = 20 Hz: praticamente spento
    constexpr double eqRangeDb = 12.0;                              // LOW, MID, PRESENCE, AIR, LEVEL: ±12 dB, 5 = 0
    constexpr double lowShelfHz = 120.0, presenceHz = 4000.0, airHz = 10000.0;
    constexpr double midMinHz = 150.0, midMaxHz = 3000.0, midQ = 1.0, presenceQ = 0.8;

    constexpr double compRatio = 3.0, compKneeDb = 10.0;
    constexpr double compThresholdPerStep = -4.0;                   // COMP 0 = 0 dBFS (spento) … 10 = -40 dBFS (RMS)
    constexpr double compReferenceDb = -20.0;                       // una voce a -20 dBFS RMS esce allo stesso livello
    constexpr double compRmsTime = 0.005, compAttackTime = 0.008, compReleaseTime = 0.15;

    constexpr double crossoverHz = 5000.0;                          // de-esser: sopra si abbassa
    constexpr double deEssRmsTime = 0.002, deEssAttackTime = 0.001, deEssReleaseTime = 0.05;
    constexpr double deEssMaxDb = 12.0, deEssFloorDb = -60.0;       // sotto -60 dBFS (pause, rumore) non interviene
    constexpr int filterUpdateInterval = 32;

    inline double knobDb (float knob) noexcept                      { return eqRangeDb * (knob - 5.0) / 5.0; }
    inline double knobLog (float knob, double lo, double hi) noexcept { return lo * std::pow (hi / lo, knob / 10.0); }
    inline double onePole (double tau, double rate) noexcept       { return 1.0 - std::exp (-1.0 / (tau * rate)); }
    inline double powerDb (double p) noexcept                       { return 10.0 * std::log10 (p + 1e-20); }

    /** Soglia relativa del de-esser (energia sopra 5 kHz rispetto al totale, dB): 0 = +6 (mai), 10 = -18. */
    inline double deEssThreshold (float knob) noexcept              { return 6.0 - 2.4 * knob; }

    /** Riduzione statica del compressore (dB, positiva) a un livello RMS in dBFS, ginocchio morbido. */
    double staticReduction (double levelDb, double thresholdDb) noexcept
    {
        const double over = levelDb - thresholdDb;
        const double slope = 1.0 - 1.0 / compRatio;
        if (2.0 * over <= -compKneeDb)
            return 0.0;
        if (2.0 * over < compKneeDb)
            return slope * (over + compKneeDb / 2.0) * (over + compKneeDb / 2.0) / (2.0 * compKneeDb);
        return slope * over;
    }

    // Biquad di Robert Bristow-Johnson (Audio EQ Cookbook)
    struct Coeffs { double b0, b1, b2, a0, a1, a2; };

    template <typename B>
    void assign (B& f, Coeffs c)
    {
        f.b0 = c.b0 / c.a0; f.b1 = c.b1 / c.a0; f.b2 = c.b2 / c.a0;
        f.a1 = c.a1 / c.a0; f.a2 = c.a2 / c.a0;
    }

    Coeffs highPassCoeffs (double f, double q, double rate)
    {
        const double w = MathConstants<double>::twoPi * f / rate, cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        return { (1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha };
    }

    Coeffs lowPassCoeffs (double f, double q, double rate)
    {
        const double w = MathConstants<double>::twoPi * f / rate, cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        return { (1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1 + alpha, -2 * cw, 1 - alpha };
    }

    Coeffs peak (double f, double q, double gainDb, double rate)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = MathConstants<double>::twoPi * f / rate, cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        return { 1 + alpha * A, -2 * cw, 1 - alpha * A, 1 + alpha / A, -2 * cw, 1 - alpha / A };
    }

    Coeffs shelf (bool high, double f, double gainDb, double rate)   // pendenza S = 1
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = MathConstants<double>::twoPi * f / rate, cw = std::cos (w);
        const double alpha = std::sin (w) / 2.0 * MathConstants<double>::sqrt2, ra = 2.0 * std::sqrt (A) * alpha;
        if (high)
            return { A * ((A + 1) + (A - 1) * cw + ra), -2 * A * ((A - 1) + (A + 1) * cw), A * ((A + 1) + (A - 1) * cw - ra),
                     (A + 1) - (A - 1) * cw + ra, 2 * ((A - 1) - (A + 1) * cw), (A + 1) - (A - 1) * cw - ra };
        return { A * ((A + 1) - (A - 1) * cw + ra), 2 * A * ((A - 1) - (A + 1) * cw), A * ((A + 1) - (A - 1) * cw - ra),
                 (A + 1) + (A - 1) * cw + ra, -2 * ((A - 1) + (A + 1) * cw), (A + 1) + (A - 1) * cw - ra };
    }
}

VocalStrip::Info VocalStrip::getInfo()
{
    Info i;
    i.identifier = "ChainRig Vocal Strip";
    i.name = "Vocal Strip";
    // niente "compress" qui: Engine::guessSlotKind darebbe COMP; il posto è un canale, come un EQ
    i.descriptiveName = "Vocal channel strip with low cut, EQ, leveler and de-esser (built-in)";
    i.category = "EQ";
    i.menuCategory = "Voice";
    i.uniqueId = 0x564f5831;   // "VOX1"
    i.oversamplingOrder = 0;   // filtri e guadagni lenti: niente armoniche da ripiegare

    i.look.enclosureTop = Colour (0xff1d2230);
    i.look.enclosureBottom = Colour (0xff0e121b);
    i.look.ink = Colour (0xff8ec5ff);
    i.look.knob = Colour (0xff10131a);
    i.look.pointer = Colour (0xff8ec5ff);
    i.look.led = Colour (0xff4fa3ff);
    i.look.subtitle = "CHANNEL STRIP";
    i.look.emblem = Artwork::vintageMic();
    i.look.knobRows = { 4, 5 };   // dinamica e uscita / EQ (due file: resta posto per il microfono)
    return i;
}

VocalStrip::VocalStrip() : PedalProcessor (getInfo())
{
    lowCut   = addKnob ("lowcut",   "Low Cut",   5.0f);   // 77 Hz
    comp     = addKnob ("comp",     "Comp",      4.0f);   // soglia -16 dBFS RMS
    deEss    = addKnob ("deess",    "De-Ess",    5.0f);   // soglia relativa -6 dB
    level    = addKnob ("level",    "Level",     5.0f);   // 0 dB
    low      = addKnob ("low",      "Low",       5.0f);
    midFreq  = addKnob ("midfreq",  "Mid Freq",  5.0f);   // 670 Hz
    mid      = addKnob ("mid",      "Mid",       5.0f);
    presence = addKnob ("presence", "Presence",  5.0f);
    air      = addKnob ("air",      "Air",       5.0f);
}

void VocalStrip::prepareCircuit (double rate)
{
    sampleRate = rate;
    for (auto [s, p] : { std::pair { &lowCutS, lowCut }, std::pair { &compS, comp }, std::pair { &deEssS, deEss },
                         std::pair { &lowS, low }, std::pair { &midFreqS, midFreq }, std::pair { &midS, mid },
                         std::pair { &presenceS, presence }, std::pair { &airS, air }, std::pair { &levelS, level } })
    {
        s->reset (rate, 0.05);
        s->setCurrentAndTargetValue (p->get());
    }

    compPowerCoeff = onePole (compRmsTime, rate);
    compAttack = onePole (compAttackTime, rate);
    compRelease = onePole (compReleaseTime, rate);
    deEssPowerCoeff = onePole (deEssRmsTime, rate);
    deEssAttack = onePole (deEssAttackTime, rate);
    deEssRelease = onePole (deEssReleaseTime, rate);

    const auto crossLow = lowPassCoeffs (crossoverHz, MathConstants<double>::sqrt2 / 2.0, rate);
    const auto crossHigh = highPassCoeffs (crossoverHz, MathConstants<double>::sqrt2 / 2.0, rate);
    for (int k = 0; k < 2; ++k)
    {
        assign (splitLow[k], crossLow);
        assign (splitHigh[k], crossHigh);
    }

    for (auto* f : { &highPass, &lowShelf, &midBell, &presenceBell, &airShelf, &splitLow[0], &splitLow[1], &splitHigh[0], &splitHigh[1] })
        f->reset();

    updateFilters();
    untilFilterUpdate = filterUpdateInterval;
    compPower = highPower = fullPower = 0.0;
    compReduction = deEssReduction = 0.0;
}

void VocalStrip::updateFilters()
{
    assign (highPass, highPassCoeffs (knobLog (lowCutS.getCurrentValue(), lowCutMinHz, lowCutMaxHz), MathConstants<double>::sqrt2 / 2.0, sampleRate));
    assign (lowShelf, shelf (false, lowShelfHz, knobDb (lowS.getCurrentValue()), sampleRate));
    assign (midBell, peak (knobLog (midFreqS.getCurrentValue(), midMinHz, midMaxHz), midQ, knobDb (midS.getCurrentValue()), sampleRate));
    assign (presenceBell, peak (presenceHz, presenceQ, knobDb (presenceS.getCurrentValue()), sampleRate));
    assign (airShelf, shelf (true, jmin (airHz, 0.42 * sampleRate), knobDb (airS.getCurrentValue()), sampleRate));
}

void VocalStrip::processCircuit (float* samples, int n)
{
    lowCutS.setTargetValue (lowCut->get());
    compS.setTargetValue (comp->get());
    deEssS.setTargetValue (deEss->get());
    lowS.setTargetValue (low->get());
    midFreqS.setTargetValue (midFreq->get());
    midS.setTargetValue (mid->get());
    presenceS.setTargetValue (presence->get());
    airS.setTargetValue (air->get());
    levelS.setTargetValue (level->get());

    for (int i = 0; i < n; ++i)
    {
        if (--untilFilterUpdate <= 0)
        {
            // mentre una manopola dell'EQ si muove, più un'ultima volta al valore finale
            const bool moving = lowCutS.isSmoothing() || lowS.isSmoothing() || midFreqS.isSmoothing() || midS.isSmoothing()
                                || presenceS.isSmoothing() || airS.isSmoothing();
            if (moving || filtersWereMoving)
                updateFilters();
            filtersWereMoving = moving;
            untilFilterUpdate = filterUpdateInterval;
        }
        for (auto* s : { &lowCutS, &lowS, &midFreqS, &midS, &presenceS, &airS })
            s->getNextValue();

        // LOW CUT ed EQ
        double x = highPass.process (samples[i]);
        x = airShelf.process (presenceBell.process (midBell.process (lowShelf.process (x))));

        // compressore: RMS (5 ms) in dBFS -> riduzione statica -> attacco / rilascio sulla riduzione
        const double thresholdDb = compThresholdPerStep * compS.getNextValue();
        compPower += compPowerCoeff * (x * x - compPower);
        const double target = staticReduction (powerDb (compPower), thresholdDb);
        compReduction += (target > compReduction ? compAttack : compRelease) * (target - compReduction);
        const double makeup = staticReduction (compReferenceDb, thresholdDb);
        x *= Decibels::decibelsToGain (makeup - compReduction, -200.0);

        // de-esser: bande Linkwitz-Riley (la somma è un passa-tutto: piatta senza riduzione)
        const double lowBand = splitLow[1].process (splitLow[0].process (x));
        const double highBand = splitHigh[1].process (splitHigh[0].process (x));
        highPower += deEssPowerCoeff * (highBand * highBand - highPower);
        fullPower += deEssPowerCoeff * (x * x - fullPower);

        double deEssTarget = 0.0;
        if (powerDb (fullPower) > deEssFloorDb)
            deEssTarget = jlimit (0.0, deEssMaxDb, powerDb (highPower) - powerDb (fullPower) - deEssThreshold (deEssS.getNextValue()));
        else
            deEssS.getNextValue();
        deEssReduction += (deEssTarget > deEssReduction ? deEssAttack : deEssRelease) * (deEssTarget - deEssReduction);
        x = lowBand + highBand * Decibels::decibelsToGain (-deEssReduction, -200.0);

        samples[i] = (float) (x * Decibels::decibelsToGain (knobDb (levelS.getNextValue())));

        maxCompReduction = jmax (maxCompReduction, compReduction);
        maxDeEssReduction = jmax (maxDeEssReduction, deEssReduction);
    }

    compReductionDb = (float) compReduction;
    deEssReductionDb = (float) deEssReduction;
}

String VocalStrip::getDiagnostics() const
{
    return "compressore: riduzione massima " + String (maxCompReduction, 1) + " dB; de-esser: riduzione massima "
           + String (maxDeEssReduction, 1) + " dB";
}
