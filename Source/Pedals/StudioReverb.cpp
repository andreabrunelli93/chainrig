#include "StudioReverb.h"
#include "Taper.h"

using namespace juce;

namespace
{
    // Shimmer: limite morbido del ritorno (come Shimmer MoonShine) e filtri dell'anello
    constexpr double loopLimit = 0.7;
    constexpr double loopHighPassHz = 120.0;
    constexpr double loopLowPassHz = 6000.0;    // fisso: l'originale non ha la manopola (scelta)
    constexpr double shimmerAmount = 0.6;       // guadagno d'anello in ampiezza (0,95 = quasi infinito): scelta, le IR non lo mostrano

    // Spring: catena dispersiva. Ogni passa-tutto ritarda di 1/(pi fc) le frequenze sotto fc (circa 0,3 ms
    // a 1 kHz) e quasi niente quelle sopra: la catena fa arrivare i bassi dopo gli acuti, come nelle IR
    // (energia al 10% nei primi 150 ms: ~30 ms a 200-500 Hz, ~20 a 0,6-2 kHz, ~12 sopra 2,5 kHz)
    constexpr double springCornerHz = 1000.0;   // con 48 stadi (StudioReverb::springStages)

    // Lo-Fi: passa-basso ripido sul bagnato (le IR hanno -4 dB a 4 kHz e -20 a 8 kHz) dopo una saturazione
    // leggera, poi bit ridotti (arrotondamento al gradino più vicino: il silenzio resta esatto). La parte
    // sporca non si misura da una IR: scelta
    constexpr double loFiCornerHz = 2900.0;
    constexpr double loFiDrive = 2.5;
    constexpr int loFiBits = 12;
}

const StringArray& StudioReverb::modeNames()
{
    // nuove modalità solo in fondo: i preset salvano l'indice
    static const StringArray names { "Hall", "Room", "Plate", "Church", "Spring", "Mod", "Lo-Fi", "Shimmer", "Plate 140" };
    return names;
}

StudioReverb::Info StudioReverb::getInfo()
{
    Info i;
    i.identifier = "ChainRig Studio Reverb";
    i.name = "Wall of Fame";   // nome scelto dall'utente; identificatore neutro
    i.descriptiveName = "Studio reverb with nine modes: hall, room, plate, church, spring, mod, lo-fi, shimmer and plate 140 (built-in)";
    i.category = "Reverb";
    i.menuCategory = "Reverb";
    i.uniqueId = 0x53525631;   // "SRV1"
    i.oversamplingOrder = 0;   // lineare: niente oversampling
    i.stereoOutput = true;

    i.look.enclosureTop = Colour (0xffb3202a);
    i.look.enclosureBottom = Colour (0xff7e1219);
    i.look.ink = Colour (0xfff4ead8);
    i.look.knob = Colour (0xff15110f);
    i.look.pointer = Colour (0xfff4ead8);
    i.look.led = Colour (0xffff3b30);
    i.look.brushed = false;
    i.look.subtitle = "REVERB";
    i.look.emblem = Artwork::starWall();
    i.look.wear = 0.25f;
    return i;
}

