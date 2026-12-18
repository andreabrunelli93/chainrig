#include "SpectralFreeze.h"

using namespace juce;

namespace
{
    constexpr double captureSeconds = 0.085;   // finestra di cattura (4096 a 44,1/48 kHz, 8192 a 96)
    constexpr double skipSeconds = 0.025;      // la plettrata resta fuori dalla finestra
    constexpr double strumSeconds = 0.2;       // una pennata sposta la cattura al massimo di tanto
    constexpr double minOnsetGap = 0.03;
    constexpr double mergeCents = 25.0;        // picchi più vicini: uno solo (battimenti lenti = "rotary")
    constexpr double matchCents = 30.0;        // stessa parziale tra una cattura e la successiva
    constexpr double toneHz = 4000.0;          // acuti morbidi del pad
    constexpr double topHz = 12000.0;   // sopra non serve a un pad
    constexpr double doubleTapSeconds = 0.4;
    constexpr float fluxDelta = 0.0087f;       // soglia minima del flusso (media per bin)
    constexpr double specLowHz = 55.0;         // spettri logaritmici per il GLISS: 840 bin da 10 cent

    double centsBetween (double a, double b)   { return 1200.0 * std::log2 (a / b); }
    float knobGain (float k)                   { const float g = k / 7.0f; return g * g; }   // 7 = unità

    std::vector<std::pair<int64, int64>> labIntervals (const char* variable, double rate)
    {
        std::vector<std::pair<int64, int64>> result;
        for (const auto& part : StringArray::fromTokens (SystemStats::getEnvironmentVariable (variable, {}), ",", {}))
            if (part.contains ("-"))
                result.push_back ({ (int64) (part.upToFirstOccurrenceOf ("-", false, false).getDoubleValue() * rate),
                                    (int64) (part.fromFirstOccurrenceOf ("-", false, false).getDoubleValue() * rate) });
        return result;
    }

    // Auto: tempo di decadimento (T60) da SPEED; da 9,8 in su infinito (il suono resta fino alla nota dopo)
    double autoT60 (float k)              { return k >= 9.8f ? -1.0 : 0.25 * std::pow (100.0, k / 10.0); }
    double momentaryAttack (float k)      { return 0.005 * std::pow (300.0, k / 10.0); }   // 5 ms … 1,5 s
    double momentaryRelease (float k)     { return 1.6 * momentaryAttack (k) + 0.05; }      // sempre più lungo
    double glissSeconds (float k)         { return k <= 0.05f ? 0.0 : 0.05 * std::pow (40.0, k / 10.0); }   // fino a 2 s
}

const StringArray& SpectralFreeze::modeNames()
{
    static const StringArray names { "Latch", "Momentary", "Auto" };   // nuovi solo in fondo: i preset salvano l'indice
    return names;
}

SpectralFreeze::Info SpectralFreeze::getInfo()
{
    Info i;
    i.identifier = "ChainRig Spectral Freeze";
    i.name = "Spectral Freeze";   // nome scelto dall'utente
    // niente "delay", "reverb", "filter", "sample" (contiene "amp"), "modulat": il posto deve risultare FX
    i.descriptiveName = "Freeze pedal: follows the guitar and holds each note or chord as a synth pad (built-in)";
    i.category = "Synth";
    i.menuCategory = "Synth";
    i.uniqueId = 0x46525a31;   // "FRZ1"
    i.oversamplingOrder = 0;   // gli oscillatori sono sotto Nyquist per costruzione

    // blu notte, scritte e disegno azzurro ghiaccio
    i.look.enclosureTop = Colour (0xff1d2a44);
    i.look.enclosureBottom = Colour (0xff121a2c);
    i.look.ink = Colour (0xffbfe6f5);
    i.look.knob = Colour (0xffe8f3f8);
    i.look.pointer = Colour (0xff1d2a44);
    i.look.led = Colour (0xff6fd8ff);
    i.look.brushed = false;
    i.look.subtitle = "INFINITE SUSTAIN";
    i.look.emblem = Artwork::frozenNote();
    i.look.wear = 0.1f;
    i.look.knobRows = { 3, 2 };
    return i;
}

