#include "ChannelVocoder.h"
#include "InputKey.h"

using namespace juce;

namespace
{
    // Scelte dichiarate (progetto originale): bande e tempi tipici dei vocoder a canali da palco.
    constexpr double lowestBandHz = 120.0, highestBandHz = 7500.0;
    constexpr double bandQ = 3.2;                       // per sezione; due in serie ≈ un terzo d'ottava
    constexpr double sibilanceHz = 5000.0;
    constexpr double envAttackTime = 0.002;
    constexpr double minResponse = 0.005, maxResponse = 0.15;     // rilascio degli inviluppi, RESPONSE 0 … 10
    constexpr double ampAttackTime = 0.004;
    constexpr double minRelease = 0.02, maxRelease = 2.0;         // RELEASE 0 … 10
    constexpr double maxEnsembleCents = 15.0;
    constexpr double maxFormantBands = 4.0;                       // FORMANT 0 = -4 bande … 10 = +4
    constexpr double gateAttackTime = 0.001, gateReleaseTime = 0.04;
    constexpr float expanderThreshold = 0.0056f, expanderFloor = 0.01f;   // 3:1 sotto -45 dBFS, minimo -40 dB
    constexpr float guitarFloor = 0.003f;                          // sbiancamento: sotto -50 dBFS per banda non alza più
    constexpr float outputGain = 4.9f;                             // pareggio misurato su una voce vera (-21 dBFS RMS): stesso livello

    inline double logKnob (float k, double lo, double hi) noexcept   { return lo * std::pow (hi / lo, k / 10.0); }
    inline float onePole (double tau, double rate) noexcept           { return (float) (1.0 - std::exp (-1.0 / (tau * rate))); }

    struct Coeffs { double b0, b1, b2, a0, a1, a2; };

    template <typename B>
    void assign (B& f, Coeffs c)
    {
        f.b0 = (float) (c.b0 / c.a0); f.b1 = (float) (c.b1 / c.a0); f.b2 = (float) (c.b2 / c.a0);
        f.a1 = (float) (c.a1 / c.a0); f.a2 = (float) (c.a2 / c.a0);
    }

    Coeffs bandPass (double f, double q, double rate)   // guadagno 0 dB al centro
    {
        const double w = MathConstants<double>::twoPi * f / rate, cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        return { alpha, 0, -alpha, 1 + alpha, -2 * cw, 1 - alpha };
    }

