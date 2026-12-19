#include "AcousticPreamp.h"

using namespace juce;

namespace
{
    // Scelte dichiarate (nessun pedale di riferimento): valori tipici di un preamp da palco per acustica.
    constexpr double lowCutMinHz = 20.0, lowCutMaxHz = 300.0;      // 5 = 77 Hz
    constexpr double eqRangeDb = 12.0;                              // BASS, LOW MID, HIGH MID, TREBLE, LEVEL: ±12 dB, 5 = 0
    constexpr double bassHz = 100.0, trebleHz = 8000.0;
    constexpr double lowMidMinHz = 80.0, lowMidMaxHz = 800.0;       // 5 = 253 Hz
    constexpr double highMidMinHz = 600.0, highMidMaxHz = 6000.0;   // 5 = 1,9 kHz
    constexpr double midQ = 1.4;
    constexpr double notchMinHz = 40.0, notchMaxHz = 1000.0, notchQ = 8.0;   // 5 = 200 Hz; Q 8 = circa 1/6 d'ottava a -3 dB

    constexpr double compRatio = 2.5, compKneeDb = 10.0;
    // soglia (RMS a 5 ms) -20 - 4 x COMP: 3 = -32 dBFS … 10 = -60 dBFS; tra 0 e 1 la riduzione entra in
    // proporzione (0 = spento). Prima era -4 x COMP: su un piezo vero registrato a -36 dBFS RMS (picco -19,
    // RMS a 5 ms al 99% -30, massimo -25,5) fino a COMP 7 non comprimeva (0,5 dB)
    constexpr double compThresholdBase = -20.0, compThresholdPerStep = -4.0;
    constexpr double compReferenceDb = -35.0;                       // a -35 dBFS RMS esce allo stesso livello
    constexpr double compRmsTime = 0.005, compAttackTime = 0.01, compReleaseTime = 0.2;

    constexpr double shapeFadeTime = 0.03, notchFadeTime = 0.02, phaseFadeTime = 0.01;
    constexpr int fastUpdateInterval = 4;                           // NOTCH: taglio stretto, niente scalini
    constexpr int eqUpdateInterval = 16;

    inline double knobDb (float knob) noexcept                      { return eqRangeDb * (knob - 5.0) / 5.0; }
    inline double knobLog (float knob, double lo, double hi) noexcept { return lo * std::pow (hi / lo, knob / 10.0); }
    inline double onePole (double tau, double rate) noexcept       { return 1.0 - std::exp (-1.0 / (tau * rate)); }
    inline double powerDb (double p) noexcept                       { return 10.0 * std::log10 (p + 1e-20); }
    inline double cosineFade (double t) noexcept                    { return 0.5 - 0.5 * std::cos (MathConstants<double>::pi * t); }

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

    //==========================================================================
    // Corpo: campane in serie, guadagno in dB al centro a BODY 10 (a BODY b il guadagno è db * b / 10);
    //   le ultime due di ogni forma (piezo = true) sono la correzione del piezo e seguono PIEZO allo stesso modo.
    //   'p' = campana 1 + (g - 1) x passa-banda di Q dato, 'h' = scaffale alto 1 + (g - 1) x passa-alto
    //   del primo ordine. La larghezza resta quella del passa-banda: un taglio è più largo di un picco.
    // Fonti dei modi (frequenze):
    //  - Dreadnought: Gibson Hummingbird, analisi modale di D. Russell (Kettering/Penn State):
    //    103 (respiro: piastre + aria), 188 e 202 (tavola e aria in fase), 231, 262 (0,1), 315 (1,0),
    //    385 (0,2 del fondo), 481 (1,1 del fondo), 749 (1,2 tavola + 1,3 fondo); tolti 59 Hz (flessione,
    //    irradia poco) e 223 Hz (aria ferma). Martin D-28 (Rossing): A0 102, primo modo del corpo 193.
    //  - Classical: Faustino Conde 1964 (Mores, DAGA 2021, letto solo in un riassunto): A0 98, (1,1)
    //    tavola/fondo 200 in fase e 240 in controfase; i modi sopra sono quelli della dreadnought (scelta).
    //  - Jumbo: aria sotto 90 Hz con la fascia inferiore da 16" (Premier Guitar, valore indicativo):
    //    modi della dreadnought x 0,88 (scelta).
    //  - Parlor: aria 110-125 Hz (Premier Guitar, valore indicativo): modi della dreadnought x 1,16 (scelta).
    // Scelte mie, senza misura: tutti i Q e i guadagni, la valle tra aria e tavola (antirisonanza
    // dell'ammettenza del ponte), la correzione del piezo (campana larga sul "quack" a 1-2 kHz e scaffale
    // sugli acuti: il microfono davanti alla buca ne riceve meno). Separata da BODY il 19/12 dopo una
    // ripresa DI di un piezo sotto il ponte già scuro (-8,5 dB per ottava da 1 a 10 kHz): lì la correzione
    // toglieva acuti che non c'erano.
    struct Band { char type; double hz, q, db; bool piezo = false; };