SpectralFreeze::SpectralFreeze() : PedalProcessor (getInfo())
{
    speed  = addKnob ("speed",  "Speed",  7.0f);
    gliss  = addKnob ("gliss",  "Gliss",  0.0f);
    sens   = addKnob ("sens",   "Sens",   5.0f);
    dry    = addKnob ("dry",    "Dry",    7.0f);
    effect = addKnob ("effect", "Effect", 6.0f);
    mode   = addSelector ("mode", "Mode", modeNames(), autoMode);
}

const std::vector<PedalProcessor::FactoryPreset>& SpectralFreeze::getFactoryPresets() const
{
    static const std::vector<FactoryPreset> presets
    {
        // le predefinite: segue la chitarra, ogni accordo resta ~6 s sotto quello che suoni
        { "Ambient Pad",      {} },
        // il pad non si spegne finché non arriva la nota dopo
        { "Endless Pad",      { { "speed", 10 } } },
        // il pad scivola da un accordo all'altro
        { "Glide Pad",        { { "speed", 8 }, { "gliss", 6 } } },
        // solo il pad, senza la chitarra: un synth che suona quello che suoni
        { "Pad Only",         { { "speed", 10 }, { "dry", 0 }, { "effect", 7 } } },
        // portamento tra le note singole, senza asciutto
        { "Portamento Lead",  { { "speed", 9 }, { "gliss", 4 }, { "dry", 0 }, { "effect", 7 } } },
        // code corte: ogni nota lascia un alone breve
        { "Staccato Bloom",   { { "speed", 1.5f }, { "effect", 7 } } },
        // ogni pressione aggiunge uno strato
        { "Latch Layers",     { { "mode", latch }, { "speed", 7 } } },
        // tieni premuto per far crescere il suono, rilascia e sfuma
        { "Momentary Swell",  { { "mode", momentary }, { "speed", 6 } } },
    };
    return presets;
}

double SpectralFreeze::coefFor (double seconds) const
{
    // un polo ogni `sub` campioni, ~95% del cammino in `seconds`
    return std::exp (-(double) sub / (jmax (0.002, seconds) / 3.0 * sampleRate));
}

void SpectralFreeze::prepareCircuit (double rate)
{
    sampleRate = rate;
    now = 0;

    N = nextPowerOfTwo ((int) std::ceil (captureSeconds * rate));
    fftOrder = roundToInt (std::log2 ((double) N));
    h = N / 8;
    captureFft = std::make_unique<dsp::FFT> (fftOrder);
    window.resize ((size_t) N);
    windowSum = 0.0;
    for (int i = 0; i < N; ++i)
    {
        window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (MathConstants<double>::twoPi * i / N));
        windowSum += window[(size_t) i];
    }
    bufA.assign ((size_t) (2 * N), 0.0f);
    bufB.assign ((size_t) (2 * N), 0.0f);
    magB.assign ((size_t) (N / 2 + 1), 0.0f);
    omegaB.assign ((size_t) (N / 2 + 1), 0.0f);
    peakList.clear();
    peakList.reserve ((size_t) (N / 2));

    own.assign ((size_t) nextPowerOfTwo (2 * N), 0.0f);
    ownMask = (int) own.size() - 1;

    onN = N / 2;
    onOrder = fftOrder - 1;
    onHop = onN / 8;
    onsetFft = std::make_unique<dsp::FFT> (onOrder);
    onWindow.resize ((size_t) onN);
    onWindowSum = 0.0;
    for (int i = 0; i < onN; ++i)
    {
        onWindow[(size_t) i] = (float) (0.5 - 0.5 * std::cos (MathConstants<double>::twoPi * i / onN));
        onWindowSum += onWindow[(size_t) i];
    }
    onBuf.assign ((size_t) (2 * onN), 0.0f);
    kMin = jmax (2, roundToInt (60.0 * onN / rate));
    kMax = jmin (onN / 2 - 2, (int) (5000.0 * onN / rate));
    logPrev1.assign ((size_t) (kMax + 2), 0.0f);
    logPrev2.assign ((size_t) (kMax + 2), 0.0f);
    key.assign ((size_t) nextPowerOfTwo (2 * onN), 0.0f);
    keyMask = (int) key.size() - 1;

    fluxes.fill (0.0f);
    fluxCount = 0;
    flux1 = flux2 = 0.0f;
    level1 = -200.0f;
    lastOnset = -1000000;
    pending = false;
    count = 0;
    wet.fill (0.0f);

    dryGain.reset (rate, 0.03);
    wetGain.reset (rate, 0.03);
    dryGain.setCurrentAndTargetValue (knobGain (dry->get()));
    wetGain.setCurrentAndTargetValue (knobGain (effect->get()));

    // prove: CHAINRIG_LAB_HOLD="0.5-1.2,2-3" = pedale HOLD premuto in quegli intervalli (secondi)
    labHold = labIntervals ("CHAINRIG_LAB_HOLD", rate);
    const int hs = labHold.empty() ? holdState.load (std::memory_order_relaxed) : 1;
    holdAttached = hs > 0;
    held = false;
    lastPress = -1000000;
    frozen = false;
    armed = false;
    inBypass = false;
    wasBypassed = ! holdAttached;   // un pedale normale (o il plugin) parte come appena acceso
    on = ! holdAttached || roundToInt (mode->get()) == autoMode;

    lastSerial = 0;
    keyCursor = 0;
    onsets = captures = maxActive = keyedBlocks = blocks = 0;
    partialSum = 0.0f;
}