ReverbEngine::Voicing StudioReverb::voicingFor (int m)
{
    // valori tarati sulle IR del pedale di riferimento (nota locale), confrontate a parità di lunghezza
    // del file (le IR sono tagliate): T30 per ottava, energia per banda nei primi 0,5 s, correlazione
    // L/R per banda, accumulo dell'energia e inviluppo a finestre di 25 ms. Per i
    // livelli: bagnato alla stessa intensità in tutte le modalità con DECAY 5 (corde pizzicate, 3 s).
    ReverbEngine::Voicing v;
    if (m == 1)   // Room: entra subito (picco a 25 ms), presenza a 4 kHz, niente aria sopra 7 kHz
    {
        v.preDelayMs = 0.0;
        v.lineMinMs = 6.0;  v.lineMaxMs = 140.0;   // con 4-110 la coda aveva risonanze (dispersione 0,80 dB contro 0,30)
        v.diffuserMs = { 0.7, 1.1, 1.7, 2.5, 3.7, 5.3 };
        v.diffusion = 0.7;
        v.lowRatio = 0.93;  v.lowCornerHz = 400.0;
        v.highRatio = 0.97; v.highCornerHz = 6000.0;
        v.inputHighPassHz = 120.0; v.inputHighPassQ = 0.7;
        v.toneShelfHz = 7000.0; v.toneShelfDb = -17.0;
        v.peakHz = { 4000.0, 500.0 }; v.peakQ = { 0.9, 1.0 }; v.peakDb = { 3.3, -1.0 };
        v.sideGain = 0.93; v.lowSideGain = 0.88;
        v.wetGain = 1.279;
        v.modulationMs = 0.15;
    }
    else if (m == 2)   // Plate: denso da subito, molto chiaro, pochi bassi
    {
        v.preDelayMs = 2.0;
        v.lineMinMs = 4.0;  v.lineMaxMs = 130.0;
        v.diffuserMs = { 0.49, 0.77, 1.19, 1.82, 2.73, 4.13 };
        v.diffusion = 0.75;
        v.lowRatio = 1.01;  v.lowCornerHz = 300.0;
        v.highRatio = 0.8;  v.highCornerHz = 5000.0;
        v.inputHighPassHz = 180.0; v.inputHighPassQ = 0.6;
        v.toneShelfHz = 2000.0; v.toneShelfDb = -4.0;
        v.peakHz = { 4000.0, 400.0 }; v.peakQ = { 1.2, 0.7 }; v.peakDb = { -1.0, -3.3 };
        v.sideGain = 0.86; v.lowSideGain = 0.86;
        v.wetGain = 1.225;
        v.modulationMs = 0.2;
    }
    else if (m == 3)   // Church: parte a 37 ms e si riempie in circa 200 ms (entrata lenta)
    {
        v.preDelayMs = 3.0;
        v.lineMinMs = 30.0; v.lineMaxMs = 200.0;
        v.diffuserMs = { 1.55, 2.65, 4.45, 6.85, 10.55, 15.95 };
        v.diffusion = 0.75;
        v.lowRatio = 0.93;  v.lowCornerHz = 400.0;
        v.highRatio = 0.72; v.highCornerHz = 3500.0;
        v.inputHighPassHz = 60.0; v.inputHighPassQ = 0.6;
        v.toneShelfHz = 7000.0; v.toneShelfDb = -17.0;
        v.peakHz = { 4500.0, 250.0 }; v.peakQ = { 1.2, 1.0 }; v.peakDb = { 4.3, -2.0 };
        v.sideGain = 0.92; v.lowSideGain = 0.85;
        v.swellMs = 140.0; v.swellCurve = 0.7;
        v.wetGain = 0.738;
        v.modulationMs = 0.3;
    }
    else if (m == spring)   // Spring: entra a 11 ms, banda media in avanti (2 kHz), coda corta; bassi in ritardo (springDisperse)
    {
        v.preDelayMs = 6.0;
        v.lineMinMs = 5.0;  v.lineMaxMs = 85.0;
        v.diffuserMs = { 0.28, 0.44, 0.68, 1.0, 1.48, 2.12 };
        v.diffusion = 0.65;
        v.lowRatio = 1.15;  v.lowCornerHz = 400.0;
        v.highRatio = 0.8;  v.highCornerHz = 5000.0;
        v.inputHighPassHz = 60.0; v.inputHighPassQ = 0.6;
        v.toneShelfHz = 7000.0; v.toneShelfDb = -9.0;
        v.peakHz = { 2200.0, 300.0 }; v.peakQ = { 1.2, 1.0 }; v.peakDb = { 7.4, 2.2 };
        v.sideGain = 0.9; v.lowSideGain = 0.7;
        v.wetGain = 0.623;
        v.modulationMs = 0.2;
    }
    else if (m == modulated)   // Mod: entra a 15 ms, linee che si muovono molto (chorus nella coda)
    {
        v.preDelayMs = 9.0;
        v.lineMinMs = 6.0;  v.lineMaxMs = 90.0;
        v.diffuserMs = { 0.6, 0.96, 1.56, 2.46, 3.78, 5.64 };
        v.diffusion = 0.72;
        v.lowRatio = 0.9;   v.lowCornerHz = 400.0;
        v.highRatio = 0.7;  v.highCornerHz = 5000.0;
        v.inputHighPassHz = 115.0; v.inputHighPassQ = 0.6;
        v.toneShelfHz = 6000.0; v.toneShelfDb = -7.0;
        v.peakHz = { 2000.0, 4000.0 }; v.peakQ = { 1.0, 1.0 }; v.peakDb = { -1.5, -1.0 };
        v.sideGain = 0.95; v.lowSideGain = 0.9;
        v.wetGain = 0.445;
        v.modulationMs = 0.7;   // con modulationFor = 1: ±0,7 ms a 0,3-1,5 Hz, fino a ±11 cent (scelta: le IR non mostrano la modulazione)
    }
    else if (m == loFi)   // Lo-Fi: una Hall media che entra a 18 ms, poi lo sporco fuori dal motore (loFiDirt)
    {
        v.preDelayMs = 0.0;
        v.lineMinMs = 18.0; v.lineMaxMs = 150.0;
        v.diffuserMs = { 1.3, 2.1, 3.4, 5.3, 8.1, 11.9 };
        v.diffusion = 0.72;
        v.lowRatio = 1.0;   v.lowCornerHz = 400.0;
        v.highRatio = 0.9;  v.highCornerHz = 5000.0;
        v.inputHighPassHz = 100.0; v.inputHighPassQ = 0.6;
        v.toneShelfHz = 7000.0; v.toneShelfDb = 0.0;
        v.peakHz = { 2000.0, 1000.0 }; v.peakQ = { 1.0, 1.0 }; v.peakDb = { -1.0, 0.0 };
        v.sideGain = 0.95; v.lowSideGain = 0.9;
        v.wetGain = 1.158;
        v.modulationMs = 0.3;
    }
    else if (m == shimmer)   // Shimmer: Hall lunga e chiara, ottava sopra nell'anello (shimmerReturn)
    {
        v.preDelayMs = 0.0;
        v.lineMinMs = 30.0; v.lineMaxMs = 150.0;
        v.diffuserMs = { 1.3, 2.1, 3.4, 5.3, 8.1, 11.9 };
        v.diffusion = 0.72;
        v.lowRatio = 1.05;  v.lowCornerHz = 400.0;
        v.highRatio = 0.8;  v.highCornerHz = 3000.0;
        v.inputHighPassHz = 65.0; v.inputHighPassQ = 0.6;
        v.toneShelfHz = 7000.0; v.toneShelfDb = -6.5;
        v.peakHz = { 4000.0, 500.0 }; v.peakQ = { 1.0, 1.0 }; v.peakDb = { -1.5, -1.3 };
        v.sideGain = 0.95; v.lowSideGain = 0.9;
        v.wetGain = 0.952;
        v.modulationMs = 0.3;
    }
    else if (m == plate140)   // Plate 140: piastra senza bassi, chiara sopra, densa da subito (entra a 8 ms)
    {
        v.preDelayMs = 3.0;
        v.lineMinMs = 4.0;  v.lineMaxMs = 120.0;
        v.diffuserMs = { 0.49, 0.77, 1.19, 1.82, 2.73, 4.13 };
        v.diffusion = 0.75;
        v.lowRatio = 0.8;   v.lowCornerHz = 150.0;
        v.highRatio = 0.7;  v.highCornerHz = 5000.0;
        v.inputHighPassHz = 180.0; v.inputHighPassQ = 0.6;
        v.toneShelfHz = 5000.0; v.toneShelfDb = -3.0;
        v.sideGain = 0.95; v.lowSideGain = 0.9;
        v.wetGain = 0.941;
        v.modulationMs = 0.2;
    }
    else          // Hall: parte a 42 ms, pieno a 100 ms, bassi in comune tra sinistra e destra
    {
        v.preDelayMs = 12.0;
        v.lineMinMs = 30.0; v.lineMaxMs = 150.0;
        v.diffuserMs = { 1.3, 2.1, 3.4, 5.3, 8.1, 11.9 };
        v.diffusion = 0.72;
        v.lowRatio = 1.05;  v.lowCornerHz = 400.0;
        v.highRatio = 0.67; v.highCornerHz = 7000.0;
        v.inputHighPassHz = 90.0; v.inputHighPassQ = 0.6;
        v.toneShelfHz = 5500.0; v.toneShelfDb = -9.5;
        v.sideGain = 0.9; v.lowSideGain = 0.7;
        v.wetGain = 1.200;
        v.modulationMs = 0.3;
    }
    v.sideSplitHz = 250.0;
    return v;
}