    struct Shape
    {
        const char* name;
        std::vector<Band> bands;
    };

    std::vector<Band> scaledDreadnought (double k, double airDb, double topDb, double piezoHz, double piezoDb,
                                         double shelfHz, double shelfDb)
    {
        return {
            { 'p', 103 * k, 16, airDb },
            { 'p', 150 * k, 3,  -3.0 },
            { 'p', 188 * k, 20, topDb },
            { 'p', 202 * k, 22, topDb - 2.0 },
            { 'p', 231 * k, 24, 2.0 },
            { 'p', 262 * k, 24, 2.5 },
            { 'p', 315 * k, 24, 2.0 },
            { 'p', 385 * k, 24, 1.5 },
            { 'p', 481 * k, 22, 2.0 },
            { 'p', 749 * k, 20, 1.0 },
            { 'p', piezoHz, 0.9, piezoDb, true },
            { 'h', shelfHz, 0, shelfDb, true },
        };
    }

    const std::array<Shape, AcousticPreamp::numShapes>& shapes()
    {
        static const std::array<Shape, AcousticPreamp::numShapes> s {{
            { "Dreadnought", scaledDreadnought (1.0,  8.0, 6.0, 1600.0, -4.0, 6000.0, -4.0) },
            { "Jumbo",       scaledDreadnought (0.88, 9.0, 6.0, 1500.0, -4.0, 6000.0, -4.0) },
            { "Parlor",      scaledDreadnought (1.16, 5.0, 6.0, 1700.0, -3.5, 6500.0, -3.0) },
            { "Classical",   {
                { 'p', 98,  16, 7.0 },
                { 'p', 145, 3,  -3.0 },
                { 'p', 200, 20, 6.0 },
                { 'p', 240, 22, 3.5 },
                { 'p', 315, 24, 1.5 },
                { 'p', 385, 24, 1.0 },
                { 'p', 481, 22, 1.5 },
                { 'p', 749, 20, 0.5 },
                { 'p', 1300, 0.9, -3.0, true },
                { 'h', 5000, 0, -6.0, true },      // corde di nylon e tavola più morbida: meno acuti
            } },
        }};
        return s;
    }

    Rbj::Coeffs bandCoeffs (const Band& b, double rate)
    {
        const double hz = jmin (b.hz, 0.42 * rate);
        return b.type == 'h' ? Rbj::highPass1 (hz, rate) : Rbj::bandPass (hz, b.q, rate);
    }
}

AcousticPreamp::Info AcousticPreamp::getInfo()
{
    Info i;
    i.identifier = "ChainRig Acoustic Preamp";
    i.name = "Acoustic Preamp";
    // la categoria "EQ" viene prima di "amp" in Engine::guessSlotKind: il posto è un EQ. Nel nome
    // descrittivo niente "compress", "room", "speaker", "delay", "drive" (darebbero un altro tipo)
    i.descriptiveName = "Acoustic guitar channel with body resonances, notch, phase and EQ (built-in)";
    i.category = "EQ";
    i.menuCategory = "Acoustic";
    i.uniqueId = 0x41435031;   // "ACP1"
    i.oversamplingOrder = 0;   // filtri e guadagni lenti: niente armoniche da ripiegare

    i.look.enclosureTop = Colour (0xffd8a664);
    i.look.enclosureBottom = Colour (0xffa9713a);
    i.look.brushed = false;
    i.look.ink = Colour (0xff3b2414);
    i.look.knob = Colour (0xff2b1b10);
    i.look.pointer = Colour (0xfff1dfc2);
    i.look.led = Colour (0xff7fd36b);
    i.look.subtitle = "ACOUSTIC CHANNEL";
    i.look.emblem = Artwork::soundholeRosette();
    i.look.knobRows = { 4 };   // BODY NOTCH COMP LEVEL; l'EQ sta nel pannello laterale
    return i;
}