//==============================================================================
const float* SpectralFreeze::keyFor (int n)
{
    // l'ingresso pulito della catena, se c'è un blocco nuovo e copre questi campioni (come il Noise Gate)
    const auto& block = InputKey::blocks[(size_t) getInputKeySource()];
    const auto serial = block.serial.load (std::memory_order_acquire);
    if (serial != lastSerial)
    {
        lastSerial = serial;
        keyCursor = 0;
    }
    const float* k = nullptr;
    if (serial != 0 && keyCursor + n <= block.size)
        k = block.samples.data() + keyCursor;
    keyCursor += n;
    return k;
}

void SpectralFreeze::readHold()
{
    int hs = holdState.load (std::memory_order_relaxed);
    if (! labHold.empty())
    {
        hs = 1;
        for (auto [from, to] : labHold)
            if (now >= from && now < to)
                hs = 2;
    }

    const bool attached = hs > 0, pressed = hs == 2;
    const int m = roundToInt (mode->get());

    if (attached != holdAttached)
    {
        holdAttached = attached;
        held = false;
        frozen = false;
        if (attached)
            on = m == autoMode;          // sul pedale HOLD: Auto ascolta da solo, gli altri aspettano la pressione
        else
            wasBypassed = true;          // tolto dal pedale HOLD: come appena acceso
    }
    if (! attached)
        return;

    if (pressed && ! held)
    {
        const bool doubleTap = now - lastPress < (int64) (doubleTapSeconds * sampleRate);
        lastPress = now;

        if (m == momentary)
        {
            on = true;
            armed = ! capture();
        }
        else if (on && doubleTap)
        {
            // doppio tocco: spento, il suono sfuma
            on = false;
            frozen = false;
            armed = false;
            releaseAll (0.3);
            lastPress = -1000000;
        }
        else if (m == latch)
        {
            on = true;
            armed = ! capture();
        }
        else if (! on)
        {
            on = true;                    // Auto spento: un tocco lo riaccende
        }
        else
        {
            frozen = true;                // Auto: tenuto premuto = niente note nuove, il suono resta
            pending = false;
        }
    }
    else if (! pressed && held)
    {
        if (m == momentary)
        {
            on = false;
            armed = false;
            releaseAll (momentaryRelease (speed->get()));
        }
        frozen = false;
    }
    held = pressed;
}

