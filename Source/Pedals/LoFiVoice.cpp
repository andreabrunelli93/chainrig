#include "LoFiVoice.h"

using namespace juce;

namespace
{
    // Scelte dichiarate (nessun pedale di riferimento): bande tipiche di un megafono a tromba, di una radiolina
    // a transistor, della linea telefonica (300-3400 Hz) e di una ricetrasmittente.
    struct ModeShape
    {
        double centreHz, widthOct;      // centro e larghezza della banda con TONE e BAND a 5
        int highSections, lowSections;  // sezioni del 2° ordine prima della saturazione (pendenza)
        double peak1Hz, peak1Db, peak1Q, peak2Hz, peak2Db, peak2Q;   // colore (campane RBJ)
        double hornMs, hornFeedback;    // pettine della tromba (0 = niente)
        int clip;                       // 0 morbida (tanh), 1 asimmetrica (membrana), 2 dura
        bool crackle, muLaw, squelchBurst;
        double makeupDb;                // pareggio misurato: voce a -18 dBFS con le predefinite ~ bypass
    };

    constexpr ModeShape shapes[LoFiVoice::numModes]
    {
        // Megaphone: tromba che taglia i bassi ripida, due risonanze, membrana che satura asimmetrica
        { 1300.0, 2.4, 2, 1, 1150.0, 5.0, 2.0, 2500.0, 4.0, 3.0, 0.42, 0.30, 1, false, false, false, 2.0 },
        // Radio: banda più larga e morbida, un po' di medi, crepitii
        { 1050.0, 3.3, 1, 1,  800.0, 2.5, 1.0, 2800.0, -2.0, 1.5, 0.0, 0.0, 0, true, false, false, 4.0 },
        // Telephone: 300-3400 Hz ripidi, mu-law a 8 bit
        { 1010.0, 3.5, 2, 2, 1600.0, 3.0, 1.2, 1000.0, 0.0, 1.0, 0.0, 0.0, 0, false, true, false, 5.0 },
        // Walkie: banda stretta, presenza, taglio duro, fruscio quando si smette di parlare
        { 1500.0, 2.0, 2, 2, 2000.0, 6.0, 1.5, 1000.0, 0.0, 1.0, 0.0, 0.0, 2, false, false, true, 6.0 },
    };

    // livellatore: 4:1 sopra -30 dBFS RMS, +7 dB = una voce a -18 dBFS resta circa a -20
    constexpr double levelThresholdDb = -30.0, levelRatio = 4.0, levelMakeupDb = 7.0;
    constexpr double levelRmsTime = 0.01, levelAttackTime = 0.005, levelReleaseTime = 0.15;
    constexpr double referencePeak = 0.15;             // picco tipico dopo il livellatore (per il pareggio di DRIVE)
    constexpr double maxDriveDb = 36.0;                // DRIVE 10

    // porta d'ingresso (rumore, fruscio del walkie) ed espansore
    constexpr double envAttackTime = 0.001, envReleaseTime = 0.04;
    constexpr double gateOpenDb = -42.0, gateCloseDb = -48.0, gateHoldTime = 0.08;
    constexpr double squelchAttackTime = 0.005, squelchReleaseTime = 0.12;
    constexpr double expanderThresholdDb = -45.0, expanderFloorDb = -40.0;   // 3:1 sotto la soglia
    constexpr double minPhraseTime = 0.25, burstTime = 0.11, burstFadeTime = 0.02;

    constexpr double maxHiss = 0.04;                   // NOISE 10, prima dell'altoparlante
    constexpr double maxBurst = 0.12;
    constexpr double cracklesPerSecond = 25.0;         // NOISE 10, modo Radio
    constexpr int filterUpdateInterval = 32;

    inline double onePole (double tau, double rate) noexcept   { return 1.0 - std::exp (-1.0 / (tau * rate)); }
    inline double powerDb (double p) noexcept                   { return 10.0 * std::log10 (p + 1e-20); }

    double clipSample (int type, double u) noexcept
    {
        switch (type)
        {
            case 1:  { constexpr double bias = 0.35; return std::tanh (u + bias) - std::tanh (bias); }
            case 2:  { const double u2 = u * u, u4 = u2 * u2; return u / std::pow (1.0 + u4 * u4, 0.125); }
            default: return std::tanh (u);
        }
    }

    /** mu-law a 8 bit (G.711, in forma continua): il rumore di quantizzazione segue la voce, zero resta zero. */
    double muLaw8 (double y) noexcept
    {
        const double a = jlimit (0.0, 1.0, std::abs (y));
        const double c = std::log1p (255.0 * a) / std::log (256.0);
        const double q = std::round (c * 127.0) / 127.0;
        const double back = (std::pow (256.0, q) - 1.0) / 255.0;
        return y < 0.0 ? -back : back;
    }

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