AcousticPreamp::AcousticPreamp() : PedalProcessor (getInfo())
{
    // frontale: quello che si tocca dal vivo
    body      = addKnob ("body",      "Body",       5.0f);
    notchFreq = addKnob ("notch",     "Notch Freq", 5.0f);   // 200 Hz
    comp      = addKnob ("comp",      "Comp",       3.0f);   // soglia -32 dBFS RMS
    level     = addKnob ("level",     "Level",      5.0f);   // 0 dB
    // pannello laterale: l'equalizzatore
    lowCut    = addPanelKnob ("lowcut",   "Low Cut",   5.0f, 0);   // 77 Hz
    bass      = addPanelKnob ("bass",     "Bass",      5.0f, 0);
    lowMid    = addPanelKnob ("lowmid",   "Low Mid",   5.0f, 0);
    lowFreq   = addPanelKnob ("lowfreq",  "Low Freq",  5.0f, 0);   // 253 Hz
    highMid   = addPanelKnob ("highmid",  "High Mid",  5.0f, 1);
    highFreq  = addPanelKnob ("highfreq", "High Freq", 5.0f, 1);   // 1,9 kHz
    treble    = addPanelKnob ("treble",   "Treble",    5.0f, 1);
    piezo     = addPanelKnob ("piezo",    "Piezo",     5.0f, 1);   // correzione del piezo, metà
    shape     = addSelector ("shape", "Shape", { "Dread", "Jumbo", "Parlor", "Nylon" }, 0);
    notchOn   = addSwitch ("notchon", "Notch", false);
    phase     = addSwitch ("phase",   "Phase",    false);
}

int AcousticPreamp::currentShape() const noexcept
{
    return jlimit (0, numShapes - 1, (int) std::lround (shape->get()));
}

void AcousticPreamp::setShape (BodyChain& chain, int shapeIndex) const
{
    const auto& bands = shapes()[(size_t) shapeIndex].bands;
    chain.shape = shapeIndex;
    chain.count = (int) bands.size();
    for (int k = 0; k < chain.count; ++k)
    {
        Rbj::assign (chain.bands[k], bandCoeffs (bands[(size_t) k], sampleRate));
        chain.tenDb[k] = bands[(size_t) k].db;
        chain.piezo[k] = bands[(size_t) k].piezo;
    }
}

void AcousticPreamp::setBodyGains (BodyChain& chain, double bodyKnob, double piezoKnob) noexcept
{
    for (int k = 0; k < chain.count; ++k)
        chain.gainMinusOne[k] = std::pow (10.0, chain.tenDb[k] * (chain.piezo[k] ? piezoKnob : bodyKnob) / 200.0) - 1.0;
}

double AcousticPreamp::bodyMakeupDb (int shapeIndex, double bodyKnob, double piezoKnob) const noexcept
{
    const double x = jlimit (0.0, 10.0, bodyKnob), y = jlimit (0.0, 10.0, piezoKnob);
    const int i = jmin (9, (int) x), j = jmin (9, (int) y);
    const double t = x - i, u = y - j;
    const auto& m = makeupTable[shapeIndex];
    return (m[i][j] * (1.0 - u) + m[i][j + 1] * u) * (1.0 - t) + (m[i + 1][j] * (1.0 - u) + m[i + 1][j + 1] * u) * t;
}