StudioReverb::StudioReverb() : PedalProcessor (getInfo())
{
    decay        = addKnob ("decay", "Decay", 5.0f);   // Church 4,9 s, Room 1,7 s
    tone         = addKnob ("tone",  "Tone",  5.0f);
    level        = addKnob ("level", "Level", 4.0f);
    mode         = addSelector ("mode", "Mode", modeNames(), 0);
    longPreDelay = addSwitch ("predelay", "Long pre-delay", false);
    duck         = addKnob ("duck",  "Duck",  0.0f);
}

/** Preset di fabbrica (12/12). Tempi con la curva della DECAY per modalità (T60 a 1 kHz tra parentesi). */
const std::vector<PedalProcessor::FactoryPreset>& StudioReverb::getFactoryPresets() const
{
    static const std::vector<FactoryPreset> presets
    {
        // le predefinite: Hall a metà (2,6 s), bagnato -8 dB sotto l'asciutto
        { "Studio Hall",   {} },

        // stanza piccola e asciutta, solo un po' d'aria intorno (1,1 s)
        { "Small Room",    { { "mode", room }, { "decay", 4 }, { "tone", 5.5f }, { "level", 3.5f } } },

        // piastra chiara per la voce: pre-delay lungo per lasciare le consonanti asciutte, si abbassa mentre canti (2,2 s)
        { "Vocal Plate",   { { "mode", plate }, { "decay", 4.5f }, { "tone", 6 }, { "level", 4 }, { "predelay", 1 }, { "duck", 4 } } },

        // chiesa lunga e un po' scura (11 s)
        { "Cathedral",     { { "mode", church }, { "decay", 7 }, { "tone", 4 }, { "level", 4.5f } } },

        // molla in avanti, da surf (2,3 s)
        { "Surf Spring",   { { "mode", spring }, { "decay", 5 }, { "tone", 6 }, { "level", 5 } } },

        // coda che si muove come un chorus (7 s)
        { "Chorus Hall",   { { "mode", modulated }, { "decay", 6 }, { "tone", 5 }, { "level", 4.5f } } },

        // stanza sporca e senza acuti (1,7 s)
        { "Lo-Fi Room",    { { "mode", loFi }, { "decay", 4 }, { "tone", 4.5f }, { "level", 5 } } },

        // tappeto con l'ottava sopra, pre-delay lungo (6,2 s)
        { "Shimmer Pad",   { { "mode", shimmer }, { "decay", 7 }, { "tone", 6 }, { "level", 5 }, { "predelay", 1 } } },

        // la piastra senza bassi, media (3,4 s)
        { "Vintage Plate", { { "mode", plate140 }, { "decay", 5.5f }, { "tone", 5 }, { "level", 4 } } },

        // Hall lunga che si apre solo nelle pause, per gli assoli (8 s)
        { "Ducked Wash",   { { "mode", hall }, { "decay", 8.5f }, { "tone", 4.5f }, { "level", 5.5f }, { "duck", 6 } } },
    };
    return presets;
}

