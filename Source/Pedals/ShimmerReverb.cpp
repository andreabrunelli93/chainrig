#include "ShimmerReverb.h"

using namespace juce;

namespace
{
    // limite morbido del ritorno: L tanh(v / L). Con livelli normali (ritorno sotto 0,2) toglie meno dell'1%;
    // serve solo a contenere l'anello se qualcosa lo porta sopra 1 (ingresso fortissimo, DECAY e SHIMMER al massimo)
    constexpr double limit = 0.7;
    constexpr double loopHighPassHz = 120.0;   // senza, con -8va l'energia scende e si accumula nei bassi
}

const StringArray& ShimmerReverb::intervalNames()
{
    static const StringArray names { "+OCT", "+5TH", "+OCT +5TH", "-OCT" };   // nuovi solo in fondo: i preset salvano l'indice
    return names;
}

ShimmerReverb::Info ShimmerReverb::getInfo()
{
    Info i;
    i.identifier = "ChainRig Shimmer Reverb";
    i.name = "Shimmer MoonShine";   // nome scelto dall'utente; identificatore neutro
    i.descriptiveName = "Shimmer reverb: hall reverb with an octave shifter in the feedback loop (built-in)";
    i.category = "Reverb";
    i.menuCategory = "Reverb";
    i.uniqueId = 0x53484d31;   // "SHM1"
    i.oversamplingOrder = 0;   // nessuna non linearità da proteggere (il limite morbido lavora raramente)
    i.stereoOutput = true;

    i.look.enclosureTop = Colour (0xfff1f3f8);
    i.look.enclosureBottom = Colour (0xffc9cfdc);
    i.look.ink = Colour (0xff2f3f6b);
    i.look.knob = Colour (0xff1d2236);
    i.look.pointer = Colour (0xfff1f3f8);
    i.look.led = Colour (0xffb98cff);
    i.look.brushed = false;
    i.look.subtitle = "SHIMMER REVERB";
    i.look.emblem = Artwork::octaveAurora();
    i.look.wear = 0.08f;
    return i;
}

ReverbEngine::Voicing ShimmerReverb::voicing()
{
    // la voce Hall di HugeSky com'era prima del ritocco del 12/12 (il guadagno d'anello è misurato su questa),
    // copiata: il plugin di un pedale compila
    // solo il proprio .cpp
    ReverbEngine::Voicing v;
    v.preDelayMs = 0.0;
    v.lineMinMs = 28.0; v.lineMaxMs = 150.0;
    v.diffuserMs = { 1.3, 2.1, 3.4, 5.3, 8.1, 11.9 };
    v.diffusion = 0.72;
    v.lowRatio = 1.17;  v.lowCornerHz = 400.0;
    v.highRatio = 0.64; v.highCornerHz = 6500.0;
    v.inputHighPassHz = 70.0; v.inputHighPassQ = 0.6;
    v.toneShelfHz = 5500.0; v.toneShelfDb = -9.0;
    v.wetGain = 1.41;
    v.modulationMs = 0.3;
    return v;
}

ShimmerReverb::ShimmerReverb() : PedalProcessor (getInfo())
{
    decay    = addKnob ("decay",   "Decay",   6.0f);   // 3,1 s
    shimmer  = addKnob ("shimmer", "Shimmer", 5.0f);
    tone     = addKnob ("tone",    "Tone",    5.0f);
    mod      = addKnob ("mod",     "Mod",     3.0f);
    mix      = addKnob ("mix",     "Mix",     4.0f);
    interval = addSelector ("interval", "Interval", intervalNames(), 0);
}

double ShimmerReverb::getTailLengthSeconds() const
{
    // l'anello allunga la coda: con SHIMMER alto le copie continuano a rientrare
    return decaySeconds (decay->get()) * (1.2 + 0.3 * shimmer->get());
}

/** Fattore che rende il guadagno d'anello indipendente dal T60. Ogni campione che entra nella FDN gira
    nelle 16 linee perdendo g^2 di energia a ogni passaggio (g = 10^(-3 d / T60), d = giro medio con il
    passa-tutto): l'energia totale del bagnato è circa wetGain^2 / (1 - g^2), metà nella somma mono
    (sinistra e destra non correlate). Il ritorno viene moltiplicato per la radice dell'inverso. */
double ShimmerReverb::loopNormalisation (double t60) const
{
    const auto v = voicing();
    double meanLoop = 0.0;
    for (int i = 0; i < ReverbEngine::lines; ++i)
    {
        const double ms = v.lineMinMs * std::pow (v.lineMaxMs / v.lineMinMs, (double) i / (ReverbEngine::lines - 1));
        meanLoop += ms * 0.001 * (1.0 + 0.19 + 0.011 * i);   // linea + passa-tutto nella linea (ReverbEngine::applyVoicing)
    }
    meanLoop /= ReverbEngine::lines;
    const double g2 = std::pow (10.0, -6.0 * meanLoop / jmax (0.05, t60));
    return std::sqrt (2.0 * (1.0 - g2)) / v.wetGain;
}

/** La stima sopra non basta: misurato ad anello aperto (CHAINRIG_LAB_PATH=1, rumore 100 Hz-2 kHz a -18 dBFS,
    SHIMMER 10, TONE 10, 3/12) il guadagno d'anello in potenza cresceva con DECAY, 0,117 (0) … 0,879 (10),
    uguale per tutti gli intervalli. Correzione dalla tabella: con TONE 10 l'anello vale 0,9 a qualunque DECAY,
    con TONE più basso meno (il passa-basso e l'inclinazione del bagnato tolgono energia). */
