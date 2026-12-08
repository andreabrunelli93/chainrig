#include "RainbowConsole.h"

using namespace juce;

namespace
{
    constexpr double fadeSeconds = 0.003;        // incrocio a ogni salto della lettura
    constexpr double maxSliceSeconds = 2.0;      // 1/2 a 60 BPM; il contrario legge fino a 2 fette indietro
    constexpr double minSliceSeconds = 0.02;
    constexpr double historySeconds = 5.0;       // 2 fette da 2 s + incroci, con margine
    constexpr double beatsPerSize[] { 0.125, 0.25, 0.5, 1.0, 2.0 };   // 1/32 … 1/2
    constexpr double dropoutFloor = 0.03;        // -30 dB nei buchi del nastro
    constexpr std::uint64_t seed = 0x5241494e424f57ull;   // fisso: stessa uscita a ogni rendering
}

const StringArray& RainbowConsole::sizeNames()
{
    static const StringArray names { "1/32", "1/16", "1/8", "1/4", "1/2" };   // nuovi solo in fondo: i preset salvano l'indice
    return names;
}

RainbowConsole::Info RainbowConsole::getInfo()
{
    Info i;
    i.identifier = "ChainRig Glitch Console";
    i.name = "Rainbow Console";   // nome scelto dall'utente; identificatore neutro
    // niente "delay", "echo", "filter", "drive", "sample" (contiene "amp"): il posto deve risultare FX
    i.descriptiveName = "Glitch pedal: bit crusher, stutter, reverse and tape faults (built-in)";
    i.category = "Glitch";
    i.menuCategory = "Glitch";
    i.uniqueId = 0x474c5431;   // "GLT1"
    i.oversamplingOrder = 0;   // il ripiegamento di CRUSH è voluto

    // bianco panna, scritte grigio prugna, manopole pastello una per colore (scelta dell'utente)
    i.look.enclosureTop = Colour (0xfffaf5e8);
    i.look.enclosureBottom = Colour (0xffece3cf);
    i.look.ink = Colour (0xff5a5266);
    i.look.knob = Colour (0xffe9dfca);
    i.look.pointer = Colour (0xff4a4356);
    i.look.led = Colour (0xffff7fb3);
    i.look.brushed = false;
    i.look.subtitle = "GLITCH";
    i.look.emblem = Artwork::pixelRainbow();
    i.look.wear = 0.05f;
    i.look.knobRows = { 4, 2 };
    // CRUSH rosa, STUTTER pesca, REVERSE burro, TAPE menta, CHAOS cielo, MIX lavanda: come le fasce del disegno
    i.look.knobColours = { Colour (0xfff2a0b4), Colour (0xfff7bf94), Colour (0xfff1dc8c),
                           Colour (0xffa9dcb6), Colour (0xff9ec8ea), Colour (0xffc2aee6) };
    return i;
}

RainbowConsole::RainbowConsole() : PedalProcessor (getInfo())
{
    crushKnob    = addKnob ("crush",   "Crush",   0.0f);
    stutterKnob  = addKnob ("stutter", "Stutter", 4.0f);
    reverseKnob  = addKnob ("reverse", "Reverse", 2.0f);
    tapeKnob     = addKnob ("tape",    "Tape",    2.0f);
    chaosKnob    = addKnob ("chaos",   "Chaos",   3.0f);
    mixKnob      = addKnob ("mix",     "Mix",     10.0f);
    sizeSelector = addSelector ("size", "Size", sizeNames(), 2);   // 1/8
}

void RainbowConsole::prepareCircuit (double rate)
{
    sampleRate = rate;
    history.assign ((size_t) nextPowerOfTwo ((int) std::ceil (historySeconds * rate)), 0.0f);
    historyMask = (int) history.size() - 1;
    written = 0;
    sliceLeft = 0;
    sliceLength = 1;
    sliceElapsed = 0;
    random.setSeed ((int64) seed);
    current = {};
    previous = {};
    fading = false;
    fadeCount = 0;
    fadeLength = jmax (16, roundToInt (fadeSeconds * rate));
    dropoutCount = 0;
    dropoutRamp = 0.0;
    crushAmount = 0.0;
    holdPhase = 0.0;
    heldSample = 0.0f;
    mixGain.reset (rate, 0.03);
    mixGain.setCurrentAndTargetValue (mixKnob->get() / 10.0f);

    // prove: CHAINRIG_LAB_HOLD="0.5-1.2,2-3" = pedale HOLD premuto in quegli intervalli (secondi), rilasciato altrove
    labHold.clear();
    for (const auto& part : StringArray::fromTokens (SystemStats::getEnvironmentVariable ("CHAINRIG_LAB_HOLD", {}), ",", {}))
        if (part.contains ("-"))
            labHold.push_back ({ (int64) (part.upToFirstOccurrenceOf ("-", false, false).getDoubleValue() * rate),
                                 (int64) (part.fromFirstOccurrenceOf ("-", false, false).getDoubleValue() * rate) });

    const int hs = labHold.empty() ? holdState.load (std::memory_order_relaxed) : 1;
    holdAttached = hs > 0;
    held = hs == 2;
    engage.reset (rate, 0.008);
    engage.setCurrentAndTargetValue (holdAttached && ! held ? 0.0f : 1.0f);
    slices = stutters = reverses = tapes = 0;
}