double StudioReverb::getTailLengthSeconds() const
{
    // con lo Shimmer le copie continuano a rientrare: la coda dura di più
    const double extra = roundToInt (mode->get()) == shimmer ? 1.0 : 0.0;
    return decaySeconds (decay->get(), roundToInt (mode->get())) * (1.2 + extra) + 0.2;
}

/** Curva della DECAY dal secondo riferimento ("TC Electronic Hall of Fame 2 Impulse Responses" di anontone su
    TONE3000: IR a 21 s con la posizione della manopola nel nome, mono, 12/12). T60 a 1 kHz misurati sopra il
    rumore: Church 25/50/75/100% = 1,35/4,94/12,8/18,3 s (la forma comune C, in logaritmo con Hermite monotona;
    0% = 0,35 s è una scelta), Plate 0,83/6,86 (25/75%), Room 0,53/4,00, Spring 0,86/4,71, Lo-Fi 0,83/6,64,
    Mod 11,96 (75%), Shimmer 8,36 all'uscita (75%, con l'anello). Ogni modalità = s·C^p, con s e p dai due punti
    (esatti); Mod p 1; Shimmer s scelto sull'uscita misurata; Hall: i due file "D58" e "D80" sono lo stesso
    (5,84 s), posizione ignota: s preso a metà (6,9); Plate 140 non c'è: come la Plate. Prima: 0,4·30^(k/10) per
    tutte (0,94/2,19/5,13/12 s). */