double ShimmerReverb::measuredCorrection (double decayKnob)
{
    static constexpr double power[] = { 0.117, 0.196, 0.293, 0.400, 0.507, 0.600, 0.688, 0.755, 0.814, 0.851, 0.879 };
    const double x = jlimit (0.0, 10.0, decayKnob);
    const int i = jmin (9, (int) x);
    const double p = power[i] + (x - i) * (power[i + 1] - power[i]);
    return std::sqrt (0.9025 / p);   // 0,9025 = 0,95^2, il guadagno senza correzione
}

void ShimmerReverb::prepareCircuit (double rate)
{
    sampleRate = rate;
    labPath = SystemStats::getEnvironmentVariable ("CHAINRIG_LAB_PATH", "0").getIntValue();
    engine.prepare (rate);
    engine.setVoicing (voicing());
    shifterA.prepare (rate);
    shifterB.prepare (rate);
    loopHighPass.set (true, loopHighPassHz, 0.7071, rate);
    loopHighPass.reset();
    loopLowPass.reset();
    feedback = 0.0f;
    currentInterval = -1;
    lastTone = -1.0;

    dryGain.reset (rate, 0.05);
    wetGain.reset (rate, 0.05);
    loopGain.reset (rate, 0.05);
    updateControls();
    dryGain.setCurrentAndTargetValue (dryGain.getTargetValue());
    wetGain.setCurrentAndTargetValue (wetGain.getTargetValue());
    loopGain.setCurrentAndTargetValue (loopGain.getTargetValue());
}

void ShimmerReverb::updateControls()
{
    const int iv = jlimit (0, intervalNames().size() - 1, roundToInt (interval->get()));
    if (iv != currentInterval)
    {
        currentInterval = iv;
        // due trasposizioni insieme: ognuna a -3 dB (non correlate, la potenza totale resta quella di una)
        switch (iv)
        {
            case 1:  ratioA = std::exp2 (7.0 / 12.0); gainA = 1.0;  ratioB = 1.0; gainB = 0.0; break;
            case 2:  ratioA = 2.0; gainA = MathConstants<double>::sqrt2 * 0.5;
                     ratioB = std::exp2 (7.0 / 12.0); gainB = gainA; break;
            case 3:  ratioA = 0.5; gainA = 1.0;  ratioB = 1.0; gainB = 0.0; break;
            default: ratioA = 2.0; gainA = 1.0;  ratioB = 1.0; gainB = 0.0; break;
        }
        if (gainB == 0.0)
            shifterB.reset();
    }

    const double t60 = decaySeconds (decay->get());
    const double toneKnob = tone->get();
    engine.setControls (t60, 0.0, (toneKnob - 5.0) / 5.0, mod->get() / 10.0);
    if (! exactlyEqual (toneKnob, lastTone))
    {
        lastTone = toneKnob;
        // TONE: passa-basso dell'anello 2 kHz (0) … 12 kHz (10), esponenziale; 5 = 4,9 kHz
        loopLowPass.set (false, 2000.0 * std::pow (6.0, toneKnob / 10.0), 0.7071, sampleRate);
    }

    // SHIMMER: guadagno d'anello (ampiezza) 0 … 0,95 con TONE 10, indipendente da DECAY
    const double k = 0.95 * shimmer->get() / 10.0;
    loopGain.setTargetValue ((float) (k * loopNormalisation (t60) * measuredCorrection (decay->get())));

    // MIX come HugeSky: fino a metà sale il bagnato con l'asciutto pieno, poi scende l'asciutto
    const double mx = mix->get() / 10.0;
    dryGain.setTargetValue ((float) jmin (1.0, 2.0 * (1.0 - mx)));
    wetGain.setTargetValue ((float) jmin (1.0, 2.0 * mx));
}

void ShimmerReverb::processSample (float x, float& outL, float& outR) noexcept
{
    float l, r;
    engine.process (x + (labPath == 1 ? 0.0f : feedback), l, r);

    // ritorno: somma mono -> trasposizione -> filtri -> guadagno -> limite morbido
    const float m = 0.5f * (l + r);
    double s = gainA * shifterA.process (m, ratioA);
    if (gainB != 0.0)
        s += gainB * shifterB.process (m, ratioB);
    s = loopLowPass.process (loopHighPass.process (s));
    double v = s * (double) loopGain.getNextValue();
    if (std::abs (v) > 0.5 * limit)
        limiterHits.store (limiterHits.load (std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    if (std::abs (v) > (double) loopPeak.load (std::memory_order_relaxed))
        loopPeak.store ((float) std::abs (v), std::memory_order_relaxed);
    v = limit * std::tanh (v / limit);
    feedback = (float) v;

    if (labPath == 1)
    {
        outL = outR = feedback;
        return;
    }
    const float d = dryGain.getNextValue(), w = wetGain.getNextValue();
    outL = d * x + w * l;
    outR = d * x + w * r;
}

void ShimmerReverb::processCircuit (float* samples, int n)
{
    // non usato: il pedale è stereo (PedalProcessor chiama processCircuitStereo)
    updateControls();
    for (int i = 0; i < n; ++i)
    {
        float l, r;
        processSample (samples[i], l, r);
        samples[i] = l;
    }
}

void ShimmerReverb::processCircuitStereo (float* left, float* right, int n)
{
    updateControls();
    for (int i = 0; i < n; ++i)
        processSample (left[i], left[i], right[i]);
}

String ShimmerReverb::getDiagnostics() const
{
    return "T60 1 kHz " + String (decaySeconds (decay->get()), 2) + " s, anello picco "
         + String (loopPeak.load(), 3) + ", limite " + String (limiterHits.load());
}