void AcousticPreamp::prepareCircuit (double rate)
{
    sampleRate = rate;
    for (auto [s, p] : { std::pair { &bodyS, body }, std::pair { &piezoS, piezo }, std::pair { &compS, comp }, std::pair { &levelS, level },
                         std::pair { &lowCutS, lowCut }, std::pair { &bassS, bass }, std::pair { &lowMidS, lowMid },
                         std::pair { &lowFreqS, lowFreq }, std::pair { &highMidS, highMid }, std::pair { &highFreqS, highFreq },
                         std::pair { &trebleS, treble }, std::pair { &notchFreqS, notchFreq } })
    {
        s->reset (rate, 0.05);
        s->setCurrentAndTargetValue (p->get());
    }

    compPowerCoeff = onePole (compRmsTime, rate);
    compAttack = onePole (compAttackTime, rate);
    compRelease = onePole (compReleaseTime, rate);
    shapeFadeStep = 1.0 / (shapeFadeTime * rate);
    notchStep = 1.0 / (notchFadeTime * rate);
    phaseStep = 1.0 / (phaseFadeTime * rate);

    // compensazione del livello: media di |H|^2 su una griglia logaritmica 80 Hz - 8 kHz (energia uguale
    // per ottava, come il rumore rosa), per ogni forma e ogni passo intero di BODY e di PIEZO. Le risposte
    // dei passa-banda si calcolano una volta per forma: cambiano solo i guadagni
    {
        constexpr int points = 400;
        std::vector<std::complex<double>> response ((size_t) (maxBodyBands * points));
        for (int s = 0; s < numShapes; ++s)
        {
            BodyChain chain;
            setShape (chain, s);
            for (int k = 0; k < chain.count; ++k)
                for (int p = 0; p < points; ++p)
                    response[(size_t) (k * points + p)] = chain.bands[k].responseAt (80.0 * std::pow (100.0, (p + 0.5) / points), rate);
            for (int b = 0; b <= 10; ++b)
                for (int z = 0; z <= 10; ++z)
                {
                    setBodyGains (chain, (double) b, (double) z);
                    double sum = 0.0;
                    for (int p = 0; p < points; ++p)
                    {
                        double g = 1.0;
                        for (int k = 0; k < chain.count; ++k)
                            g *= std::norm (1.0 + chain.gainMinusOne[k] * response[(size_t) (k * points + p)]);
                        sum += g;
                    }
                    makeupTable[s][b][z] = -powerDb (sum / points);
                }
        }
    }

    for (auto& c : bodyChains)
        c.reset();
    activeChain = 0;
    setShape (bodyChains[0], currentShape());
    setBodyGains (bodyChains[0], bodyS.getCurrentValue(), piezoS.getCurrentValue());
    shapeFade = 1.0;

    for (auto* f : { &highPass, &bassShelf, &lowMidBell, &highMidBell, &trebleShelf, &notchFilter })
        f->reset();
    updateEq();
    updateNotch();
    untilFastUpdate = fastUpdateInterval;
    untilEqUpdate = eqUpdateInterval;

    notchMix = notchOn->isOn() ? 1.0 : 0.0;
    phasePos = phase->isOn() ? 1.0 : 0.0;
    compPower = compReduction = 0.0;
}

void AcousticPreamp::updateEq()
{
    Rbj::assign (highPass, Rbj::highPass (knobLog (lowCutS.getCurrentValue(), lowCutMinHz, lowCutMaxHz),
                                          MathConstants<double>::sqrt2 / 2.0, sampleRate));
    Rbj::assign (bassShelf, Rbj::shelf (false, bassHz, knobDb (bassS.getCurrentValue()), sampleRate));
    Rbj::assign (lowMidBell, Rbj::peak (knobLog (lowFreqS.getCurrentValue(), lowMidMinHz, lowMidMaxHz), midQ,
                                        knobDb (lowMidS.getCurrentValue()), sampleRate));
    Rbj::assign (highMidBell, Rbj::peak (knobLog (highFreqS.getCurrentValue(), highMidMinHz, highMidMaxHz), midQ,
                                         knobDb (highMidS.getCurrentValue()), sampleRate));
    Rbj::assign (trebleShelf, Rbj::shelf (true, jmin (trebleHz, 0.42 * sampleRate), knobDb (trebleS.getCurrentValue()), sampleRate));
}

void AcousticPreamp::updateNotch()
{
    Rbj::assign (notchFilter, Rbj::notch (knobLog (notchFreqS.getCurrentValue(), notchMinHz, notchMaxHz), notchQ, sampleRate));
}