    constexpr Coeffs passThrough { 1, 0, 0, 1, 0, 0 };

    // Butterworth del 4° ordine = due sezioni con Q 0,541 e 1,307; del 2° = una con Q 0,707
    constexpr double butterworth4[2] { 0.5411961, 1.3065630 };
}

LoFiVoice::Info LoFiVoice::getInfo()
{
    Info i;
    i.identifier = "ChainRig Lo-Fi Voice";
    i.name = "Megaphone";
    // niente "distort", "drive", "filter", "speaker", "amp": il posto resta FX (un effetto per la voce)
    i.descriptiveName = "Lo-fi voice: megaphone, radio, telephone and walkie-talkie (built-in)";
    i.category = "Voice";
    i.menuCategory = "Voice";
    i.uniqueId = 0x4d475031;   // "MGP1"
    i.oversamplingOrder = 2;   // 4x: con 2x il taglio duro del Walkie ripiegava a -51 dB (DRIVE 10, -6 dBFS)

    i.look.enclosureTop = Colour (0xfff2c230);       // giallo da protezione civile
    i.look.enclosureBottom = Colour (0xffd29a12);
    i.look.ink = Colour (0xff1b1a17);
    i.look.knob = Colour (0xff1b1a17);
    i.look.pointer = Colour (0xfff2c230);
    i.look.led = Colour (0xffff3b2f);
    i.look.subtitle = String::fromUTF8 ("RADIO · PHONE · WALKIE");
    i.look.emblem = Artwork::bullhorn();
    i.look.wear = 0.35f;
    i.look.knobRows = { 3, 3 };
    return i;
}

LoFiVoice::LoFiVoice() : PedalProcessor (getInfo())
{
    drive = addKnob ("drive", "Drive", 5.0f);
    tone  = addKnob ("tone",  "Tone",  5.0f);
    band  = addKnob ("band",  "Band",  5.0f);
    noise = addKnob ("noise", "Noise", 2.0f);
    mix   = addKnob ("mix",   "Mix",   10.0f);
    level = addKnob ("level", "Level", 5.0f);
    mode  = addSelector ("mode", "Mode", { "Megaphone", "Radio", "Telephone", "Walkie" }, 0);   // nuovi modi solo in fondo
}

//==============================================================================
// Preset di fabbrica. MODE: 0 Megaphone, 1 Radio, 2 Telephone, 3 Walkie. TONE e BAND 5 = la banda del modo.
const std::vector<PedalProcessor::FactoryPreset>& LoFiVoice::getFactoryPresets() const
{
    static const std::vector<FactoryPreset> presets
    {
        { "Bullhorn",        { { "mode", 0 } } },
        { "Blown Megaphone", { { "mode", 0 }, { "drive", 8.5f }, { "tone", 5.5f }, { "noise", 0 } } },
        { "Half Megaphone",  { { "mode", 0 }, { "drive", 6 }, { "mix", 5 }, { "noise", 0 } } },
        { "AM Radio",        { { "mode", 1 }, { "drive", 4 }, { "noise", 3 } } },
        { "Distant Radio",   { { "mode", 1 }, { "drive", 3 }, { "band", 3 }, { "tone", 4.5f }, { "noise", 5 } } },
        { "Bedroom Lo-Fi",   { { "mode", 1 }, { "drive", 2 }, { "band", 8 }, { "tone", 4 }, { "noise", 2 }, { "mix", 7 } } },
        { "Phone Call",      { { "mode", 2 }, { "drive", 3 }, { "noise", 1 } } },
        { "Walkie-Talkie",   { { "mode", 3 }, { "drive", 7 }, { "noise", 4 } } },
    };
    return presets;
}

double LoFiVoice::nextRandom() noexcept
{
    // xorshift64*: stesso seme a ogni prepareToPlay, uscita uguale qualunque sia la misura dei blocchi
    randomState ^= randomState >> 12;
    randomState ^= randomState << 25;
    randomState ^= randomState >> 27;
    const auto r = randomState * 0x2545F4914F6CDD1Dull;
    return (double) (r >> 11) * (2.0 / 9007199254740992.0) - 1.0;
}

