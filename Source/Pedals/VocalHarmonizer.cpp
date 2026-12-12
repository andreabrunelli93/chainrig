#include "VocalHarmonizer.h"
#include "InputKey.h"

using namespace juce;

namespace
{
    // Scelte dichiarate (nessun prodotto di riferimento da copiare)
    constexpr double minVoiceHz = 75.0;                 // sotto: non intonato (periodo massimo 13 ms)
    constexpr double voicedHoldS = 0.05;                // brevi consonanti: le armonie continuano
    constexpr double envelopeS = 0.015;                 // entrata e uscita delle voci
    constexpr double maxDelayMs = 60.0, humanMaxCents = 12.0, humanMaxMs = 8.0;
    constexpr double formantMaxSemis = 3.0, detuneMaxCents = 25.0;
    constexpr double baseReadDelay = 4.0;               // campioni: un grano non cade mai prima della lettura
    constexpr double gainSmoothingS = 0.02, delaySmoothingS = 0.05;
    constexpr double chordGateDb = -55.0, chordMinScore = 0.6, chordMargin = 0.03;
    constexpr int chordConfirmHops = 3;
    constexpr double sungHysteresis = 0.3;
    constexpr double minMarkCorrelation = 0.85;
    constexpr int64 seeds[VocalHarmonizer::numVoices] = { 0x48a1c0de, 0x31f2beef, 0x7c03d00d, 0x1e94face };