void AcousticPreamp::processCircuit (float* samples, int n)
{
    bodyS.setTargetValue (body->get());
    piezoS.setTargetValue (piezo->get());
    compS.setTargetValue (comp->get());
    levelS.setTargetValue (level->get());
    lowCutS.setTargetValue (lowCut->get());
    bassS.setTargetValue (bass->get());
    lowMidS.setTargetValue (lowMid->get());
    lowFreqS.setTargetValue (lowFreq->get());
    highMidS.setTargetValue (highMid->get());
    highFreqS.setTargetValue (highFreq->get());
    trebleS.setTargetValue (treble->get());
    notchFreqS.setTargetValue (notchFreq->get());
    const int targetShape = currentShape();
    const double notchTarget = notchOn->isOn() ? 1.0 : 0.0;
    const double phaseTarget = phase->isOn() ? 1.0 : 0.0;

    for (int i = 0; i < n; ++i)
    {
        // cambio di forma: la catena nuova parte da ferma e si incrocia con la vecchia (coseno, 30 ms);
        // un altro cambio durante l'incrocio aspetta la fine
        if (shapeFade >= 1.0 && targetShape != bodyChains[activeChain].shape)
        {
            auto& next = bodyChains[1 - activeChain];
            next.reset();
            setShape (next, targetShape);
            setBodyGains (next, bodyS.getCurrentValue(), piezoS.getCurrentValue());
            shapeFade = 0.0;
        }
        const bool fading = shapeFade < 1.0;

        // guadagni del corpo a ogni campione mentre BODY o PIEZO si muovono (ogni 4 si sentirebbero scalini minimi)
        const bool bodyMoving = bodyS.isSmoothing() || piezoS.isSmoothing();
        if (bodyMoving || bodyWasMoving)
        {
            setBodyGains (bodyChains[activeChain], bodyS.getCurrentValue(), piezoS.getCurrentValue());
            if (fading)
                setBodyGains (bodyChains[1 - activeChain], bodyS.getCurrentValue(), piezoS.getCurrentValue());
        }
        bodyWasMoving = bodyMoving;

        if (--untilFastUpdate <= 0)
        {
            const bool moving = notchFreqS.isSmoothing();
            if (moving || fastWereMoving)
                updateNotch();
            fastWereMoving = moving;
            untilFastUpdate = fastUpdateInterval;
        }
        if (--untilEqUpdate <= 0)
        {
            const bool moving = lowCutS.isSmoothing() || bassS.isSmoothing() || lowMidS.isSmoothing() || lowFreqS.isSmoothing()
                                || highMidS.isSmoothing() || highFreqS.isSmoothing() || trebleS.isSmoothing();
            if (moving || eqWereMoving)
                updateEq();
            eqWereMoving = moving;
            untilEqUpdate = eqUpdateInterval;
        }
        const double bodyKnob = bodyS.getNextValue();
        const double piezoKnob = piezoS.getNextValue();
        for (auto* s : { &lowCutS, &bassS, &lowMidS, &lowFreqS, &highMidS, &highFreqS, &trebleS, &notchFreqS })
            s->getNextValue();

        // LOW CUT, poi il corpo con la sua compensazione
        double x = highPass.process (samples[i]);
        {
            auto& cur = bodyChains[activeChain];
            double y = cur.process (x) * Decibels::decibelsToGain (bodyMakeupDb (cur.shape, bodyKnob, piezoKnob), -200.0);
            if (fading)
            {
                auto& next = bodyChains[1 - activeChain];
                const double yNext = next.process (x) * Decibels::decibelsToGain (bodyMakeupDb (next.shape, bodyKnob, piezoKnob), -200.0);
                const double w = cosineFade (shapeFade);
                y = y * (1.0 - w) + yNext * w;
                shapeFade = jmin (1.0, shapeFade + shapeFadeStep);
                if (shapeFade >= 1.0)
                    activeChain = 1 - activeChain;
            }
            x = y;
        }

        // NOTCH: il filtro gira sempre (niente transitori all'accensione), l'interruttore fa una dissolvenza
        {
            const double notched = notchFilter.process (x);
            notchMix += jlimit (-notchStep, notchStep, notchTarget - notchMix);
            const double w = cosineFade (notchMix);
            x = x * (1.0 - w) + notched * w;
        }

        // EQ
        x = trebleShelf.process (highMidBell.process (lowMidBell.process (bassShelf.process (x))));

        // compressore leggero: RMS (5 ms) -> riduzione statica 2,5:1 -> attacco / rilascio sulla riduzione
        const double compKnob = compS.getNextValue();
        const double thresholdDb = compThresholdBase + compThresholdPerStep * compKnob;
        const double amount = jmin (1.0, compKnob);
        compPower += compPowerCoeff * (x * x - compPower);
        const double target = amount * staticReduction (powerDb (compPower), thresholdDb);
        compReduction += (target > compReduction ? compAttack : compRelease) * (target - compReduction);
        x *= Decibels::decibelsToGain (amount * staticReduction (compReferenceDb, thresholdDb) - compReduction, -200.0);
        maxCompReduction = jmax (maxCompReduction, compReduction);

        // LEVEL e PHASE (l'inversione passa da zero in 10 ms con un coseno: niente click)
        phasePos += jlimit (-phaseStep, phaseStep, phaseTarget - phasePos);
        const double polarity = std::cos (MathConstants<double>::pi * phasePos);
        samples[i] = (float) (x * Decibels::decibelsToGain (knobDb (levelS.getNextValue())) * polarity);
    }
}