void LoFiVoice::prepareCircuit (double rate)
{
    sampleRate = rate;
    for (auto [s, p] : { std::pair { &driveS, drive }, std::pair { &toneS, tone }, std::pair { &bandS, band },
                         std::pair { &noiseS, noise }, std::pair { &mixS, mix }, std::pair { &levelS, level } })
    {
        s->reset (rate, 0.05);
        s->setCurrentAndTargetValue (p->get());
    }

    levelPowerCoeff = onePole (levelRmsTime, rate);
    levelAttack = onePole (levelAttackTime, rate);
    levelRelease = onePole (levelReleaseTime, rate);
    envAttack = onePole (envAttackTime, rate);
    envRelease = onePole (envReleaseTime, rate);
    squelchAttack = onePole (squelchAttackTime, rate);
    squelchRelease = onePole (squelchReleaseTime, rate);
    holdSamples = roundToInt (gateHoldTime * rate);
    minPhraseSamples = roundToInt (minPhraseTime * rate);
    burstLength = roundToInt (burstTime * rate);
    burstFade = jmax (1, roundToInt (burstFadeTime * rate));
    crackleChance = cracklesPerSecond / rate;

    horn.assign ((size_t) (roundToInt (0.002 * rate) + 4), 0.0f);
    hornWrite = 0;

    for (auto* f : { &preHigh[0], &preHigh[1], &preLow[0], &preLow[1], &colour[0], &colour[1], &postHigh, &postLow[0], &postLow[1] })
        f->reset();

    currentMode = -1;
    updateFilters (roundToInt (mode->get()));
    untilFilterUpdate = filterUpdateInterval;
    filtersWereMoving = false;

    levelPower = levelReduction = envelope = squelch = 0.0;
    gateOpen = false;
    gateHold = gateOpenFor = burstLeft = 0;
    randomState = 0x1f3a5c7e9b2d4861ull;
    maxReduction = 0.0;
    bursts = 0;
}

void LoFiVoice::updateFilters (int m)
{
    const auto& s = shapes[jlimit (0, (int) numModes - 1, m)];
    const double centre = s.centreHz * std::pow (2.0, (toneS.getCurrentValue() - 5.0) / 5.0);    // ±1 ottava
    const double width = s.widthOct * std::pow (2.0, (bandS.getCurrentValue() - 5.0) / 5.0);     // metà … doppia
    const double nyquistGuard = 0.45 * sampleRate;
    const double lowHz = jlimit (40.0, 4000.0, centre / std::pow (2.0, width / 2.0));
    const double highHz = jlimit (600.0, jmin (16000.0, nyquistGuard), centre * std::pow (2.0, width / 2.0));

    for (int k = 0; k < 2; ++k)
    {
        const double qh = s.highSections == 2 ? butterworth4[k] : MathConstants<double>::sqrt2 / 2.0;
        const double ql = s.lowSections == 2 ? butterworth4[k] : MathConstants<double>::sqrt2 / 2.0;
        assign (preHigh[k], k < s.highSections ? highPassCoeffs (lowHz, qh, sampleRate) : passThrough);
        assign (preLow[k], k < s.lowSections ? lowPassCoeffs (highHz, ql, sampleRate) : passThrough);
    }

    // le risonanze seguono TONE
    const double shift = centre / s.centreHz;
    assign (colour[0], peak (jmin (nyquistGuard, s.peak1Hz * shift), s.peak1Q, s.peak1Db, sampleRate));
    assign (colour[1], peak (jmin (nyquistGuard, s.peak2Hz * shift), s.peak2Q, s.peak2Db, sampleRate));

    // l'altoparlante piccolo dopo la saturazione: toglie le armoniche alte e il continuo
    assign (postHigh, highPassCoeffs (0.7 * lowHz, MathConstants<double>::sqrt2 / 2.0, sampleRate));
    const double postHz = jmin (nyquistGuard, 1.25 * highHz);
    for (int k = 0; k < 2; ++k)
        assign (postLow[k], lowPassCoeffs (postHz, butterworth4[k], sampleRate));

    hornDelay = s.hornMs * 0.001 * sampleRate / shift;
    currentMode = m;
}