    const StringArray keyNames { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    const StringArray intervalNames { "Off", "-Oct", "-6th", "-5th", "-4th", "-3rd", "Unison", "+3rd", "+4th", "+5th", "+6th", "+Oct" };
    // gradi della scala per ogni intervallo (le ottave sono ±12 esatti)
    constexpr int intervalSteps[12] = { 0, -7, -5, -4, -3, -2, 0, 2, 3, 4, 5, 7 };
    enum { intervalOff = 0, intervalOctDown = 1, intervalUnison = 6, intervalOctUp = 11 };

    constexpr int scales[5][7] = { { 0, 2, 4, 5, 7, 9, 11 },     // maggiore
                                   { 0, 2, 3, 5, 7, 8, 10 },     // minore naturale
                                   { 0, 2, 3, 5, 7, 9, 10 },     // dorico
                                   { 0, 2, 4, 5, 7, 9, 10 },     // misolidio
                                   { 0, 2, 3, 5, 7, 8, 11 } };   // minore armonica

    // accordi: maggiore, minore, quinta vuota (power chord)
    constexpr int chordShapes[3][3] = { { 0, 4, 7 }, { 0, 3, 7 }, { 0, 7, 7 } };
    constexpr int chordSizes[3] = { 3, 3, 2 };
    const char* const chordSuffix[3] = { "", "m", "5" };

    // Krumhansl-Kessler
    constexpr double majorProfile[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    constexpr double minorProfile[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

    inline int mod12 (int v) noexcept                       { return ((v % 12) + 12) % 12; }
    inline double coeff (double tau, double rate) noexcept  { return 1.0 - std::exp (-1.0 / (tau * rate)); }
    inline double knobGain (float k) noexcept               { return (k / 10.0) * (k / 10.0); }
    inline double bipolar (float k) noexcept                { return (k - 5.0) / 5.0; }   // 0…10 -> -1…1

    String noteName (int midi)  { return keyNames[mod12 (midi)] + String (midi / 12 - 1); }

    void setLowPass (auto& f, double fc, double q, double rate)
    {
        const double w = MathConstants<double>::twoPi * fc / rate, al = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + al;
        f.b0 = f.b2 = (1.0 - c) * 0.5 / a0; f.b1 = (1.0 - c) / a0; f.a1 = -2.0 * c / a0; f.a2 = (1.0 - al) / a0;
        f.z1 = f.z2 = 0.0;
    }

    float hermite (float xm1, float x0, float x1, float x2, float t) noexcept
    {
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    std::vector<std::pair<int64, int64>> labIntervals (const char* variable, double rate)
    {
        std::vector<std::pair<int64, int64>> result;
        for (const auto& part : StringArray::fromTokens (SystemStats::getEnvironmentVariable (variable, {}), ",", {}))
            if (part.contains ("-"))
                result.push_back ({ (int64) (part.upToFirstOccurrenceOf ("-", false, false).getDoubleValue() * rate),
                                    (int64) (part.fromFirstOccurrenceOf ("-", false, false).getDoubleValue() * rate) });
        return result;
    }

    bool inIntervals (const std::vector<std::pair<int64, int64>>& list, int64 t)
    {
        for (auto [from, to] : list)
            if (t >= from && t < to)
                return true;
        return false;
    }
}

//==============================================================================
VocalHarmonizer::Info VocalHarmonizer::getInfo()
{
    Info i;
    i.identifier = "ChainRig Vocal Harmonizer";
    i.name = "Vocal Harmonizer";
    // niente "delay", "eq", "amp", "vibrato", "filter": il tipo del posto deve restare FX
    i.descriptiveName = "Vocal harmonies from the key or the guitar chords, up to four voices (built-in)";
    i.category = "Voice";
    i.menuCategory = "Voice";
    i.uniqueId = 0x48524d31;   // "HRM1"
    i.oversamplingOrder = 0;
    i.stereoOutput = true;

    i.look.enclosureTop = Colour (0xff1d3f73);
    i.look.enclosureBottom = Colour (0xff0f2346);
    i.look.ink = Colour (0xffdce9ff);
    i.look.knob = Colour (0xff10151f);
    i.look.pointer = Colour (0xffdce9ff);
    i.look.led = Colour (0xff4fa3ff);
    i.look.subtitle = "FOUR-VOICE HARMONY";
    i.look.emblem = Artwork::harmonyStack();
    i.look.wear = 0.15f;
    i.look.knobRows = { 4 };   // una fila: sotto c'è posto per il disegno
    return i;
}

VocalHarmonizer::VocalHarmonizer() : PedalProcessor (getInfo())
{
    // ordine fisso (stato e automazione): nuovi comandi solo in fondo
    harmony  = addKnob ("harmony",  "Harmony",  8.0f);   // -3,9 dB su tutte le voci
    dry      = addKnob ("dry",      "Dry",      10.0f);
    tight    = addKnob ("tight",    "Tight",    3.0f);
    humanize = addKnob ("humanize", "Humanize", 3.0f);
    // MODE e LEARN nel pannello, accanto alla riga di stato: quattro pulsanti sul corpo non ci stanno
    mode     = addPanelSelector ("mode", "Harmony from", { "Harmony from the scale", "Harmony from guitar chords" }, 0, -1);
    key      = addSelector ("key", "Key", keyNames, 0);
    scale    = addSelector ("scale", "Scale", { "Major", "Minor", "Dorian", "Mixolyd.", "Harm. min" }, 0);
    learn    = addPanelSelector ("learn", "Learn key", { "Learn the key from the guitar", "Listening to the guitar..." }, 0, -1);   // 1 = ascolta

    constexpr int defaultIntervals[numVoices] = { 7, 9, 0, 0 };           // +3rd, +5th, spente
    constexpr float defaultDetune[numVoices]  = { 5.6f, 4.4f, 5.4f, 4.6f };   // ±3 cent: non a battimento esatto
    constexpr float defaultDelay[numVoices]   = { 0.5f, 1.0f, 0.7f, 1.3f };   // 3-8 ms
    for (int v = 0; v < numVoices; ++v)
    {
        auto& voice = voices[(size_t) v];
        const String p = "v" + String (v + 1) + "_";
        const String n = "V" + String (v + 1) + " ";   // nel DAW i nomi devono essere diversi; il pannello toglie "Vn "
        voice.interval = addPanelSelector (p + "interval", n + "Interval", intervalNames, defaultIntervals[v], v);
        voice.level    = addPanelKnob (p + "level",   n + "Level",   8.0f, v);
        voice.pan      = addPanelKnob (p + "pan",     n + "Pan",     5.0f, v);
        voice.detune   = addPanelKnob (p + "detune",  n + "Detune",  defaultDetune[v], v);
        voice.delay    = addPanelKnob (p + "delay",   n + "Delay",   defaultDelay[v], v);
        voice.formant  = addPanelKnob (p + "formant", n + "Formant", 5.0f, v);
    }
}

void VocalHarmonizer::setStateInformation (const void* data, int size)
{
    PedalProcessor::setStateInformation (data, size);
    learn->set (0.0f);   // un preset salvato durante LEARN non deve ripartire ad ascoltare
    learnWasOn = false;
}

//==============================================================================
void VocalHarmonizer::prepareCircuit (double rate)
{
    sampleRate = rate;
    pitch.prepare (rate, minVoiceHz);
    now = 0;
    sungNote = -1;
    lastVoiced = -1000000;
    activeHoldSamples = voicedHoldS * rate;

    input.assign ((size_t) nextPowerOfTwo ((int) (0.25 * rate)), 0.0f);
    inputLow.assign (input.size(), 0.0f);
    inputHigh.assign (input.size(), 0.0f);
    {
        // Butterworth 2° due volte per banda (Linkwitz-Riley 4°)
        const double w = MathConstants<double>::twoPi * jmin (splitHz, 0.4 * rate) / rate, al = std::sin (w) / (2.0 * MathConstants<double>::sqrt2 * 0.5), c = std::cos (w), a0 = 1.0 + al;
        lowB[0] = lowB[2] = (1.0 - c) * 0.5 / a0; lowB[1] = (1.0 - c) / a0;
        highB[0] = highB[2] = (1.0 + c) * 0.5 / a0; highB[1] = -(1.0 + c) / a0;
        splitA1 = -2.0 * c / a0; splitA2 = (1.0 - al) / a0;
        for (auto& z : lowZ) z[0] = z[1] = 0.0;
        for (auto& z : highZ) z[0] = z[1] = 0.0;
    }
    inputMask = (int) input.size() - 1;
    markCount = markWrite = 0;
    lastMark = -1.0;
    markHoldoff = 0;
    lastMarkPeriod = 0.0;
    lastMarkNoise = 0.0;
    markTotal = 0;

    const double maxPeriod = rate / minVoiceHz;
    clearLag = (int) std::ceil ((maxDelayMs + humanMaxMs + 2.0) * 1e-3 * rate + baseReadDelay) + 8;
    const int accSize = nextPowerOfTwo (clearLag + (int) std::ceil (4.0 * maxPeriod) + 64);
    accMask = accSize - 1;
    for (int v = 0; v < numVoices; ++v)
    {
        auto& voice = voices[(size_t) v];
        voice.acc.assign ((size_t) accSize, 0.0f);
        voice.weight.assign ((size_t) accSize, 0.0f);
        voice.synthNext = 0.0;
        voice.semis = 0.0;
        voice.valid = false;
        voice.env = 0.0;
        voice.gainL = voice.gainR = 0.0;
        voice.delaySmoothed = voice.delay->get() / 10.0 * maxDelayMs * 1e-3 * rate;
        voice.random.setSeed (seeds[v]);
        voice.scatter.setSeed (seeds[v] * 7919 + 13);
        for (int k = 0; k < 2; ++k)
            voice.humanFrom[k] = voice.humanTo[k] = voice.humanNow[k] = 0.0;
        nextHuman (voice);
        voice.grains = 0;
    }
    dryGain = knobGain (dry->get());
    harmonyGain = knobGain (harmony->get());

    frozen = freezeValid = false;
    freeze.assign ((size_t) (2 * (int) std::ceil (2.6 * maxPeriod) + 16), 0.0f);
    labHold = labIntervals ("CHAINRIG_LAB_HOLD", rate);     // solo prove: pedale HOLD premuto
    labLearn = labIntervals ("CHAINRIG_LAB_LEARN", rate);   // solo prove: LEARN acceso

    // chitarra: copia a ~12 kHz per il cromagramma
    guitarDecimation = jmax (1, roundToInt (rate / 12000.0));
    guitarRate = rate / guitarDecimation;
    setLowPass (guitarFilter[0], jmin (2000.0, 0.4 * guitarRate), 0.5412, rate);
    setLowPass (guitarFilter[1], jmin (2000.0, 0.4 * guitarRate), 1.3066, rate);
    guitar.assign ((size_t) fftSize, 0.0f);
    fftBuffer.assign ((size_t) fftSize * 2, 0.0f);
    fftWindow.resize ((size_t) fftSize);
    for (int i = 0; i < fftSize; ++i)
        fftWindow[(size_t) i] = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / (float) fftSize);
    guitarWrite = guitarPhase = 0;
    guitarHopLeft = chromaHop;
    lastGuitarSerial = 0;
    previousRecent = 0.0;
    hopsSinceOnset = 1000;
    for (int c = 0; c < 12; ++c)
        chroma[c] = smoothChroma[c] = learnSum[c] = 0.0;
    chordRoot = chordCandidate = -1;
    chordType = chordCandidateHops = 0;
    learning = false;
    learnFrames = 0;
    shownChord = -1;
    shownSung = -1;
    chordLogCount = 0;
}

//==============================================================================
// Note
int VocalHarmonizer::nearestScaleNote (double midi) const
{
    const auto& s = scales[jlimit (0, 4, roundToInt (scale->get()))];
    const int root = jlimit (0, 11, roundToInt (key->get()));
    int best = roundToInt (midi);
    double bestDistance = 1e9;
    for (int n = (int) std::floor (midi) - 2; n <= (int) std::ceil (midi) + 2; ++n)
        for (int d : s)
            if (mod12 (n - root) == d)
                if (const double dist = std::abs (midi - n); dist < bestDistance)
                {
                    best = n;
                    bestDistance = dist;
                }
    return best;
}

int VocalHarmonizer::diatonicShift (int note, int steps) const
{
    const auto& s = scales[jlimit (0, 4, roundToInt (scale->get()))];
    const int root = jlimit (0, 11, roundToInt (key->get()));
    const int pc = mod12 (note - root);
    int degree = 0;
    for (int d = 0; d < 7; ++d)
        if (s[d] <= pc)
            degree = d;                       // fuori scala: il grado sotto, poi si somma la differenza
    const int base = note - pc;               // tonica dell'ottava della nota
    const int j = degree + steps;
    const int octaves = j >= 0 ? j / 7 : -((-j + 6) / 7);
    return base + 12 * octaves + s[j - 7 * octaves] + (pc - s[degree]);
}

int VocalHarmonizer::snapToChord (int target, int sung, int direction) const
{
    // il tono dell'accordo più vicino all'intervallo della scala, mai la nota cantata; a pari distanza
    // nel verso dell'intervallo
    const auto& shape = chordShapes[chordType];
    const auto isChordTone = [&] (int n)
    {
        for (int k = 0; k < chordSizes[chordType]; ++k)
            if (mod12 (n - chordRoot) == shape[k])
                return true;
        return false;
    };

    for (int d = 0; d <= 7; ++d)
        for (int side : { direction, -direction })
        {
            const int n = target + side * d;
            if (n != sung && isChordTone (n) && (n - sung) * direction > 0)
                return n;
        }
    return target;
}

void VocalHarmonizer::updateNotes()
{
    if (frozen)
        return;   // HOLD: le voci restano sulle note di quando è stato premuto

    if (! pitch.isVoiced())
    {
        if (pitch.isLongPause())
            sungNote = -1;
        return;
    }

    const double smoothed = pitch.getSmoothedMidi();
    const int candidate = nearestScaleNote (smoothed);
    if (sungNote < 0 || std::abs (smoothed - sungNote) > 1.5 || nearestScaleNote (sungNote) != sungNote
        || (candidate != sungNote && std::abs (smoothed - candidate) < std::abs (smoothed - sungNote) - sungHysteresis))
        sungNote = candidate;
    shownSung.store (sungNote, std::memory_order_relaxed);

    const bool chordMode = roundToInt (mode->get()) == 1 && chordRoot >= 0;
    for (auto& v : voices)
    {
        const int index = jlimit (0, 11, roundToInt (v.interval->get()));
        v.valid = index != intervalOff;
        if (! v.valid)
            continue;

        int target;
        if (index == intervalOctDown)       target = sungNote - 12;
        else if (index == intervalOctUp)    target = sungNote + 12;
        else if (index == intervalUnison)   target = sungNote;
        else
        {
            target = diatonicShift (sungNote, intervalSteps[index]);
            if (chordMode)
                target = snapToChord (target, sungNote, intervalSteps[index] > 0 ? 1 : -1);
        }
        v.semis = target - sungNote;
    }
}

//==============================================================================
// PSOLA
void VocalHarmonizer::writeInput (float x) noexcept
{
    input[(size_t) (now & inputMask)] = x;
    const auto filter = [this] (double y, double (&z)[2][2], const double (&b)[3])
    {
        for (auto& s : z)
        {
            const double out = b[0] * y + s[0];
            s[0] = b[1] * y - splitA1 * out + s[1];
            s[1] = b[2] * y - splitA2 * out;
            y = out;
        }
        return y;
    };
    inputLow[(size_t) (now & inputMask)] = (float) filter (x, lowZ, lowB);
    inputHigh[(size_t) (now & inputMask)] = (float) filter (x, highZ, highB);
}

float VocalHarmonizer::readSplit (double pos, double highOffset) const noexcept
{
    // banda bassa in pos, banda alta (ingresso - bassa) in pos + highOffset
    const auto read = [this] (const std::vector<float>& b, double p)
    {
        const auto i = (int64) std::floor (p);
        const auto t = (float) (p - (double) i);
        const auto v = [&] (int64 k) { return b[(size_t) (k & inputMask)]; };
        return hermite (v (i - 1), v (i), v (i + 1), v (i + 2), t);
    };
    if (highOffset == 0.0)
        return read (input, pos);
    return read (inputLow, pos) + read (inputHigh, pos + highOffset);
}

float VocalHarmonizer::readInput (double pos) const noexcept
{
    const auto i = (int64) std::floor (pos);
    const auto t = (float) (pos - (double) i);
    const auto at = [this] (int64 k) { return input[(size_t) (k & inputMask)]; };
    return hermite (at (i - 1), at (i), at (i + 1), at (i + 2), t);
}

void VocalHarmonizer::updateMarks() noexcept
{
    const double period = pitch.getPeriodSamples();
    if (! pitch.isVoiced() || period <= 0.0)
        return;

    const int length = jmax (8, (int) period);
    const int range = jmax (2, length / 8);

    if (now < markHoldoff)
        return;

    if (lastMark < 0.0 || (double) now - lastMark > 3.0 * period)
    {
        // dopo una pausa: un punto d'appoggio sul picco dell'ultimo periodo completo; il primo marcatore
        // vero è il periodo dopo, se somiglia a questo (due periodi intonati di fila)
        if (now < (int64) (2.0 * period) + 4)
            return;
        int64 best = now - (int64) (2.0 * period);
        float bestValue = -1.0f;
        for (int64 k = best; k < now - (int64) period; ++k)
            if (const float v = std::abs (input[(size_t) (k & inputMask)]); v > bestValue)
            {
                bestValue = v;
                best = k;
            }
        lastMark = (double) best;
        return;
    }
    else
    {
        // il marcatore nuovo è il precedente più il ritardo a cui il periodo nuovo somiglia di più al
        // precedente (correlazione normalizzata su tutto il grano, due periodi: uno che finisce nel rumore
        // non passa la soglia). Il ritardo è frazionario (parabola sui tre punti attorno al massimo):
        // con marcatori interi i grani avevano un errore di fase di ±0,5 campioni tra loro
        const auto oldMark = (int64) std::llround (lastMark);
        const int lagCentre = roundToInt (period);
        if (now < oldMark + lagCentre + range + length + 3)
            return;

        const int64 oldStart = oldMark - length;
        const auto score = [&] (int lag)
        {
            const int64 newStart = oldStart + lag;
            double xy = 0.0, xx = 1e-20, yy = 1e-20;
            for (int k = 0; k < 2 * length; ++k)
            {
                const double a = input[(size_t) ((oldStart + k) & inputMask)], b = input[(size_t) ((newStart + k) & inputMask)];
                xy += a * b; xx += a * a; yy += b * b;
            }
            return xy / std::sqrt (xx * yy);
        };
        double bestScore = -2.0;
        int bestLag = lagCentre;
        for (int lag = lagCentre - range; lag <= lagCentre + range; ++lag)
            if (const double sc = score (lag); sc > bestScore)
            {
                bestScore = sc;
                bestLag = lag;
            }
        // il rilevatore si accorge di una consonante 10-20 ms dopo: un periodo che non somiglia al precedente
        // (rumore) non diventa un marcatore e i grani restano sull'ultima vocale
        if (bestScore < minMarkCorrelation)
        {
            markHoldoff = now + (int64) period;   // si riprova un periodo dopo (non a ogni campione)
            return;
        }
        const double before = score (bestLag - 1), after = score (bestLag + 1);
        const double curvature = before - 2.0 * bestScore + after;
        const double shift = curvature < 0.0 ? jlimit (-0.5, 0.5, 0.5 * (before - after) / curvature) : 0.0;
        // quanto è rumorosa la banda alta di questo periodo: correlazione col precedente al ritardo trovato,
        // 0,5 o più = armoniche (0), 0 o meno = rumore (1). Una vocale sintetica pulita resta a 0
        {
            const int64 newStart = oldStart + bestLag;
            double xy = 0.0, xx = 1e-20, yy = 1e-20;
            for (int k = 0; k < 2 * length; ++k)
            {
                const auto ia = (size_t) ((oldStart + k) & inputMask), ib = (size_t) ((newStart + k) & inputMask);
                const double a = inputHigh[ia], b = inputHigh[ib];
                xy += a * b; xx += a * a; yy += b * b;
            }
            lastMarkNoise = jlimit (0.0, 1.0, 1.0 - 2.0 * xy / std::sqrt (xx * yy));
        }
        lastMark = lastMark + (double) bestLag + shift;
        // il periodo del grano è la distanza misurata tra i due marcatori, non quello del rilevatore: YIN
        // guarda 20 ms e arriva 10-20 ms dopo, e con il vibrato i grani non coincidevano con i periodi veri
        lastMarkPeriod = (double) bestLag + shift;
    }

    marks[(size_t) markWrite] = { lastMark, lastMarkPeriod, lastMarkNoise };
    markWrite = (markWrite + 1) % (int) marks.size();
    markCount = jmin ((int) marks.size(), markCount + 1);
    ++markTotal;
}

const VocalHarmonizer::Mark* VocalHarmonizer::latestMark (double limit) const noexcept
{
    for (int k = 1; k <= markCount; ++k)
    {
        const auto& m = marks[(size_t) ((markWrite - k + (int) marks.size()) % (int) marks.size())];
        if (m.pos <= limit)
            return &m;
    }
    return nullptr;
}

const VocalHarmonizer::Mark* VocalHarmonizer::nearestMark (double target, double limit) const noexcept
{
    const Mark* best = nullptr;
    double bestDistance = 0.0;
    for (int k = 1; k <= markCount; ++k)
    {
        const auto& m = marks[(size_t) ((markWrite - k + (int) marks.size()) % (int) marks.size())];
        if (m.pos > limit)
            continue;
        const double distance = std::abs (m.pos - target);
        if (best != nullptr && distance >= bestDistance)
            break;   // i marcatori vanno indietro nel tempo: da qui si allontanano
        best = &m;
        bestDistance = distance;
    }
    return best;
}

void VocalHarmonizer::captureFreeze() noexcept
{
    freezeValid = false;
    if (markCount == 0 || now - lastVoiced > (int64) activeHoldSamples)
        return;

    const auto& m = marks[(size_t) ((markWrite - 1 + (int) marks.size()) % (int) marks.size())];
    const int half = (int) freeze.size() / 2;
    // il marcatore più recente con il grano intero già scritto
    const auto* usable = latestMark ((double) (now - half + 1));
    const auto& chosen = usable != nullptr ? *usable : m;
    for (int k = -half; k < half; ++k)
        freeze[(size_t) (k + half)] = input[(size_t) ((std::llround (chosen.pos) + k) & inputMask)];
    freezeCentre = half;
    freezePeriod = chosen.period;
    freezeValid = usable != nullptr;
}

void VocalHarmonizer::placeGrain (Voice& v, int index) noexcept
{
    ignoreUnused (index);
    const double formantRatio = std::exp2 (bipolar (v.formant->get()) * formantMaxSemis / 12.0);
    const double tightness = tight->get() / 10.0;
    const double human = humanize->get() / 10.0;

    const auto geometry = [&] (double period, double& ratio, double& spacing, int& half)
    {
        const double grainMidi = 69.0 + 12.0 * std::log2 (sampleRate / period / 440.0);
        const double deviation = jlimit (-1.0, 1.0, grainMidi - (double) sungNote);
        const double semis = v.semis + bipolar (v.detune->get()) * detuneMaxCents / 100.0
                           + v.humanNow[0] * human * humanMaxCents / 100.0 - tightness * deviation;
        ratio = jlimit (0.45, 2.2, std::exp2 (semis / 12.0));
        spacing = period / ratio;
        // grano di due periodi anche verso il basso: con grani più lunghi l'uscita conteneva più periodi
        // dell'originale e restava alla sua altezza (l'ottava sotto usciva all'unisono)
        half = jmax (4, roundToInt (period));
    };
    // verso il basso i grani non si sovrappongono più: stessa energia con un guadagno sqrt(passo/periodo)
    const auto grainGain = [] (double period, double spacing) { return (float) std::sqrt (jmax (1.0, spacing / period)); };

    double ratio = 1.0, spacing = 0.0;
    int half = 0;
    // posizione frazionaria del grano: arrotondata al campione, l'uscita aveva un tremolio di ±0,5 campioni
    // da un grano all'altro (rumore di fase sulle armoniche alte: residuo -24 dB sopra 2 kHz, suono metallico)
    const auto base = (int64) std::floor (v.synthNext);
    const double frac = v.synthNext - (double) base;

    if (frozen)
    {
        geometry (freezePeriod, ratio, spacing, half);
        const double limit = freezeCentre - 3.0;
        const double step = jmin (formantRatio, (limit - 1.0) / half);
        const float g = grainGain (freezePeriod, spacing);
        for (int k = -half + 1; k <= half; ++k)
        {
            const double u = k - frac;
            const float w = 0.5f + 0.5f * std::cos (MathConstants<float>::pi * (float) (u / half));
            const double pos = freezeCentre + u * step;
            const auto i = (int) std::floor (pos);
            const auto t = (float) (pos - i);
            const float x = g * hermite (freeze[(size_t) (i - 1)], freeze[(size_t) i], freeze[(size_t) (i + 1)], freeze[(size_t) (i + 2)], t);
            const auto slot = (size_t) ((base + k) & accMask);
            v.acc[slot] += w * x;
            v.weight[slot] += w;
        }
    }
    else
    {
        // prima con il periodo più recente, poi con quello del marcatore scelto
        geometry (lastMarkPeriod, ratio, spacing, half);
        // il marcatore letto è il più vicino a (centro del grano - analysisLagPeriods periodi): tempo d'analisi
        // e di sintesi avanzano insieme. Con "l'ultimo disponibile" il ritardo scivolava e, con l'altezza che
        // cambia, un periodo ogni tanto veniva ripetuto o saltato (vibrato all'unisono: 20 su 400 grani,
        // residuo -47 dB contro -68 dell'ingresso; ora 1 su 400). Latenza: prima variava tra 2,2 e 4,2
        // periodi a seconda della nota, ora è stabile (treno d'impulsi: uguale a 110 e 440 Hz, +4,5 ms a 220).
        // Un ritardo che parte dal marcatore più recente e cresce solo quando serve è stato provato: con il
        // vibrato cresceva senza fermarsi (133 ms in 2 s)
        const double limit = (double) now - std::ceil (half * formantRatio) - 3.0;
        const auto* m = nearestMark (v.synthNext - analysisLagPeriods * lastMarkPeriod, limit);
        if (m == nullptr)
        {
            v.synthNext += jmax (1.0, spacing);
            return;
        }
        geometry (m->period, ratio, spacing, half);
        const double maxReach = (double) now - m->pos - 3.0;   // dati già scritti dopo il marcatore
        const double step = jmin (formantRatio, maxReach / half);
        const float g = grainGain (m->period, spacing);
        // banda alta (sopra splitHz) spostata a caso, quanto è rumorosa nell'ingresso: un grano ripetuto
        // (armonie verso l'alto) ripeteva anche il respiro, che diventava un ronzio periodico (metallico:
        // su due voci vere la periodicità sopra 3 kHz passava da 0,40-0,49 a 0,55-0,69). Le armoniche
        // pulite (noise ~0) restano allineate. Quanto: misurato perché l'uscita torni alla periodicità
        // dell'ingresso, 0 all'ottava sotto (nessun grano ripetuto), 0,15 ms all'unisono, 0,5 ms da una terza in su
        const double scatterMs = ratio < 1.0 ? 0.3 * jmax (0.0, ratio - 0.5) : 0.15 + 0.35 * jmin (1.0, (ratio - 1.0) / 0.2);
        double scatter = m->noise * scatterMs * 1e-3 * sampleRate * (2.0 * v.scatter.nextDouble() - 1.0);
        scatter = jmin (scatter, maxReach - half * step);

        for (int k = -half + 1; k <= half; ++k)
        {
            const double u = k - frac;
            const float w = 0.5f + 0.5f * std::cos (MathConstants<float>::pi * (float) (u / half));
            const float x = g * readSplit (m->pos + u * step, scatter);
            const auto slot = (size_t) ((base + k) & accMask);
            v.acc[slot] += w * x;
            v.weight[slot] += w;
        }
    }

    v.synthNext += spacing;
    ++v.grains;
}

float VocalHarmonizer::readVoice (const Voice& v, double delaySamples) const noexcept
{
    const double pos = (double) now - baseReadDelay - delaySamples;
    const auto i = (int64) std::floor (pos);
    const auto t = (float) (pos - (double) i);
    const auto norm = [&v, this] (int64 k)
    {
        const auto slot = (size_t) (k & accMask);
        return v.acc[slot] / jmax (1.0f, v.weight[slot]);
    };
    return norm (i) + t * (norm (i + 1) - norm (i));
}

void VocalHarmonizer::nextHuman (Voice& v) noexcept
{
    for (int k = 0; k < 2; ++k)
    {
        v.humanFrom[k] = v.humanNow[k];
        v.humanTo[k] = v.random.nextDouble() * 2.0 - 1.0;
    }
    v.humanLength = jmax ((int64) 1, (int64) ((0.4 + 0.7 * v.random.nextDouble()) * sampleRate));
    v.humanLeft = v.humanLength;
}

//==============================================================================
// Chitarra
void VocalHarmonizer::consumeGuitar (const float* data, int n) noexcept
{
    for (int i = 0; i < n; ++i)
    {
        const double y = guitarFilter[1].process (guitarFilter[0].process (data[i]));
        if (++guitarPhase >= guitarDecimation)
        {
            guitarPhase = 0;
            guitar[(size_t) guitarWrite] = (float) y;
            guitarWrite = (guitarWrite + 1) & (fftSize - 1);
            if (--guitarHopLeft <= 0)
            {
                guitarHopLeft = chromaHop;
                analyseChroma();
            }
        }
    }
}

void VocalHarmonizer::analyseChroma() noexcept
{
    double energy = 0.0, recent = 0.0;
    for (int i = 0; i < fftSize; ++i)
    {
        const float x = guitar[(size_t) ((guitarWrite + i) & (fftSize - 1))];
        energy += (double) x * x;
        if (i >= fftSize - chromaHop)
            recent += (double) x * x;
        fftBuffer[(size_t) i] = x * fftWindow[(size_t) i];
    }
    // pennata nuova (l'ultimo passo +4 dB sul precedente): la media riparte, niente accordo di passaggio
    // fatto con metà del vecchio e metà del nuovo
    const bool onset = recent > 2.5 * previousRecent;
    previousRecent = recent;
    if (onset)
        hopsSinceOnset = 0;
    else
        ++hopsSinceOnset;
    std::fill (fftBuffer.begin() + fftSize, fftBuffer.end(), 0.0f);
    if (10.0 * std::log10 (energy / fftSize + 1e-30) < chordGateDb)
        return;   // chitarra muta: l'accordo resta quello di prima

    fft.performFrequencyOnlyForwardTransform (fftBuffer.data(), true);

    // 60 Hz - 1 kHz: fondamentali e prime armoniche (magnitudine lineare: con la radice le armoniche
    // pesavano troppo e un Do si leggeva Mi minore, la quinta armonica del Do è un Mi, la terza del Mi un Si)
    for (auto& c : chroma)
        c = 0.0;
    const int lo = (int) std::ceil (60.0 * fftSize / guitarRate), hi = jmin (fftSize / 2 - 1, (int) (1000.0 * fftSize / guitarRate));
    for (int k = lo; k <= hi; ++k)
    {
        const double f = k * guitarRate / fftSize;
        const int pc = mod12 (roundToInt (69.0 + 12.0 * std::log2 (f / 440.0)));
        chroma[pc] += (double) fftBuffer[(size_t) k];
    }
    double norm = 0.0;
    for (auto c : chroma)
        norm += c * c;
    norm = std::sqrt (norm) + 1e-20;
    for (int c = 0; c < 12; ++c)
    {
        chroma[c] /= norm;
        smoothChroma[c] = onset ? chroma[c] : smoothChroma[c] + 0.3 * (chroma[c] - smoothChroma[c]);
    }

    if (learning)
    {
        for (int c = 0; c < 12; ++c)
            learnSum[c] += chroma[c];
        ++learnFrames;
        estimateKey();
    }

    // finché la finestra contiene ancora l'accordo di prima della pennata non si decide nulla
    if (hopsSinceOnset == (fftSize * 3 / 4) / chromaHop)
        for (int c = 0; c < 12; ++c)
            smoothChroma[c] = chroma[c];
    if (hopsSinceOnset >= (fftSize * 3 / 4) / chromaHop)
        detectChord();
}

void VocalHarmonizer::detectChord() noexcept
{
    double norm = 0.0;
    for (auto c : smoothChroma)
        norm += c * c;
    norm = std::sqrt (norm) + 1e-20;

    const auto score = [&] (int root, int type)
    {
        double s = 0.0;
        for (int k = 0; k < chordSizes[type]; ++k)
            s += smoothChroma[mod12 (root + chordShapes[type][k])];
        return s / norm / std::sqrt ((double) chordSizes[type]);
    };

    int best = -1;
    double bestScore = chordMinScore;
    for (int root = 0; root < 12; ++root)
        for (int type = 0; type < 3; ++type)
            if (const double s = score (root, type); s > bestScore)
            {
                bestScore = s;
                best = root * 3 + type;
            }

    const int current = chordRoot >= 0 ? chordRoot * 3 + chordType : -1;
    if (best < 0 || best == current)
    {
        chordCandidate = -1;
        return;
    }

    const double currentScore = current >= 0 ? score (chordRoot, chordType) : 0.0;
    if (bestScore < currentScore + chordMargin)
        return;

    chordCandidateHops = best == chordCandidate ? chordCandidateHops + 1 : 1;
    chordCandidate = best;
    if (chordCandidateHops >= chordConfirmHops)
    {
        chordRoot = best / 3;
        chordType = best % 3;
        chordCandidate = -1;
        shownChord.store (best, std::memory_order_relaxed);
        if (chordLogCount < (int) chordLog.size())
            chordLog[(size_t) chordLogCount++] = { (double) now / sampleRate, best };
    }
}

void VocalHarmonizer::estimateKey() noexcept
{
    // Krumhansl-Schmuckler: correlazione del cromagramma sommato con i 24 profili
    double mean = 0.0;
    for (auto c : learnSum)
        mean += c / 12.0;

    double bestR = -2.0, secondR = -2.0;
    int bestKey = -1;
    bool bestMinor = false;
    for (int minor = 0; minor < 2; ++minor)
    {
        const double* profile = minor ? minorProfile : majorProfile;
        double pm = 0.0;
        for (int k = 0; k < 12; ++k)
            pm += profile[k] / 12.0;
        for (int root = 0; root < 12; ++root)
        {
            double xy = 0.0, xx = 0.0, yy = 0.0;
            for (int k = 0; k < 12; ++k)
            {
                const double a = learnSum[mod12 (root + k)] - mean, b = profile[k] - pm;
                xy += a * b; xx += a * a; yy += b * b;
            }
            const double r = xy / std::sqrt (xx * yy + 1e-30);
            if (r > bestR)
            {
                secondR = bestR;
                bestR = r;
                bestKey = root;
                bestMinor = minor == 1;
            }
            else if (r > secondR)
            {
                secondR = r;
            }
        }
    }

    learnedKey.store (bestKey, std::memory_order_relaxed);
    learnedMinor.store (bestMinor, std::memory_order_relaxed);
    learnedConfidence.store ((float) (bestR - secondR), std::memory_order_relaxed);
    learnedFrames.store (learnFrames, std::memory_order_relaxed);
}

//==============================================================================
void VocalHarmonizer::processCircuit (float* samples, int n)
{
    // non usata (pedale stereo): per sicurezza il sinistro come destro, a pezzi senza allocare
    float right[256];
    for (int start = 0; start < n; start += 256)
    {
        const int len = jmin (256, n - start);
        processCircuitStereo (samples + start, right, len);
    }
}

void VocalHarmonizer::processCircuitStereo (float* left, float* right, int n)
{
    // chitarra: il blocco intero dello stadio d'ingresso (catena 0); senza (plugin) il proprio ingresso
    const auto& block = InputKey::blocks[0];
    const auto serial = block.serial.load (std::memory_order_acquire);
    if (serial == 0)
        consumeGuitar (left, n);
    else if (serial != lastGuitarSerial)
    {
        lastGuitarSerial = serial;
        consumeGuitar (block.samples.data(), block.size);
    }

    // LEARN e HOLD, una volta per blocco
    const bool learnOn = learn->isOn() || inIntervals (labLearn, now);
    if (learnOn && ! learning)
    {
        for (auto& c : learnSum)
            c = 0.0;
        learnFrames = 0;
        learnedFrames.store (0, std::memory_order_relaxed);
        learnedKey.store (-1, std::memory_order_relaxed);
    }
    learning = learnOn;

    const int hs = labHold.empty() ? holdState.load (std::memory_order_relaxed) : (inIntervals (labHold, now) ? 2 : 1);
    if ((hs == 2) != frozen)
    {
        if (hs == 2)
            captureFreeze();
        frozen = hs == 2;
    }

    const double gainCoeff = coeff (gainSmoothingS, sampleRate);
    const double envCoeff = coeff (envelopeS, sampleRate);
    const double delayCoeff = coeff (delaySmoothingS, sampleRate);
    const double dryTarget = knobGain (dry->get()), harmonyTarget = knobGain (harmony->get());
    const double human = humanize->get() / 10.0;

    double targetL[numVoices], targetR[numVoices], delayTarget[numVoices];
    for (int v = 0; v < numVoices; ++v)
    {
        const auto& voice = voices[(size_t) v];
        const double level = knobGain (voice.level->get());
        const double p = voice.pan->get() / 10.0;
        // centro = pieno su entrambi i lati (i pedali integrati dopo leggono solo il sinistro)
        targetL[v] = level * jmin (1.0, 2.0 * (1.0 - p));
        targetR[v] = level * jmin (1.0, 2.0 * p);
        delayTarget[v] = voice.delay->get() / 10.0 * maxDelayMs;
    }

    for (int i = 0; i < n; ++i)
    {
        const float x = left[i];
        writeInput (x);
        if (pitch.push (x))
            updateNotes();
        if (pitch.isVoiced())
            lastVoiced = now;
        updateMarks();

        const bool active = frozen ? freezeValid : (now - lastVoiced) < (int64) activeHoldSamples && sungNote >= 0;
        dryGain += gainCoeff * (dryTarget - dryGain);
        harmonyGain += gainCoeff * (harmonyTarget - harmonyGain);

        double outL = 0.0, outR = 0.0;
        for (int v = 0; v < numVoices; ++v)
        {
            auto& voice = voices[(size_t) v];

            if (--voice.humanLeft <= 0)
                nextHuman (voice);
            const double u = 1.0 - (double) voice.humanLeft / (double) voice.humanLength;
            const double w = 0.5 - 0.5 * std::cos (MathConstants<double>::pi * u);
            for (int k = 0; k < 2; ++k)
                voice.humanNow[k] = voice.humanFrom[k] + w * (voice.humanTo[k] - voice.humanFrom[k]);

            const bool on = voice.valid && active;
            voice.env += envCoeff * ((on ? 1.0 : 0.0) - voice.env);
            voice.gainL += gainCoeff * (targetL[v] - voice.gainL);
            voice.gainR += gainCoeff * (targetR[v] - voice.gainR);
            const double delayMs = delayTarget[v] + (1.0 + voice.humanNow[1]) * human * humanMaxMs;   // mai sotto DELAY
            voice.delaySmoothed += delayCoeff * (delayMs * 1e-3 * sampleRate - voice.delaySmoothed);

            if (on || voice.env > 1e-4)
            {
                if (on)
                {
                    // grani fino a uno dopo la lettura; ripartenza se il prossimo è rimasto indietro
                    const double period = frozen ? freezePeriod : lastMarkPeriod;
                    if (period > 0.0)
                    {
                        // metà grano prevista (la nota della voce, senza TIGHT): il grano cade tutto dopo la lettura
                        const double half = period * 1.05 + 2.0;
                        if (voice.synthNext < (double) now - 1.0)
                            voice.synthNext = (double) now + half;
                        for (int guard = 0; guard < 3 && voice.synthNext - half <= (double) now + 1.0; ++guard)
                            placeGrain (voice, v);
                    }
                }
                const double y = readVoice (voice, voice.delaySmoothed) * voice.env * harmonyGain;
                outL += y * voice.gainL;
                outR += y * voice.gainR;
            }

            const auto old = (size_t) ((now - clearLag) & accMask);
            voice.acc[old] = 0.0f;
            voice.weight[old] = 0.0f;
        }

        left[i]  = (float) (dryGain * x + outL);
        right[i] = (float) (dryGain * x + outR);
        ++now;
    }
}

//==============================================================================
void VocalHarmonizer::editorTick()
{
    // LEARN dalla finestra: al massimo 8 s, poi la tonalità trovata va in KEY e SCALE (thread
    // dell'interfaccia, con i gesti: il preset risulta modificato come per una manopola)
    const bool on = learn->isOn();
    if (on)
    {
        learnSeconds = learnWasOn ? learnSeconds + 0.1 : 0.0;
        if (learnSeconds >= 8.0)
        {
            learn->beginChangeGesture();
            learn->set (0.0f);
            learn->endChangeGesture();
        }
    }
    else if (learnWasOn)
    {
        const int k = learnedKey.load();
        if (k >= 0 && learnedFrames.load() >= 20)
        {
            key->beginChangeGesture();
            key->set ((float) k);
            key->endChangeGesture();
            scale->beginChangeGesture();
            scale->set (learnedMinor.load() ? 1.0f : 0.0f);
            scale->endChangeGesture();
        }
    }
    learnWasOn = learn->isOn();
}

//==============================================================================
// Preset di fabbrica (elemento PRESET della finestra). Non toccano KEY, SCALE, MODE e LEARN: sono della
// canzone, non del suono. Intervalli: 0 Off, 1 -Oct, 2 -6th, 3 -5th, 4 -4th, 5 -3rd, 6 Unison, 7 +3rd,
// 8 +4th, 9 +5th, 10 +6th, 11 +Oct. LEVEL 8 = -3,9 dB, PAN 5 = centro, DETUNE 5 = 0 (±25 cent),
// DELAY 0-10 = 0-60 ms, FORMANT 5 = 0 (±3 semitoni). Ogni preset scrive tutti e quattro gli intervalli.
const std::vector<PedalProcessor::FactoryPreset>& VocalHarmonizer::getFactoryPresets() const
{
    static const std::vector<FactoryPreset> presets
    {
        // le predefinite: terza e quinta sopra
        { "Third & Fifth",   { { "v1_interval", 7 }, { "v2_interval", 9 }, { "v3_interval", 0 }, { "v4_interval", 0 } } },

        // una voce sola, vicina e stretta sulla nota: la seconda voce di una canzone
        { "Close Third",     { { "tight", 5 }, { "humanize", 2 },
                               { "v1_interval", 7 }, { "v1_level", 8.5f }, { "v1_delay", 0.3f },
                               { "v2_interval", 0 }, { "v3_interval", 0 }, { "v4_interval", 0 } } },

        // terza sotto, un po' a sinistra
        { "Low Third",       { { "humanize", 4 },
                               { "v1_interval", 5 }, { "v1_pan", 4.5f },
                               { "v2_interval", 0 }, { "v3_interval", 0 }, { "v4_interval", 0 } } },

        // ottava sopra più leggera, formanti appena in su (sembra un falsetto, non uno scoiattolo)
        { "Falsetto Octave", { { "tight", 8 }, { "humanize", 2 },
                               { "v1_interval", 11 }, { "v1_level", 6.5f }, { "v1_formant", 5.4f },
                               { "v2_interval", 0 }, { "v3_interval", 0 }, { "v4_interval", 0 } } },

        // ottava sotto dritta sulla nota, formanti scure: un basso sotto la voce
        { "Octave Down",     { { "tight", 10 }, { "humanize", 1 },
                               { "v1_interval", 1 }, { "v1_level", 7.5f }, { "v1_formant", 4.4f },
                               { "v2_interval", 0 }, { "v3_interval", 0 }, { "v4_interval", 0 } } },

        // quinta sopra e ottava sotto, senza terza: vuoto, da power chord
        { "Open Fifths",     { { "tight", 7 }, { "humanize", 2 },
                               { "v1_interval", 9 }, { "v1_level", 7.5f },
                               { "v2_interval", 1 }, { "v2_level", 6 }, { "v2_formant", 4.5f },
                               { "v3_interval", 0 }, { "v4_interval", 0 } } },

        // due raddoppi all'unisono larghi, come due take in più
        { "Wide Doubles",    { { "tight", 0 }, { "humanize", 7 },
                               { "v1_interval", 6 }, { "v1_level", 7.5f }, { "v1_pan", 1.5f }, { "v1_detune", 3.8f }, { "v1_delay", 2.5f },
                               { "v2_interval", 6 }, { "v2_level", 7.5f }, { "v2_pan", 8.5f }, { "v2_detune", 6.2f }, { "v2_delay", 4 },
                               { "v3_interval", 0 }, { "v4_interval", 0 } } },

        // coro a quattro voci, aperto e un po' sciolto: ottava sotto, terza, quinta, ottava sopra
        { "Cabin Choir",     { { "harmony", 8.5f }, { "tight", 2 }, { "humanize", 6 },
                               { "v1_interval", 1 },  { "v1_level", 6 },    { "v1_formant", 4.6f }, { "v1_delay", 1.5f },
                               { "v2_interval", 7 },  { "v2_level", 7.5f }, { "v2_pan", 2.5f }, { "v2_detune", 5.8f }, { "v2_delay", 1 },
                               { "v3_interval", 9 },  { "v3_level", 7 },    { "v3_pan", 7.5f }, { "v3_detune", 4.2f }, { "v3_delay", 1.8f },
                               { "v4_interval", 11 }, { "v4_level", 5.5f }, { "v4_formant", 5.3f }, { "v4_delay", 2.4f } } },

        // pila di quattro voci dritte e senza deriva, tutte al centro: compatta, sintetica
        { "Prism Stack",     { { "harmony", 9 }, { "tight", 10 }, { "humanize", 0 },
                               { "v1_interval", 1 },  { "v1_level", 7 },    { "v1_detune", 5 }, { "v1_delay", 0 },
                               { "v2_interval", 7 },  { "v2_level", 8 },    { "v2_detune", 5 }, { "v2_delay", 0 },
                               { "v3_interval", 9 },  { "v3_level", 8 },    { "v3_detune", 5 }, { "v3_delay", 0 },
                               { "v4_interval", 11 }, { "v4_level", 6.5f }, { "v4_detune", 5 }, { "v4_delay", 0 } } },

        // coro lontano: voci in ritardo (40-60 ms), larghe, molto sciolte, più basse della voce
        { "Distant Choir",   { { "harmony", 6.5f }, { "tight", 1 }, { "humanize", 9 },
                               { "v1_interval", 7 },  { "v1_level", 7 }, { "v1_pan", 2 },    { "v1_detune", 5.8f }, { "v1_delay", 7 },
                               { "v2_interval", 9 },  { "v2_level", 7 }, { "v2_pan", 8 },    { "v2_detune", 4.2f }, { "v2_delay", 9 },
                               { "v3_interval", 1 },  { "v3_level", 7 }, { "v3_pan", 4 },    { "v3_formant", 4.5f }, { "v3_delay", 8 },
                               { "v4_interval", 10 }, { "v4_level", 7 }, { "v4_pan", 6.5f }, { "v4_detune", 6 },    { "v4_delay", 10 } } },
    };
    return presets;
}

bool VocalHarmonizer::keepsOnPreset (const String& id) const
{
    return id == "key" || id == "scale" || id == "mode" || id == "learn";
}

void VocalHarmonizer::editorClosed()
{
    // LEARN va avanti solo con la finestra aperta (editorTick): chiudendola durante l'ascolto la tonalità
    // trovata fin lì si applica subito, invece che alla riapertura
    if (learn->isOn())
    {
        learn->beginChangeGesture();
        learn->set (0.0f);
        learn->endChangeGesture();
        learnWasOn = true;
        editorTick();
    }
}

String VocalHarmonizer::getPanelValueText (const PanelControl& c) const
{
    const float k = c.parameter->get();
    const auto id = c.parameter->getParameterID();
    if (id.endsWith ("_level"))
        return k < 0.05f ? String ("off") : String (Decibels::gainToDecibels (knobGain (k)), 1) + " dB";
    if (id.endsWith ("_pan"))
    {
        const int percent = roundToInt (bipolar (k) * 100.0);
        return percent == 0 ? String ("C") : (percent < 0 ? "L " : "R ") + String (std::abs (percent));
    }
    if (id.endsWith ("_detune"))
        return String::formatted ("%+.0f c", bipolar (k) * detuneMaxCents);
    if (id.endsWith ("_delay"))
        return String (roundToInt (k / 10.0 * maxDelayMs)) + " ms";
    if (id.endsWith ("_formant"))
        return String::formatted ("%+.1f st", bipolar (k) * formantMaxSemis);
    return PedalProcessor::getPanelValueText (c);
}

String VocalHarmonizer::getPanelStatus() const
{
    const auto dot = String::fromUTF8 ("  ·  ");
    String s = "KEY " + keyNames[jlimit (0, 11, roundToInt (key->get()))] + " "
             + StringArray { "major", "minor", "dorian", "mixolydian", "harmonic minor" }[jlimit (0, 4, roundToInt (scale->get()))];

    if (learn->isOn())
    {
        s << dot << "LEARNING";
        if (const int k = learnedKey.load(); k >= 0 && learnedFrames.load() >= 20)
            s << ": " << keyNames[k] << (learnedMinor.load() ? " minor" : " major");
        else
            s << ": play the song";
    }

    if (const int c = shownChord.load(); c >= 0)
        s << dot << "GUITAR " << keyNames[c / 3] << chordSuffix[c % 3];
    if (const int n = shownSung.load(); n >= 0)
        s << dot << "VOICE " << noteName (n);
    return s;
}

String VocalHarmonizer::getDiagnostics() const
{
    String s = "marcatori " + String (markTotal) + ", analisi intonate " + String (pitch.getVoicedAnalyses()) + "/" + String (pitch.getAnalyses())
             + ", grani";
    for (auto& v : voices)
        s << " " << v.grains;
    if (const int k = learnedKey.load(); k >= 0)
        s << ", tonalità " << keyNames[k] << (learnedMinor.load() ? " minore" : " maggiore")
          << " (margine " << String (learnedConfidence.load(), 3) << ", " << learnedFrames.load() << " finestre)";
    s << ", accordi:";
    for (int i = 0; i < chordLogCount; ++i)
        s << " " << String (chordLog[(size_t) i].first, 2) << "s " << keyNames[chordLog[(size_t) i].second / 3]
          << chordSuffix[chordLog[(size_t) i].second % 3];
    return s;
}