//==============================================================================
void SpectralFreeze::analyseOnsetFrame()
{
    double sumSq = 0.0;
    for (int i = 0; i < onN; ++i)
    {
        const float x = key[(size_t) ((now - onN + i) & keyMask)];
        sumSq += (double) x * x;
        onBuf[(size_t) i] = x * onWindow[(size_t) i];
    }
    std::fill (onBuf.begin() + onN, onBuf.end(), 0.0f);
    onsetFft->performFrequencyOnlyForwardTransform (onBuf.data(), true);

    // superflux: logaritmo compresso, confronto con il massimo su 3 bin due frame prima (il vibrato non conta)
    const float scale = (float) (2.0 / onWindowSum);
    float flux = 0.0f;
    for (int k = 0; k <= kMax + 1; ++k)
        onBuf[(size_t) k] = std::log10 (1.0f + 1000.0f * onBuf[(size_t) k] * scale);
    if (fluxCount >= 2)
        for (int k = kMin; k <= kMax; ++k)
        {
            const float ref = jmax (logPrev2[(size_t) k - 1], logPrev2[(size_t) k], logPrev2[(size_t) k + 1]);
            flux += jmax (0.0f, onBuf[(size_t) k] - ref);
        }
    flux /= (float) (kMax - kMin + 1);
    const float level = (float) (10.0 * std::log10 (sumSq / onN + 1e-30));

    fluxes[(size_t) (fluxCount % fluxHistory)] = flux;
    ++fluxCount;
    std::array<float, fluxHistory> sorted = fluxes;
    const int used = jmin (fluxCount, fluxHistory);
    std::nth_element (sorted.begin(), sorted.begin() + used / 2, sorted.begin() + used);
    const float threshold = 1.5f * sorted[(size_t) (used / 2)] + fluxDelta;

    // il frame prima è un attacco se supera la soglia ed è un massimo locale
    const float sensDb = -30.0f - 4.0f * sens->get();
    if (fluxCount >= 4 && flux1 > threshold && flux1 >= flux2 && flux1 >= flux && level1 > sensDb)
    {
        const int64 t = now - onHop;
        if (t - lastOnset > (int64) (minOnsetGap * sampleRate))
        {
            lastOnset = t;
            onset (t);
        }
    }

    std::swap (logPrev2, logPrev1);
    std::copy (onBuf.begin(), onBuf.begin() + kMax + 2, logPrev1.begin());
    flux2 = flux1;
    flux1 = flux;
    level1 = level;
}

void SpectralFreeze::onset (int64 t)
{
    onsets = onsets.load() + 1;
    if (! on)
        return;
    const int m = roundToInt (mode->get());
    if ((m == autoMode && ! frozen) || (m != autoMode && armed))
        schedule (t);
}

void SpectralFreeze::schedule (int64 t)
{
    // la finestra parte dopo la plettrata; un altro attacco prima che si chiuda (pennata) la fa ripartire
    const int64 at = t + (int64) (skipSeconds * sampleRate) + N + h;
    if (! pending)
    {
        pending = true;
        pendingFirst = t;
        captureAt = at;
    }
    else if (t - pendingFirst < (int64) (strumSeconds * sampleRate))
    {
        captureAt = at;
    }
}