const std::vector<PedalProcessor::FactoryPreset>& AcousticPreamp::getFactoryPresets() const
{
    // forme: 0 Dreadnought, 1 Jumbo, 2 Parlor, 3 Classical. PIEZO = BODY: lo stesso suono di prima che
    // la correzione del piezo avesse una manopola sua
    static const std::vector<FactoryPreset> presets {
        { "Natural",          { { "body", 5.0f }, { "comp", 3.0f }, { "shape", 0.0f } } },
        { "Stage Safe",       { { "body", 2.5f }, { "piezo", 2.5f }, { "comp", 3.0f }, { "lowcut", 6.5f }, { "bass", 4.0f },
                                { "lowmid", 4.0f }, { "lowfreq", 3.5f }, { "notch", 4.0f }, { "notchon", 1.0f } } },
        { "Strummer",         { { "body", 6.0f }, { "piezo", 6.0f }, { "comp", 5.0f }, { "lowmid", 4.0f }, { "lowfreq", 4.5f },
                                { "highmid", 5.8f }, { "highfreq", 6.0f }, { "treble", 5.8f } } },
        { "Fingerstyle",      { { "body", 6.5f }, { "piezo", 6.5f }, { "comp", 4.0f }, { "shape", 2.0f }, { "highmid", 5.6f },
                                { "highfreq", 5.0f }, { "treble", 5.5f } } },
        { "Big Jumbo",        { { "body", 7.0f }, { "piezo", 7.0f }, { "comp", 3.5f }, { "shape", 1.0f }, { "lowcut", 4.0f },
                                { "bass", 5.5f } } },
        { "Nylon",            { { "body", 6.0f }, { "piezo", 6.0f }, { "comp", 3.0f }, { "shape", 3.0f }, { "lowcut", 4.5f },
                                { "treble", 5.5f } } },
        { "Bright Pick",      { { "body", 4.0f }, { "piezo", 4.0f }, { "comp", 4.5f }, { "lowcut", 6.0f }, { "lowmid", 4.2f },
                                { "lowfreq", 4.0f }, { "highmid", 6.2f }, { "highfreq", 6.5f }, { "treble", 6.5f } } },
        { "Feedback Fighter", { { "body", 1.5f }, { "piezo", 1.5f }, { "comp", 2.0f }, { "lowcut", 7.0f }, { "bass", 3.5f },
                                { "notch", 3.5f }, { "notchon", 1.0f } } },
    };
    return presets;
}

String AcousticPreamp::getPanelGroupName (int group) const
{
    return group == 0 ? "LOW" : "HIGH";
}

String AcousticPreamp::getPanelValueText (const PanelControl& c) const
{
    const auto id = c.parameter->getParameterID();
    const float k = c.parameter->get();
    const auto hz = [] (double f) { return f >= 1000.0 ? String (f / 1000.0, 1) + " kHz" : String (roundToInt (f)) + " Hz"; };
    if (id == "lowcut")   return hz (knobLog (k, lowCutMinHz, lowCutMaxHz));
    if (id == "lowfreq")  return hz (knobLog (k, lowMidMinHz, lowMidMaxHz));
    if (id == "highfreq") return hz (knobLog (k, highMidMinHz, highMidMaxHz));
    if (id == "piezo")
    {
        // quanto toglie la campana del piezo della forma scelta (al centro)
        for (const auto& b : shapes()[(size_t) currentShape()].bands)
            if (b.piezo && b.type == 'p')
                return String::formatted ("%+.1f dB", b.db * k / 10.0);
    }
    return String::formatted ("%+.1f dB", knobDb (k));
}

String AcousticPreamp::getPanelStatus() const
{
    const double f = knobLog (notchFreq->get(), notchMinHz, notchMaxHz);
    // la forma con il nome del selettore (accorciato per lo spazio), come nella finestra e nei preset
    return getSelectors().front().choices[currentShape()].toUpperCase() + String::fromUTF8 ("  ·  NOTCH ")
         + String (roundToInt (f)) + " Hz" + (notchOn->isOn() ? "" : " (off)")
         + (phase->isOn() ? String::fromUTF8 ("  ·  PHASE INVERTED") : String());
}

String AcousticPreamp::getDiagnostics() const
{
    String s;
    for (int k = 0; k < numShapes; ++k)
        s << shapes()[(size_t) k].name << ": compensazione a BODY 5 " << String (makeupTable[k][5][5], 2)
          << " dB, a 10 " << String (makeupTable[k][10][10], 2) << " dB\n";
    s << "compressore: riduzione massima " << String (maxCompReduction, 1) << " dB";
    return s;
}