void LoFiVoice::processCircuit (float* samples, int n)
{
    const int m = jlimit (0, (int) numModes - 1, roundToInt (mode->get()));
    if (m != currentMode)
        updateFilters (m);
    const auto& s = shapes[m];

    driveS.setTargetValue (drive->get());
    toneS.setTargetValue (tone->get());
    bandS.setTargetValue (band->get());
    noiseS.setTargetValue (noise->get());
    mixS.setTargetValue (mix->get());
    levelS.setTargetValue (level->get());

    const double levelSlope = 1.0 - 1.0 / levelRatio;
    const double expanderThreshold = Decibels::decibelsToGain (expanderThresholdDb);
    const double expanderFloor = Decibels::decibelsToGain (expanderFloorDb);
    const double openLevel = Decibels::decibelsToGain (gateOpenDb), closeLevel = Decibels::decibelsToGain (gateCloseDb);
    const int hornSize = (int) horn.size();

    for (int i = 0; i < n; ++i)
    {
        if (--untilFilterUpdate <= 0)
        {
            const bool moving = toneS.isSmoothing() || bandS.isSmoothing();
            if (moving || filtersWereMoving)
                updateFilters (m);
            filtersWereMoving = moving;
            untilFilterUpdate = filterUpdateInterval;
        }
        toneS.getNextValue();
        bandS.getNextValue();

        const double dry = samples[i];

        // porta d'ingresso: inviluppo di picco, isteresi e tenuta
        const double a = std::abs (dry);
        envelope += (a > envelope ? envAttack : envRelease) * (a - envelope);
        if (envelope > openLevel)
        {
            gateOpen = true;
            gateHold = holdSamples;
        }
        else if (gateOpen && envelope < closeLevel && --gateHold <= 0)
        {
            gateOpen = false;
            if (s.squelchBurst && gateOpenFor >= minPhraseSamples)
            {
                burstLeft = burstLength;
                ++bursts;
            }
        }
        gateOpenFor = gateOpen ? gateOpenFor + 1 : 0;
        squelch += (gateOpen ? squelchAttack : squelchRelease) * ((gateOpen ? 1.0 : 0.0) - squelch);
        if (! gateOpen && squelch < 1e-5)
            squelch = 0.0;

        // livellatore
        levelPower += levelPowerCoeff * (dry * dry - levelPower);
        const double over = powerDb (levelPower) - levelThresholdDb;
        const double target = over > 0.0 ? levelSlope * over : 0.0;
        levelReduction += (target > levelReduction ? levelAttack : levelRelease) * (target - levelReduction);
        maxReduction = jmax (maxReduction, levelReduction);
        double x = dry * Decibels::decibelsToGain (levelMakeupDb - levelReduction, -200.0);

        // banda e colore
        x = preLow[1].process (preLow[0].process (preHigh[1].process (preHigh[0].process (x))));
        x = colour[1].process (colour[0].process (x));

        // tromba: pettine con retroazione (interpolazione lineare)
        if (s.hornMs > 0.0)
        {
            const double readPos = (double) hornWrite - hornDelay;
            const double floorPos = std::floor (readPos);
            const double frac = readPos - floorPos;
            int r0 = (int) floorPos % hornSize;
            if (r0 < 0) r0 += hornSize;
            const int r1 = (r0 + 1) % hornSize;
            const double delayed = horn[(size_t) r0] + frac * (horn[(size_t) r1] - horn[(size_t) r0]);
            x = x + s.hornFeedback * delayed;
            horn[(size_t) hornWrite] = (float) x;
            hornWrite = (hornWrite + 1) % hornSize;
        }

        // DRIVE, con il pareggio sul picco di riferimento
        const double g = Decibels::decibelsToGain (maxDriveDb * driveS.getNextValue() / 10.0);
        const double compensation = referencePeak / std::abs (clipSample (s.clip, g * referencePeak));
        x = clipSample (s.clip, g * x) * compensation;
        if (s.muLaw)
            x = muLaw8 (x);

        // espansore 3:1 sotto -45 dBFS d'ingresso: la stanza e il ritorno dei monitor nelle pause (non il rumore
        // dell'effetto, che ha la sua porta)
        const double below = envelope / expanderThreshold;
        x *= below < 1.0 ? jmax (expanderFloor, below * below) : 1.0;

        // rumore: solo mentre si canta (porta), più il fruscio del walkie a fine frase
        const double nk = noiseS.getNextValue() / 10.0;
        if (nk > 0.0 && (squelch > 0.0 || burstLeft > 0))
        {
            double hiss = maxHiss * nk * nk * squelch;
            if (burstLeft > 0)
            {
                hiss += maxBurst * std::sqrt (nk) * jmin (1.0, (double) burstLeft / burstFade);
                --burstLeft;
            }
            double extra = hiss * nextRandom();
            if (s.crackle && squelch > 0.0 && (nextRandom() * 0.5 + 0.5) < crackleChance * nk)
                extra += 0.5 * nk * squelch * nextRandom();
            x += extra;
        }
        else if (burstLeft > 0)
        {
            --burstLeft;
        }

        // altoparlante
        x = postLow[1].process (postLow[0].process (postHigh.process (x)));

        x *= Decibels::decibelsToGain (s.makeupDb);

        const double mk = mixS.getNextValue() / 10.0;
        const double out = mk * x + (1.0 - mk) * dry;
        samples[i] = (float) (out * Decibels::decibelsToGain (12.0 * (levelS.getNextValue() - 5.0) / 5.0));
    }
}

String LoFiVoice::getDiagnostics() const
{
    return "livellatore: riduzione massima " + String (maxReduction, 1) + " dB; frusci a fine frase: " + String (bursts);
}