//==============================================================================
bool SpectralFreeze::capture()
{
    if (now < (int64) (N + h))
        return false;

    const int64 startA = now - N - h, startB = now - N;
    double sumSq = 0.0;
    for (int i = 0; i < N; ++i)
    {
        const float a = own[(size_t) ((startA + i) & ownMask)], b = own[(size_t) ((startB + i) & ownMask)];
        sumSq += (double) b * b;
        bufA[(size_t) i] = a * window[(size_t) i];
        bufB[(size_t) i] = b * window[(size_t) i];
    }
    const float sensDb = -30.0f - 4.0f * sens->get();
    if (10.0 * std::log10 (sumSq / N + 1e-30) < sensDb - 6.0)
        return false;

    std::fill (bufA.begin() + N, bufA.end(), 0.0f);
    std::fill (bufB.begin() + N, bufB.end(), 0.0f);
    captureFft->performRealOnlyForwardTransform (bufA.data(), true);
    captureFft->performRealOnlyForwardTransform (bufB.data(), true);

    const int K = N / 2;
    const double twoPi = MathConstants<double>::twoPi;
    float peakMag = 0.0f;
    for (int k = 0; k <= K; ++k)
    {
        const std::complex<float> A (bufA[(size_t) (2 * k)], bufA[(size_t) (2 * k + 1)]);
        const std::complex<float> B (bufB[(size_t) (2 * k)], bufB[(size_t) (2 * k + 1)]);
        magB[(size_t) k] = std::abs (B);
        // frequenza vera dalla differenza di fase tra le due finestre
        const double expected = twoPi * k / N;
        double d = (double) std::arg (B) - (double) std::arg (A) - expected * h;
        d -= twoPi * std::floor ((d + MathConstants<double>::pi) / twoPi);
        omegaB[(size_t) k] = (float) (expected + d / h);
        if (k >= 2)
            peakMag = jmax (peakMag, magB[(size_t) k]);
    }

    // picchi: massimi locali sopra -70 dB dal più forte e sopra -100 dBFS
    const int kTop = jmin (K - 2, (int) (topHz * N / sampleRate));
    const float floorMag = jmax (peakMag * 3.16e-4f, (float) (1e-5 * windowSum / 2.0));
    peakList.clear();
    const int kLow = jmax (2, (int) std::ceil (30.0 * N / sampleRate));   // niente sotto 30 Hz (rombo, non nota)
    for (int k = kLow; k < kTop; ++k)
        if (magB[(size_t) k] > magB[(size_t) k - 1] && magB[(size_t) k] >= magB[(size_t) k + 1] && magB[(size_t) k] > floorMag)
            peakList.push_back ({ magB[(size_t) k], k });
    if (peakList.empty())
        return false;
    const auto keep = std::min (peakList.size(), (size_t) maxPartials);
    std::partial_sort (peakList.begin(), peakList.begin() + (long) keep, peakList.end(),
                       [] (const auto& a, const auto& b) { return a.first > b.first; });

    // dal più forte: fonde i picchi entro mergeCents (energia sommata), ammorbidisce gli acuti
    std::array<double, maxPartials> rawOmega {};
    std::array<double, maxPartials> rawEnergy {};
    std::array<double, maxPartials> rawCents {};
    for (size_t p = 0; p < keep; ++p)
    {
        const int k = peakList[p].second;
        const double a = std::log ((double) magB[(size_t) k - 1] + 1e-20), b = std::log ((double) magB[(size_t) k]),
                     g = std::log ((double) magB[(size_t) k + 1] + 1e-20);
        const double den = a - 2.0 * b + g;
        const double offset = std::abs (den) > 1e-12 ? 0.5 * (a - g) / den : 0.0;
        const double amplitude = 2.0 * std::exp (b - 0.25 * (a - g) * offset) / windowSum;
        rawOmega[p] = jlimit (1e-4, MathConstants<double>::pi * 0.98, (double) omegaB[(size_t) k]);
        rawEnergy[p] = amplitude * amplitude;
        rawCents[p] = 1200.0 * std::log2 (rawOmega[p]);
    }
    partialUsed.fill (false);
    int n = 0;
    for (size_t p = 0; p < keep; ++p)
    {
        if (partialUsed[p])
            continue;
        partialUsed[p] = true;
        double energy = rawEnergy[p];
        for (size_t q = p + 1; q < keep; ++q)
            if (! partialUsed[q] && std::abs (rawCents[q] - rawCents[p]) < mergeCents)
            {
                partialUsed[q] = true;
                energy += rawEnergy[q];
            }
        const double hz = rawOmega[p] * sampleRate / twoPi;
        partials[(size_t) n++] = { rawOmega[p], rawCents[p], (float) (std::sqrt (energy) / std::sqrt (1.0 + std::pow (hz / toneHz, 4.0))) };
    }

    captures = captures.load() + 1;
    partialSum = partialSum.load() + (float) n;
    applyCapture (n);
    return true;
}