double StudioReverb::decaySeconds (double knob, int mode) noexcept
{
    static constexpr double x[] = { 0.0, 2.5, 5.0, 7.5, 10.0 };
    static constexpr double y[] = { -1.04982, 0.30010, 1.58924, 2.54945, 2.90690 };   // ln T60 della Church
    static constexpr double m[] = { 0.53997, 0.52753, 0.44025, 0.20839, 0.14298 };
    static constexpr double scale[numModes] = { 0.537, 0.405, 0.626, 1.0, 0.686, 0.934, 0.629, 0.549, 0.626 };
    static constexpr double power[numModes] = { 1.0,   0.899, 0.939, 1.0, 0.756, 1.0,   0.925, 1.0,   0.939 };
    const int i = jlimit (0, numModes - 1, mode);
    return scale[i] * std::exp (power[i] * Taper::measured (x, y, m, knob));
}

/** Guadagno dell'anello dello Shimmer: shimmerAmount diviso la radice della potenza d'anello misurata ad
    anello aperto con guadagno 1 (CHAINRIG_LAB_PATH=2, rumore 100 Hz-2 kHz a -30 dBFS, TONE 5, 12/12; a -18 dBFS
    il limite morbido abbassava i valori alti). Tabella misurata con una prima versione della voce; con la voce finale la potenza
    è 0,78 volte (0,77-0,80 a ogni DECAY): l'anello vale ~0,28 in potenza (0,53 in ampiezza) costante.: senza,
    l'anello vale molto di più con DECAY alto (la coda accumula energia). */
double StudioReverb::shimmerLoopGain (double decaySecondsNow) const
{
    // tabella misurata con la curva di prima (T60 = 0,4·30^(k/10), k = indice): si entra con il T60
    static constexpr double power[] = { 0.0710, 0.1291, 0.2198, 0.3532, 0.5570, 0.8483, 1.2626, 1.8552, 2.7012, 3.9021, 5.5320 };
    const double x = jlimit (0.0, 10.0, 10.0 * std::log (jmax (0.01, decaySecondsNow) / 0.4) / std::log (30.0));
    const int i = jmin (9, (int) x);
    const double p = power[i] + (x - i) * (power[i + 1] - power[i]);
    // la tabella è stata misurata con il guadagno del bagnato della voce a 1,256 (è dentro l'uscita del motore,
    // quindi anche nell'anello): con un altro guadagno l'anello resta uguale
    static const double wetNow = voicingFor (shimmer).wetGain;
    return shimmerAmount / std::sqrt (p) * (1.256 / wetNow);
}

void StudioReverb::prepareCircuit (double rate)
{
    sampleRate = rate;
    engine.prepare (rate);
    ducker.prepare (rate);
    shifter.prepare (rate);
    loopHighPass.set (true, loopHighPassHz, 0.7071, rate);
    loopLowPass.set (false, loopLowPassHz, 0.7071, rate);
    const double t = std::tan (MathConstants<double>::pi * springCornerHz / rate);
    springCoef = (t - 1.0) / (t + 1.0);
    // Butterworth del 4° ordine: due sezioni con Q 0,541 e 1,307
    for (auto* f : { &loFiLeft, &loFiRight })
    {
        (*f)[0].set (false, loFiCornerHz, 0.5412, rate);
        (*f)[1].set (false, loFiCornerHz, 1.3066, rate);
    }
    currentMode = -1;
    wetGain.reset (rate, 0.05);
    wetGain.setCurrentAndTargetValue ((float) levelGain (level->get()));
    loopGain.reset (rate, 0.05);
    loopGain.setCurrentAndTargetValue ((float) shimmerLoopGain (decaySeconds (decay->get(), shimmer)));
    // solo per le prove: CHAINRIG_LAB_PATH=1 = solo bagnato (per misurare la risposta all'impulso),
    // 2 = Shimmer ad anello aperto con guadagno 1 (l'uscita è il ritorno)
    labPath = SystemStats::getEnvironmentVariable ("CHAINRIG_LAB_PATH", "0").getIntValue();
    dryGain = labPath != 0 ? 0.0f : 1.0f;
}