    Coeffs highPass (double f, double q, double rate)
    {
        const double w = MathConstants<double>::twoPi * f / rate, cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        return { (1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha };
    }

    /** Correzione PolyBLEP di un salto di -2 alla fase 0 (t = fase, dt = passo). */
    inline double polyBlep (double t, double dt) noexcept
    {
        if (t < dt)       { t /= dt; return t + t - t * t - 1.0; }
        if (t > 1.0 - dt) { t = (t - 1.0) / dt; return t * t + t + t + 1.0; }
        return 0.0;
    }

    inline double noteHz (int note) noexcept   { return 440.0 * std::pow (2.0, (note - 69) / 12.0); }
}

ChannelVocoder::Info ChannelVocoder::getInfo()
{
    Info i;
    i.identifier = "ChainRig Channel Vocoder";
    i.name = "Vocoder";
    // niente "synth"/"filter"/"amp" ecc.: il posto resta FX
    i.descriptiveName = "Channel vocoder: the voice plays a MIDI keyboard or the guitar (built-in)";
    i.category = "Voice";
    i.menuCategory = "Voice";
    i.uniqueId = 0x564f4331;   // "VOC1"
    i.oversamplingOrder = 0;   // filtri lineari e oscillatori con PolyBLEP
    i.acceptsMidi = true;

    i.look.enclosureTop = Colour (0xff2b2f36);
    i.look.enclosureBottom = Colour (0xff15171b);
    i.look.ink = Colour (0xff7df0c8);
    i.look.knob = Colour (0xff0f1012);
    i.look.pointer = Colour (0xff7df0c8);
    i.look.led = Colour (0xff3ad8a0);
    i.look.subtitle = "20-BAND CHANNEL VOCODER";
    i.look.emblem = Artwork::robotChoir();
    i.look.wear = 0.15f;
    i.look.knobRows = { 4, 3 };
    return i;
}

ChannelVocoder::ChannelVocoder() : PedalProcessor (getInfo())
{
    level     = addKnob ("level",     "Level",     5.0f);
    dry       = addKnob ("dry",       "Dry",       0.0f);
    sibilance = addKnob ("sibilance", "Sibilance", 4.0f);
    response  = addKnob ("response",  "Response",  5.0f);   // rilascio 27 ms
    formant   = addKnob ("formant",   "Formant",   5.0f);
    release   = addKnob ("release",   "Release",   3.0f);   // 80 ms
    ensemble  = addKnob ("ensemble",  "Ensemble",  3.0f);
    carrierMode = addSelector ("carrier", "From",    { "Synth", "Guitar" }, 0);        // nuove voci solo in fondo
    wave        = addSelector ("wave",    "Wave",    { "Saw", "Square" }, 0);
    octave      = addSelector ("octave",  "Octave",  { "-1", "0", "+1" }, 1);
}

//==============================================================================
// Preset di fabbrica. CARRIER 0 Synth, 1 Guitar; WAVE 0 Saw, 1 Square; OCTAVE 0 = -1, 1 = 0, 2 = +1.
const std::vector<PedalProcessor::FactoryPreset>& ChannelVocoder::getFactoryPresets() const
{
    static const std::vector<FactoryPreset> presets
    {
        { "Classic",        {} },
        { "Robot Choir",    { { "ensemble", 7 }, { "release", 5 }, { "response", 6 } } },
        { "Square Lead",    { { "wave", 1 }, { "ensemble", 0 }, { "release", 1 }, { "response", 3 } } },
        { "Low Machine",    { { "octave", 0 }, { "formant", 4 }, { "ensemble", 2 } } },
        { "Bright Speaker", { { "octave", 2 }, { "formant", 6 }, { "sibilance", 6 } } },
        { "Whisper Pad",    { { "ensemble", 9 }, { "release", 8 }, { "sibilance", 8 }, { "response", 8 } } },
        { "Half Human",     { { "dry", 5 }, { "ensemble", 5 }, { "release", 4 } } },
        { "Talking Guitar", { { "carrier", 1 }, { "sibilance", 5 }, { "response", 4 } } },
    };
    return presets;
}

void ChannelVocoder::prepareCircuit (double rate)
{
    sampleRate = rate;
    for (auto [s, p] : { std::pair { &levelS, level }, std::pair { &dryS, dry },
                         std::pair { &sibilanceS, sibilance }, std::pair { &formantS, formant } })
    {
        s->reset (rate, 0.05);
        s->setCurrentAndTargetValue (p->get());
    }

    const double ratio = std::pow (highestBandHz / lowestBandHz, 1.0 / (numBands - 1));
    for (int k = 0; k < numBands; ++k)
    {
        auto& b = bands[(size_t) k];
        const double f = jmin (0.45 * rate, lowestBandHz * std::pow (ratio, k));
        for (int s = 0; s < 2; ++s)
        {
            assign (b.voice[s], bandPass (f, bandQ, rate));
            assign (b.carrier[s], bandPass (f, bandQ, rate));
            b.voice[s].reset();
            b.carrier[s].reset();
        }
        b.voiceEnv = b.carrierEnv = 0.0f;
        b.tilt = (float) std::sqrt (f / 1000.0);
    }
    for (auto& f : sibilanceFilter)
    {
        assign (f, highPass (jmin (sibilanceHz, 0.45 * rate), 0.707, rate));
        f.reset();
    }

    envAttack = onePole (envAttackTime, rate);
    ampAttack = onePole (ampAttackTime, rate);
    activityCoeff = onePole (0.01, rate);
    gateAttack = onePole (gateAttackTime, rate);
    gateRelease = onePole (gateReleaseTime, rate);
    gateEnv = 0.0f;

    for (auto& v : voices)
        v = SynthVoice();
    lastChanges = 0xffffffffu;
    voiceClock = 0;
    lastOctave = -100;
    lastWave = -1;
    lastEnsemble = -1.0f;
    activity = 0.0f;
    maxOut = 0.0f;
    lastGuitarSerial = 0;
    guitarCursor = 0;
    guitarBlocks = 0;

    local.allNotesOff();
    now = 0;
    labNotes.clear();
    for (auto& chord : StringArray::fromTokens (SystemStats::getEnvironmentVariable ("CHAINRIG_LAB_NOTES", {}), ";", {}))
    {
        LabChord c;
        const auto times = chord.upToFirstOccurrenceOf (":", false, false);
        c.start = (int64) (times.upToFirstOccurrenceOf ("-", false, false).getDoubleValue() * rate);
        c.end = (int64) (times.fromFirstOccurrenceOf ("-", false, false).getDoubleValue() * rate);
        for (auto& t : StringArray::fromTokens (chord.fromFirstOccurrenceOf (":", false, false), ",", {}))
            c.notes.push_back (t.getIntValue());
        labNotes.push_back (c);
    }
}

void ChannelVocoder::applyLabNotes()
{
    bool want[128] {};
    for (auto& c : labNotes)
        if (now >= c.start && now < c.end)
            for (int note : c.notes)
                if (isPositiveAndBelow (note, 128))
                    want[note] = true;
    for (int note = 0; note < 128; ++note)
        if (want[note] != (local.held (note) > 0))
        {
            if (want[note]) local.noteOn (note, 100);
            else            local.noteOff (note);
        }
}

void ChannelVocoder::handleMidi (const MidiBuffer& midi)
{
    for (const auto meta : midi)
        local.handle (meta.getMessage());
}

void ChannelVocoder::updateVoices()
{
    const int oct = roundToInt (octave->get()) - 1;
    const float ens = ensemble->get();
    const auto changes = MidiKeyboard::shared.changes.load (std::memory_order_acquire)
                         + local.changes.load (std::memory_order_acquire) * 7919u;

    if (changes == lastChanges && oct == lastOctave && std::abs (ens - lastEnsemble) < 1e-6f)
        return;

    // tasti tenuti: la tastiera di ChainRig o le note del plugin
    int velocity[128];
    for (int n = 0; n < 128; ++n)
        velocity[n] = jmax (MidiKeyboard::shared.held (n), local.held (n));

    // voci che non sono più tenute: rilascio
    for (auto& v : voices)
        if (v.note >= 0)
            v.held = velocity[v.note] > 0;

    // tasti nuovi: voce libera, altrimenti quella in rilascio più debole, altrimenti la più vecchia
    for (int n = 0; n < 128; ++n)
    {
        if (velocity[n] == 0)
            continue;
        bool playing = false;
        for (auto& v : voices)
            playing = playing || (v.note == n && v.held);
        if (playing)
            continue;

        SynthVoice* target = nullptr;
        for (auto& v : voices)
            if (v.note < 0) { target = &v; break; }
        if (target == nullptr)
            for (auto& v : voices)
                if (! v.held && (target == nullptr || v.amp < target->amp))
                    target = &v;
        if (target == nullptr)
            for (auto& v : voices)
                if (target == nullptr || v.age < target->age)
                    target = &v;

        if (target->note != n)
            target->phase[0] = target->phase[1] = 0.37 * (double) (n % 7) / 7.0;   // fasi diverse, sempre uguali
        target->note = n;
        target->held = true;
        target->velocity = 0.6f + 0.4f * (float) velocity[n] / 127.0f;
        target->age = ++voiceClock;
    }

    // frequenze (anche per OCTAVE ed ENSEMBLE cambiati)
    const double cents = maxEnsembleCents * ens / 10.0;
    for (auto& v : voices)
        if (v.note >= 0)
        {
            const double f = noteHz (v.note + 12 * oct);
            v.increment[0] = jmin (0.45, f * std::pow (2.0, -cents / 1200.0) / sampleRate);
            v.increment[1] = jmin (0.45, f * std::pow (2.0, cents / 1200.0) / sampleRate);
        }

    lastChanges = changes;
    lastOctave = oct;
    lastEnsemble = ens;
}

float ChannelVocoder::renderSynth() noexcept
{
    const bool square = roundToInt (wave->get()) == 1;
    double sum = 0.0;
    float loudest = 0.0f;

    for (auto& v : voices)
    {
        if (v.note < 0)
            continue;

        const float target = v.held ? v.velocity : 0.0f;
        v.amp += (v.held ? ampAttack : ampRelease) * (target - v.amp);
        if (! v.held && v.amp < 1e-4f)
        {
            v.note = -1;
            v.amp = 0.0f;
            continue;
        }
        loudest = jmax (loudest, v.amp);

        double osc = 0.0;
        for (int o = 0; o < 2; ++o)
        {
            double& ph = v.phase[o];
            const double dt = v.increment[o];
            double s = 2.0 * ph - 1.0 - polyBlep (ph, dt);
            if (square)
            {
                double ph2 = ph + 0.5;
                if (ph2 >= 1.0) ph2 -= 1.0;
                s = s - (2.0 * ph2 - 1.0 - polyBlep (ph2, dt));   // differenza di due denti di sega = quadra
            }
            osc += s;
            ph += dt;
            if (ph >= 1.0) ph -= 1.0;
        }
        sum += 0.5 * osc * v.amp;
    }

    activity += activityCoeff * (jmin (1.0f, loudest) - activity);
    return (float) (sum * 0.35);
}

float ChannelVocoder::nextGuitarSample() noexcept
{
    const auto& block = InputKey::blocks[0];
    const auto serial = block.serial.load (std::memory_order_acquire);
    if (serial != lastGuitarSerial)
    {
        lastGuitarSerial = serial;
        guitarCursor = 0;
        ++guitarBlocks;
    }
    return guitarCursor < block.size ? block.samples[(size_t) guitarCursor++] : 0.0f;
}

void ChannelVocoder::processCircuit (float* samples, int n)
{
    if (! labNotes.empty())
        applyLabNotes();
    now += n;
    updateVoices();

    levelS.setTargetValue (level->get());
    dryS.setTargetValue (dry->get());
    sibilanceS.setTargetValue (sibilance->get());
    formantS.setTargetValue (formant->get());

    envRelease = onePole (logKnob (response->get(), minResponse, maxResponse), sampleRate);
    ampRelease = onePole (logKnob (release->get(), minRelease, maxRelease), sampleRate) * 4.6f;   // tempo = fino a -40 dB
    ampRelease = jmin (ampRelease, 1.0f);

    // chitarra: solo dentro ChainRig (lo stadio d'ingresso scrive InputKey); nel plugin suona il synth
    const bool guitar = roundToInt (carrierMode->get()) == 1
                        && InputKey::blocks[0].serial.load (std::memory_order_acquire) != 0;

    for (int i = 0; i < n; ++i)
    {
        const float voice = samples[i];

        float carrier;
        if (guitar)
        {
            carrier = nextGuitarSample();
            activity = 1.0f;
        }
        else
        {
            carrier = renderSynth();
        }

        // bande della voce e inviluppi
        float env[numBands];
        for (int k = 0; k < numBands; ++k)
        {
            auto& b = bands[(size_t) k];
            const float x = b.voice[1].process (b.voice[0].process (voice));
            const float a = std::abs (x);
            b.voiceEnv += (a > b.voiceEnv ? envAttack : envRelease) * (a - b.voiceEnv);
            env[k] = b.voiceEnv;
        }

        // FORMANT: la banda k della portante prende l'inviluppo della banda k - spostamento (interpolato)
        const float shift = (float) (maxFormantBands * (formantS.getNextValue() - 5.0) / 5.0);
        float out = 0.0f;
        for (int k = 0; k < numBands; ++k)
        {
            auto& b = bands[(size_t) k];
            const float c = b.carrier[1].process (b.carrier[0].process (carrier));

            const float pos = jlimit (0.0f, (float) (numBands - 1), (float) k - shift);
            const int k0 = (int) pos;
            const int k1 = jmin (numBands - 1, k0 + 1);
            const float e = env[k0] + (pos - (float) k0) * (env[k1] - env[k0]);

            if (guitar)
            {
                // sbiancamento: la banda della chitarra portata a un livello fisso (fino a -50 dBFS)
                const float a = std::abs (c);
                b.carrierEnv += (a > b.carrierEnv ? envAttack : envRelease) * (a - b.carrierEnv);
                out += c * e / jmax (b.carrierEnv, guitarFloor) * 0.28f;
            }
            else
            {
                out += c * e * b.tilt * 4.0f;
            }
        }

        // SIBILANCE: le "s" della voce passano dritte, solo mentre la portante suona
        const float sib = sibilanceFilter[1].process (sibilanceFilter[0].process (voice));
        const float sk = sibilanceS.getNextValue() / 10.0f;
        out = out * outputGain + sib * sk * sk * activity;

        // espansore sulla voce: la stanza e i monitor nelle pause non fanno respirare la portante (anche SIBILANCE)
        const float va = std::abs (voice);
        gateEnv += (va > gateEnv ? gateAttack : gateRelease) * (va - gateEnv);
        const float below = gateEnv / expanderThreshold;
        out *= below < 1.0f ? jmax (expanderFloor, below * below) : 1.0f;

        const float lv = Decibels::decibelsToGain (12.0f * (levelS.getNextValue() - 5.0f) / 5.0f);
        const float dk = dryS.getNextValue() / 10.0f;
        const float y = out * lv + voice * dk * dk;
        maxOut = jmax (maxOut, std::abs (y));
        samples[i] = y;
    }
}

String ChannelVocoder::getDiagnostics() const
{
    int sounding = 0;
    for (auto& v : voices)
        sounding += v.note >= 0 ? 1 : 0;
    return "picco d'uscita " + String (Decibels::gainToDecibels (maxOut), 1) + " dBFS; voci che suonano alla fine: "
           + String (sounding) + "; blocchi della chitarra: " + String (guitarBlocks);
}