int SpectralFreeze::estimateShift (int n)
{
    // spettri su scala logaritmica (10 cent per bin, radice dell'ampiezza, un bin di tolleranza per parte)
    specOld.fill (0.0f);
    specNew.fill (0.0f);
    const int bins = (int) specOld.size();
    const double offset = 1200.0 * std::log2 (sampleRate / MathConstants<double>::twoPi / specLowHz);
    const auto binOf = [offset] (double cents) { return roundToInt ((cents + offset) / 10.0); };
    const auto put = [bins] (std::array<float, 840>& spec, int b, float a)
    {
        const float s = std::sqrt (a);
        for (int d = -1; d <= 1; ++d)
            if (b + d >= 0 && b + d < bins)
                spec[(size_t) (b + d)] += d == 0 ? s : 0.5f * s;
    };
    for (int q = 0; q < count; ++q)
        put (specOld, binOf (targetCents[(size_t) q]), jmax (amp[(size_t) q], target[(size_t) q]));
    for (int p = 0; p < n; ++p)
        put (specNew, binOf (partials[(size_t) p].cents), partials[(size_t) p].amp);

    const auto score = [&] (int semitones)
    {
        const int off = 10 * semitones;
        double s = 0.0;
        for (int b = jmax (0, -off); b < jmin (bins, bins - off); ++b)
            s += (double) specOld[(size_t) b] * specNew[(size_t) (b + off)];
        return s;
    };
    const double still = score (0);
    int best = 0;
    double bestScore = still;
    for (int s = -24; s <= 24; ++s)
        if (s != 0)
            if (const double v = score (s); v > bestScore)
            {
                bestScore = v;
                best = s;
            }
    return bestScore > 1.1 * still ? best : 0;   // a parità resta ferma
}

int SpectralFreeze::addOscillator (double w)
{
    int q = count;
    if (count >= maxOsc)
        return -1;
    ++count;
    re[(size_t) q] = 1.0;
    im[(size_t) q] = 0.0;
    omega[(size_t) q] = omegaTarget[(size_t) q] = w;
    targetCents[(size_t) q] = 1200.0 * std::log2 (w);
    rc[(size_t) q] = std::cos (w);
    rs[(size_t) q] = std::sin (w);
    glideLeft[(size_t) q] = 0;
    amp[(size_t) q] = ampPrev[(size_t) q] = target[(size_t) q] = 0.0f;
    return q;
}