void StudioReverb::enterMode (int m)
{
    currentMode = m;
    engine.setVoicing (voicingFor (m));
    // niente stato vecchio delle parti fuori dal motore nella modalità nuova
    springState.fill (0.0);
    for (auto* f : { &loFiLeft, &loFiRight })
        for (auto& b : *f)
            b.reset();
    shifter.reset();
    loopHighPass.reset();
    loopLowPass.reset();
    feedback = 0.0f;
}

float StudioReverb::springDisperse (float x) noexcept
{
    double v = x;
    for (auto& s : springState)
    {
        const double y = springCoef * v + s;
        s = v - springCoef * y;
        v = y;
    }
    return (float) v;
}

void StudioReverb::loFiDirt (float& l, float& r) noexcept
{
    static constexpr double step = 1.0 / (double) (1 << (loFiBits - 1));
    auto dirt = [] (double x, std::array<Biquad, 2>& f)
    {
        const double sat = std::tanh (loFiDrive * x) / loFiDrive;
        const double y = f[1].process (f[0].process (sat));
        return (float) (step * std::round (y / step));
    };
    l = dirt (l, loFiLeft);
    r = dirt (r, loFiRight);
}

float StudioReverb::shimmerReturn (float l, float r) noexcept
{
    const double s = loopLowPass.process (loopHighPass.process (shifter.process (0.5f * (l + r), 2.0)));
    double v = s * (labPath == 2 ? 1.0 : (double) loopGain.getNextValue());
    if (std::abs (v) > (double) loopPeak.load (std::memory_order_relaxed))
        loopPeak.store ((float) std::abs (v), std::memory_order_relaxed);
    return (float) (loopLimit * std::tanh (v / loopLimit));
}

void StudioReverb::processCircuit (float* samples, int n)
{
    // non usato: il pedale è stereo (PedalProcessor chiama processCircuitStereo)
    std::vector<float> right (samples, samples + n);
    processCircuitStereo (samples, right.data(), n);
}

void StudioReverb::processCircuitStereo (float* left, float* right, int n)
{
    const int m = jlimit (0, numModes - 1, roundToInt (mode->get()));
    if (m != currentMode)
        enterMode (m);
    const double seconds = decaySeconds (decay->get(), m);
    engine.setControls (seconds, longPreDelay->get() > 0.5f ? longPreDelaySeconds : 0.0,
                        (tone->get() - 5.0) / 5.0, modulationFor (m));
    wetGain.setTargetValue ((float) levelGain (level->get()));
    loopGain.setTargetValue ((float) shimmerLoopGain (seconds));
    const float duckKnob = duck->get();

    for (int i = 0; i < n; ++i)
    {
        const float x = left[i];
        float l, r;
        if (m == spring)
            engine.process (springDisperse (x), l, r);
        else if (m == shimmer)
            engine.process (x + (labPath == 2 ? 0.0f : feedback), l, r);
        else
            engine.process (x, l, r);

        if (m == loFi)
            loFiDirt (l, r);
        else if (m == shimmer)
        {
            feedback = shimmerReturn (l, r);
            if (labPath == 2)
                l = r = feedback;
        }

        const float w = wetGain.getNextValue() * (float) ducker.process (x, duckKnob);
        left[i] = dryGain * x + w * l;
        right[i] = dryGain * x + w * r;
    }
}

String StudioReverb::getDiagnostics() const
{
    return "T60 1 kHz " + String (decaySeconds (decay->get(), roundToInt (mode->get())), 2) + " s";
}