void RainbowConsole::readBpm()
{
    // tempo dal BPM del preset (TempoPlayHead di ChainRig); senza, 120
    if (auto* head = getPlayHead())
        if (auto pos = head->getPosition())
            if (auto b = pos->getBpm())
                bpm = jlimit (30.0, 300.0, *b);
}

double RainbowConsole::readHistory (double pos) const noexcept
{
    // Hermite a 4 punti; a posizione intera dà esattamente il campione (t = 0)
    const auto i = (int64) std::floor (pos);
    const double t = pos - (double) i;
    const auto at = [this] (int64 k) { return (double) history[(size_t) (k & historyMask)]; };
    const double y1 = at (i);
    if (t == 0.0)
        return y1;
    const double y0 = at (i - 1), y2 = at (i + 1), y3 = at (i + 2);
    const double c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

double RainbowConsole::headValue (const Head& h) const noexcept
{
    if (h.mode == Mode::warble)
    {
        // almeno 2 campioni indietro: Hermite legge fino a i + 2, che deve essere già scritto
        const double delay = 2.0 + h.depth * (1.0 - std::cos (h.phase));
        return readHistory ((double) (written - 1) - delay) * h.gain;
    }
    return readHistory (h.pos) * h.gain;
}

void RainbowConsole::advanceHead (Head& h) noexcept
{
    if (h.mode == Mode::warble)
        h.phase += h.phaseStep;
    else
        h.pos += h.rate;
}

/** La testina che esce in dissolvenza continua senza più salti né cambi: alla velocità che aveva. */
RainbowConsole::Head RainbowConsole::plain (const Head& h, int64 now) noexcept
{
    Head p = h;
    if (h.mode == Mode::warble)
    {
        p.pos = (double) now - (2.0 + h.depth * (1.0 - std::cos (h.phase)));
        // la velocità che aveva in quel punto (1 - derivata del ritardo): con 1 la frequenza saltava di colpo
        p.rate = 1.0 - h.depth * std::sin (h.phase) * h.phaseStep;
    }
    p.mode = h.mode == Mode::reverse ? Mode::reverse : Mode::live;
    return p;
}

void RainbowConsole::jump (const Head& next, bool seam)
{
    previous = plain (current, written - 1);
    current = next;
    fading = true;
    fadeCount = 0;
    fadeLength = jmax (16, roundToInt (fadeSeconds * sampleRate));
    // giuntura della ripetizione: incrocio più corto se il pezzo è corto (deve finire prima della giuntura dopo);
    // l'ingresso nella ripetizione invece usa i 3 ms interi (con 1/3 di un pezzo da 2 ms dal contrario: 34 volte)
    if (seam)
        fadeLength = jmin (fadeLength, jmax (8, next.loopLength / 3));
}

void RainbowConsole::startSlice()
{
    const int64 now = written - 1;
    const double chaos = chaosKnob->get() / 10.0;

    // lunghezza: SIZE dal BPM; CHAOS a volte la dimezza o la raddoppia
    const int size = jlimit (0, sizeNames().size() - 1, roundToInt (sizeSelector->get()));
    double seconds = beatsPerSize[size] * 60.0 / bpm;
    const double r0 = random.nextDouble(), r1 = random.nextDouble();
    if (r0 < 0.5 * chaos)
        seconds *= r1 < 0.5 ? 0.5 : 2.0;
    seconds = jlimit (minSliceSeconds, maxSliceSeconds, seconds);
    sliceLength = jmax ((int64) 1, (int64) std::llround (seconds * sampleRate));
    sliceLeft += sliceLength;   // sliceLeft <= 0: se la fetta è partita in ritardo (incrocio in corso) la griglia non si sposta
    sliceElapsed = 0;
    ++slices;

    // CRUSH: 12 bit e 48 kHz (appena acceso) … 3 bit e ~2 kHz (10); CHAOS lo fa oscillare di fetta in fetta
    const double k = crushKnob->get();
    const double r2 = random.nextDouble();
    crushAmount = k <= 0.0 ? 0.0 : jlimit (0.05, 10.0, k * (1.0 + chaos * 0.6 * (2.0 * r2 - 1.0)));
    if (crushAmount > 0.0)
    {
        const double bits = 12.0 - 0.9 * crushAmount;
        crushStep = std::pow (2.0, 1.0 - bits);
        holdStep = jmin (1.0, 48000.0 * std::pow (2.0, -0.46 * crushAmount) / sampleRate);
    }

    // l'evento della fetta: le manopole sono probabilità (10 = 70%), se la somma supera 1 si scalano
    double ps = 0.07 * stutterKnob->get(), pr = 0.07 * reverseKnob->get(), pt = 0.07 * tapeKnob->get();
    const double total = ps + pr + pt;
    if (holdAttached && ! held)
        ps = pr = pt = 0.0;                                    // pedale HOLD rilasciato: niente eventi
    else if (holdAttached)
    {
        // premuto: ogni fetta è un evento, nelle proporzioni delle manopole (tutte a 0: ripetizione)
        if (total <= 0.0) { ps = 1.0; pr = pt = 0.0; }
        else              { ps /= total; pr /= total; pt /= total; }
    }
    else if (total > 1.0) { ps /= total; pr /= total; pt /= total; }
    const double r = random.nextDouble(), r3 = random.nextDouble(), r4 = random.nextDouble();

    Head next;
    next.pos = (double) now;
    const bool exactLive = current.mode == Mode::live && ! fading && exactlyEqual (current.pos, (double) now)
                        && exactlyEqual (current.rate, 1.0) && exactlyEqual (current.gain, 1.0);

    if (r < ps)
    {
        // ripetizione: la prima volta è il suono dal vivo (nessun salto), poi si torna all'inizio
        int division = 4;
        if (r3 < 0.6 * chaos)
            division = r4 < 0.5 ? 2 : (sliceLength / 8 >= 4 * fadeLength ? 8 : 4);
        next.mode = Mode::stutter;
        next.loopStart = now;
        next.loopLength = (int) jmax ((int64) (4 * 16), sliceLength / division);
        ++stutters;
        if (exactLive) current = next; else jump (next);
        return;
    }
    if (r < ps + pr)
    {
        // al contrario dal punto attuale: rilegge la fetta appena suonata
        next.mode = Mode::reverse;
        next.rate = -1.0;
        ++reverses;
        jump (next);
        return;
    }
    if (r < ps + pr + pt)
    {
        ++tapes;
        if (r3 < 1.0 / 3.0)
        {
            next.mode = Mode::tapeStop;   // frenata: velocità e livello scendono a zero entro la fetta
            next.pos = (double) now - 2.0;
            jump (next);
        }
        else if (r3 < 2.0 / 3.0)
        {
            next.mode = Mode::warble;     // nastro stirato: ritardo che ondeggia (4-16 ms, 3-7 Hz)
            next.depth = (0.004 + 0.012 * r4) * sampleRate;
            next.phaseStep = MathConstants<double>::twoPi * (3.0 + 4.0 * random.nextDouble()) / sampleRate;
            jump (next);
        }
        else
        {
            next.mode = Mode::dropout;    // buchi: 1-3 cali a -30 dB, 15-60 ms
            dropoutCount = 1 + jmin (2, (int) (r4 * 3.0));
            dropoutRamp = 0.0;
            for (int d = 0; d < dropoutCount; ++d)
            {
                const auto length = (int64) ((0.015 + 0.045 * random.nextDouble()) * sampleRate);
                // il buco (con le sue rampe) finisce prima della fine della fetta: un guadagno fermato a metà
                // rampa nella testina che esce lasciava uno spigolo
                const auto room = sliceLength - length - 3 * (int64) fadeLength;
                const auto start = room > 0 ? (int64) (random.nextDouble() * (double) room) : sliceLength;   // fetta troppo corta: niente buco
                dropouts[(size_t) d] = { start, start + length };
            }
            if (exactLive) current = next; else jump (next);
        }
        return;
    }

    // fetta normale
    if (! exactLive)
        jump (next);
}

void RainbowConsole::updateCurrent() noexcept
{
    switch (current.mode)
    {
        case Mode::stutter:
            // a incrocio finito (un salto durante un incrocio sarebbe un gradino): la testina intanto va avanti
            if (! fading && current.pos >= (double) (current.loopStart + current.loopLength))
            {
                Head again = current;
                again.pos = (double) current.loopStart;
                jump (again, true);
            }
            break;

        case Mode::tapeStop:
        {
            const double u = (double) sliceElapsed / (double) sliceLength;
            current.rate = (1.0 - u) * (1.0 - u);
            // livello pieno fino a metà, poi giù con un coseno (una rampa lineare lasciava due spigoli)
            current.gain = u < 0.5 ? 1.0 : 0.5 + 0.5 * std::cos (MathConstants<double>::pi * (2.0 * u - 1.0));
            break;
        }

        case Mode::dropout:
        {
            bool inside = false;
            for (int d = 0; d < dropoutCount; ++d)
                inside = inside || (sliceElapsed >= dropouts[(size_t) d].first && sliceElapsed < dropouts[(size_t) d].second);
            // rampa a coseno di 3 ms verso il buco e fuori (lineare: spigoli 8-16 volte una sinusoide pulita)
            const double step = 1.0 / (fadeSeconds * sampleRate);
            dropoutRamp = inside ? jmin (1.0, dropoutRamp + step) : jmax (0.0, dropoutRamp - step);
            current.gain = 1.0 - (1.0 - dropoutFloor) * (0.5 - 0.5 * std::cos (MathConstants<double>::pi * dropoutRamp));
            break;
        }

        case Mode::live:
        case Mode::reverse:
        case Mode::warble:
            break;
    }
}

float RainbowConsole::crush (float x) noexcept
{
    if (crushAmount <= 0.0)
        return x;
    holdPhase += holdStep;
    if (holdPhase >= 1.0)
    {
        holdPhase -= 1.0;
        heldSample = (float) (std::round ((double) x / crushStep) * crushStep);   // a gradino centrato: il silenzio resta silenzio
    }
    return heldSample;
}

void RainbowConsole::processCircuit (float* samples, int n)
{
    readBpm();
    mixGain.setTargetValue (mixKnob->get() / 10.0f);

    // pedale grande HOLD (letto una volta per blocco)
    int hs = holdState.load (std::memory_order_relaxed);
    if (! labHold.empty())
    {
        hs = 1;
        for (auto [from, to] : labHold)
            if (written >= from && written < to)
                hs = 2;
    }
    const bool wasHeld = held;
    holdAttached = hs > 0;
    held = hs == 2;
    if (held && ! wasHeld)
        sliceLeft = 0;   // premuto: l'evento parte subito (la griglia riparte dalla pressione)
    engage.setTargetValue (holdAttached && ! held ? 0.0f : 1.0f);

    if (holdAttached && ! held && ! engage.isSmoothing() && engage.getCurrentValue() == 0.0f)
    {
        // rilasciato e già asciutto: la lettura torna dal vivo, pronta per la prossima pressione
        current = {};
        current.pos = (double) written;
        fading = false;
    }

    for (int i = 0; i < n; ++i)
    {
        const float dry = samples[i];
        history[(size_t) (written & historyMask)] = crush (dry);
        ++written;

        // la fetta nuova aspetta la fine di un incrocio in corso (al massimo 3 ms; la griglia non si sposta)
        if (sliceLeft <= 0 && ! fading)
            startSlice();
        updateCurrent();

        double v = headValue (current);
        if (fading)
        {
            const double g = 0.5 - 0.5 * std::cos (MathConstants<double>::pi * fadeCount / fadeLength);
            v = g * v + (1.0 - g) * headValue (previous);
            advanceHead (previous);
            if (++fadeCount >= fadeLength)
                fading = false;
        }
        advanceHead (current);
        --sliceLeft;
        ++sliceElapsed;

        // rilascio di un pedale HOLD: si torna all'asciutto con una dissolvenza (qualunque cosa stia facendo
        // la lettura: al contrario, frenata, in un incrocio), poi `engage` = 0 dà l'ingresso esatto
        // dissolvenza a coseno: con una rampa lineare a fine rilascio restava uno spigolo (7 volte una sinusoide)
        const float e = engage.getNextValue();
        const float m = mixGain.getNextValue() * (e >= 1.0f ? 1.0f : 0.5f - 0.5f * std::cos (MathConstants<float>::pi * e));
        samples[i] = m >= 1.0f ? (float) v : dry + m * ((float) v - dry);
    }
}

void RainbowConsole::writeBypassed (const float* x, int n)
{
    // spento: la memoria continua a riempirsi, così alla riaccensione non si ripete audio di minuti prima
    for (int i = 0; i < n; ++i)
    {
        history[(size_t) (written & historyMask)] = x[i];
        ++written;
    }
    current = {};
    current.pos = (double) written;   // il prossimo campione scritto: dal vivo esatto alla riaccensione
    fading = false;
    sliceLeft = 0;                    // una fetta nuova appena si riaccende
}

void RainbowConsole::processBlockBypassed (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    if (! history.empty() && buffer.getNumChannels() > 0)
        writeBypassed (buffer.getReadPointer (0), buffer.getNumSamples());
    PedalProcessor::processBlockBypassed (buffer, midi);
}

String RainbowConsole::getDiagnostics() const
{
    return "BPM " + String (bpm, 1) + ", fette " + String (slices.load()) + ": ripetizioni " + String (stutters.load())
         + ", contrario " + String (reverses.load()) + ", nastro " + String (tapes.load());
}