void SpectralFreeze::applyCapture (int n)
{
    const int m = roundToInt (mode->get());
    const float k = speed->get();
    double attack = 0.15, release = 0.4, layer = 0.0;
    if (m == autoMode)
    {
        const double t60 = autoT60 (k);
        attack = t60 < 0.0 ? 0.4 : jlimit (0.02, 0.4, t60 / 8.0);
        release = t60 < 0.0 ? 1.2 : jlimit (0.05, 1.2, t60 / 3.0);
    }
    else if (m == momentary)
    {
        attack = momentaryAttack (k);
        release = momentaryRelease (k);
    }
    else
    {
        layer = k / 10.0;   // LAYER: 0 = solo il suono nuovo, 10 = gli strati vecchi restano pieni
    }

    const double glide = glissSeconds (gliss->get());
    const int shift = glide > 0.0 && count > 0 ? estimateShift (n) : 0;
    const double ratio = std::pow (2.0, shift / 12.0);
    const float attackCoef = (float) coefFor (attack), releaseCoef = (float) coefFor (release);

    const auto glideTo = [this] (int q, double to, double seconds)
    {
        if (std::abs (centsBetween (to, omega[(size_t) q])) < 0.01 || seconds <= 0.0)
        {
            omega[(size_t) q] = omegaTarget[(size_t) q] = to;
            targetCents[(size_t) q] = 1200.0 * std::log2 (to);
            rc[(size_t) q] = std::cos (to);
            rs[(size_t) q] = std::sin (to);
            glideLeft[(size_t) q] = 0;
            return;
        }
        const int steps = jmax (1, roundToInt (seconds * sampleRate / sub));
        omegaTarget[(size_t) q] = to;
        targetCents[(size_t) q] = 1200.0 * std::log2 (to);
        glideStep[(size_t) q] = std::pow (to / omega[(size_t) q], 1.0 / steps);
        glideLeft[(size_t) q] = steps;
    };

    std::array<bool, maxOsc> taken {};
    const int existing = count;
    for (int q = 0; q < existing; ++q)
    {
        target[(size_t) q] *= (float) layer;
        coef[(size_t) q] = layer >= 1.0 ? attackCoef : releaseCoef;
    }

    for (int p = 0; p < n; ++p)
    {
        const auto& part = partials[(size_t) p];
        int best = -1;
        double bestCents = matchCents;
        for (int q = 0; q < existing; ++q)
            if (! taken[(size_t) q])
                if (const double c = std::abs (part.cents - targetCents[(size_t) q] - 100.0 * shift); c < bestCents)
                {
                    bestCents = c;
                    best = q;
                }

        if (best >= 0)
        {
            // la stessa parziale: cambia il volume e scivola all'altezza nuova
            taken[(size_t) best] = true;
            const float t = target[(size_t) best];
            target[(size_t) best] = std::sqrt (t * t + part.amp * part.amp);
            coef[(size_t) best] = attackCoef;
            glideTo (best, part.omega, glide > 0.0 ? glide : 0.5 * attack);
            continue;
        }

        int q = addOscillator (shift != 0 ? part.omega / ratio : part.omega);
        if (q < 0)
            continue;   // banco pieno: la parziale si perde (sostituirne una accesa farebbe un click)
        target[(size_t) q] = part.amp;
        coef[(size_t) q] = attackCoef;
        if (q < existing)
            taken[(size_t) q] = true;
        if (shift != 0)
            glideTo (q, part.omega, glide);
    }
}

void SpectralFreeze::releaseAll (double seconds)
{
    const float c = (float) coefFor (seconds);
    for (int q = 0; q < count; ++q)
    {
        target[(size_t) q] = 0.0f;
        coef[(size_t) q] = c;
    }
    pending = false;
}

//==============================================================================
void SpectralFreeze::updateAndRender()
{
    // Auto: il suono cala con il T60 di SPEED, tranne quando il pedale HOLD lo tiene
    if (roundToInt (mode->get()) == autoMode && on && ! frozen)
        if (const double t60 = autoT60 (speed->get()); t60 > 0.0)
        {
            const float d = (float) std::pow (10.0, -3.0 * sub / (t60 * sampleRate));
            for (int q = 0; q < count; ++q)
                target[(size_t) q] *= d;
        }

    for (int q = 0; q < count;)
    {
        const auto i = (size_t) q;
        ampPrev[i] = amp[i];
        amp[i] = target[i] + (amp[i] - target[i]) * coef[i];
        if (target[i] == 0.0f && amp[i] < 1e-7f && ampPrev[i] < 1e-7f)
        {
            // spento: l'ultimo del banco prende il suo posto
            const auto last = (size_t) --count;
            re[i] = re[last]; im[i] = im[last]; rc[i] = rc[last]; rs[i] = rs[last];
            omega[i] = omega[last]; omegaTarget[i] = omegaTarget[last]; targetCents[i] = targetCents[last]; glideStep[i] = glideStep[last];
            glideLeft[i] = glideLeft[last];
            amp[i] = amp[last]; ampPrev[i] = ampPrev[last]; target[i] = target[last]; coef[i] = coef[last];
            continue;
        }
        if (glideLeft[i] > 0)
        {
            omega[i] = --glideLeft[i] == 0 ? omegaTarget[i] : omega[i] * glideStep[i];
            rc[i] = std::cos (omega[i]);
            rs[i] = std::sin (omega[i]);
        }
        ++q;
    }
    maxActive = jmax (maxActive.load(), count);

    // 16 campioni: fasori ruotati, ampiezza in rampa lineare dentro il gruppo
    wet.fill (0.0f);
    for (int q = 0; q < count; ++q)
    {
        const auto i = (size_t) q;
        double r = re[i], m = im[i];
        const double c = rc[i], s = rs[i];
        const float a0 = ampPrev[i], da = (amp[i] - ampPrev[i]) / (float) sub;
        for (int j = 0; j < sub; ++j)
        {
            wet[(size_t) j] += (a0 + da * (float) (j + 1)) * (float) r;
            const double nr = r * c - m * s;
            m = r * s + m * c;
            r = nr;
        }
        const double g = 1.5 - 0.5 * (r * r + m * m);   // il fasore resta lungo 1
        re[i] = r * g;
        im[i] = m * g;
    }
}

//==============================================================================
void SpectralFreeze::run (float* samples, int n, bool bypassed)
{
    blocks = blocks.load() + 1;
    const int m = roundToInt (mode->get());

    if (bypassed)
    {
        if (! inBypass)
        {
            // spento con il pedale: il suono sfuma (Momentary con il suo rilascio)
            inBypass = true;
            on = false;
            armed = false;
            frozen = false;
            releaseAll (m == momentary ? momentaryRelease (speed->get()) : 0.3);
        }
    }
    else
    {
        readHold();
        if (! holdAttached && (inBypass || wasBypassed))
        {
            // acceso: Auto comincia ad ascoltare, Latch e Momentary catturano quello che sta suonando
            // (se non suona niente, la prima nota)
            inBypass = wasBypassed = false;
            on = true;
            frozen = false;
            armed = m != autoMode && ! capture();
        }
    }

    const float* k = keyFor (n);
    if (k != nullptr)
        keyedBlocks = keyedBlocks.load() + 1;
    dryGain.setTargetValue (knobGain (dry->get()));
    wetGain.setTargetValue (knobGain (effect->get()));

    for (int i = 0; i < n; ++i)
    {
        const float x = samples[i];
        own[(size_t) (now & ownMask)] = x;
        key[(size_t) (now & keyMask)] = k != nullptr ? k[i] : x;
        const auto index = (int) (now % sub);
        if (index == 0)
            updateAndRender();
        ++now;

        if (now % onHop == 0)
            analyseOnsetFrame();
        if (pending && now >= captureAt)
        {
            pending = false;
            if (on && m == autoMode && ! frozen)
                capture();
            else if (on && m != autoMode && armed)
                armed = ! capture();
        }

        const float w = wet[(size_t) index] * wetGain.getNextValue();
        const float d = dryGain.getNextValue();
        samples[i] = bypassed ? x + w : x * d + w;
    }
}

void SpectralFreeze::processCircuit (float* samples, int n)
{
    run (samples, n, false);
}

void SpectralFreeze::processBlockBypassed (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    PedalProcessor::processBlockBypassed (buffer, midi);
    if (own.empty() || buffer.getNumChannels() < 1)
        return;

    // spento: l'asciutto passa com'è, si aggiunge solo la coda del suono (e l'analisi continua)
    std::array<float, 512> chunk {};
    for (int start = 0; start < buffer.getNumSamples(); start += (int) chunk.size())
    {
        const int n = jmin ((int) chunk.size(), buffer.getNumSamples() - start);
        const float* in = buffer.getReadPointer (0, start);
        std::copy (in, in + n, chunk.begin());
        run (chunk.data(), n, true);
        for (int c = 1; c < buffer.getNumChannels(); ++c)
        {
            float* out = buffer.getWritePointer (c, start);
            for (int i = 0; i < n; ++i)
                out[i] += chunk[(size_t) i] - in[i];
        }
        std::copy (chunk.begin(), chunk.begin() + n, buffer.getWritePointer (0, start));
    }
}

String SpectralFreeze::getDiagnostics() const
{
    const int c = captures.load();
    return "attacchi " + String (onsets.load()) + ", catture " + String (c)
         + ", parziali per cattura " + String (c > 0 ? partialSum.load() / (float) c : 0.0f, 1)
         + ", oscillatori al massimo " + String (maxActive.load())
         + ", chiave dall'ingresso " + String (100.0 * keyedBlocks.load() / jmax (1, blocks.load()), 0) + "% dei blocchi";
}
