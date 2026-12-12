#include "AlgorithmicReverb.h"

using namespace juce;

AlgorithmicReverb::Info AlgorithmicReverb::getInfo()
{
    Info i;
    i.identifier = "ChainRig Algorithmic Reverb";
    i.name = "HugeSky";   // nome scelto dall'utente; identificatore neutro
    i.descriptiveName = "Algorithmic hall and plate reverb (built-in)";
    i.category = "Reverb";
    i.menuCategory = "Reverb";
    i.uniqueId = 0x52455631;   // "REV1"
    i.oversamplingOrder = 0;   // lineare: niente oversampling
    i.stereoOutput = true;

    i.look.enclosureTop = Colour (0xff1f2a44);
    i.look.enclosureBottom = Colour (0xff111827);
    i.look.ink = Colour (0xffe6ecf5);
    i.look.knob = Colour (0xff0d0f14);
    i.look.pointer = Colour (0xffe6ecf5);
    i.look.led = Colour (0xff6fb4ff);
    i.look.brushed = false;
    i.look.subtitle = "REVERB";
    i.look.emblem = Artwork::mountainSky();
    i.look.wear = 0.1f;
    return i;
}

ReverbEngine::Voicing AlgorithmicReverb::voicingFor (int m)
{
    // tarato sulle IR del pedale di riferimento (nota locale), file più lunghi (4,5 s) alla stessa T30 a 1 kHz:
    // T30 per ottava, energia per banda nei primi 0,5 s, correlazione L/R per banda, accumulo dell'energia nei
    // primi 300 ms e ruvidità della coda (spettro medio nel tempo). Ritoccato il 12/12: lo stereo era un filo in
    // controfase (correlazione -0,1 in ogni banda, il riferimento 0…+0,1 e +0,23 sotto 150 Hz nella Hall), la
    // Room si riempiva tardi e aveva modi fermi nella coda (suono metallico), la Plate qualche dB di medio-bassi
    // in più. I volumi con DECAY 6 sono quelli di prima (corda pizzicata).
    ReverbEngine::Voicing v;
    if (m == 2)   // Room
    {
        v.preDelayMs = 0.0;
        v.lineMinMs = 6.0;  v.lineMaxMs = 240.0;   // linee lunghe = più modi: con 4-110 la coda aveva risonanze ferme
        v.diffuserMs = { 0.28, 0.44, 0.68, 1.0, 1.48, 2.12 };   // corti: il 13% dell'energia nei primi 20 ms
        v.diffusion = 0.7;
        v.loopDiffusion = 0.4;
        v.lowRatio = 1.09;  v.lowCornerHz = 400.0;
        v.highRatio = 0.5;  v.highCornerHz = 9000.0;
        v.inputHighPassHz = 100.0; v.inputHighPassQ = 0.7;
        v.toneShelfHz = 6000.0; v.toneShelfDb = -13.0;
        v.peakHz = { 300.0, 2200.0 }; v.peakQ = { 0.9, 0.9 }; v.peakDb = { -2.8, 1.8 };
        v.sideGain = 0.88; v.lowSideGain = 1.0;
        v.wetGain = 3.70;
        v.modulationMs = 0.6;   // con MOD 3: ±0,33 ms in tutto, sposta i modi senza sentirsi come un chorus
    }
    else if (m == 1)   // Plate
    {
        v.preDelayMs = 0.0;
        v.lineMinMs = 6.0;  v.lineMaxMs = 180.0;   // prima 6-35: poche risonanze ben separate, suono metallico
        v.diffuserMs = { 0.49, 0.77, 1.19, 1.82, 2.73, 4.13 };
        v.diffusion = 0.75;
        v.lowRatio = 1.01;  v.lowCornerHz = 300.0;
        v.highRatio = 0.8;  v.highCornerHz = 5000.0;
        v.inputHighPassHz = 150.0; v.inputHighPassQ = 0.55;
        v.toneShelfHz = 7000.0; v.toneShelfDb = -3.0;
        v.peakHz = { 320.0, 8000.0 }; v.peakQ = { 0.7, 1.2 }; v.peakDb = { -2.6, 0.6 };
        v.sideGain = 0.86; v.lowSideGain = 0.86;
        v.wetGain = 1.395;
        v.modulationMs = 0.5;
    }
    else          // Hall
    {
        v.preDelayMs = 0.0;   // le linee più corte (28 ms) danno già il ritardo misurato
        v.lineMinMs = 28.0; v.lineMaxMs = 150.0;
        v.diffuserMs = { 1.1, 1.8, 2.9, 4.5, 6.9, 10.1 };   // 6 diffusori: la coda è fitta da subito come nelle IR
        v.diffusion = 0.72;
        v.lowRatio = 1.17;  v.lowCornerHz = 400.0;
        v.highRatio = 0.64; v.highCornerHz = 6500.0;
        v.inputHighPassHz = 60.0; v.inputHighPassQ = 0.6;
        v.toneShelfHz = 5500.0; v.toneShelfDb = -7.5;
        v.peakHz = { 4000.0, 1000.0 }; v.peakQ = { 1.0, 1.0 }; v.peakDb = { -0.9, 0.0 };
        v.sideGain = 0.92; v.lowSideGain = 0.7; v.sideSplitHz = 150.0;   // bassi in parte comuni a L e R
        v.wetGain = 1.545;
        v.modulationMs = 0.3;
    }
    return v;
}

AlgorithmicReverb::AlgorithmicReverb() : PedalProcessor (getInfo())
{
    decay    = addKnob ("decay",    "Decay",     6.0f);   // 3,1 s
    preDelay = addKnob ("predelay", "Pre-delay", 0.0f);   // 0 … 250 ms in più
    tone     = addKnob ("tone",     "Tone",      5.0f);
    mod      = addKnob ("mod",      "Mod",       3.0f);
    mix      = addKnob ("mix",      "Mix",       3.0f);
    mode     = addSelector ("mode", "Mode", { "Hall", "Plate", "Room" }, 0);   // nuove modalità solo in fondo: i preset salvano l'indice
    duck     = addKnob ("duck",     "Duck",      0.0f);   // dopo tutti gli altri: l'ordine dei parametri non cambia
}

double AlgorithmicReverb::getTailLengthSeconds() const
{
    return decaySeconds (decay->get()) * 1.2;
}

void AlgorithmicReverb::prepareCircuit (double rate)
{
    engine.prepare (rate);
    ducker.prepare (rate);
    currentMode = -1;
    dryGain.reset (rate, 0.05);
    wetGain.reset (rate, 0.05);
    const double m = mix->get() / 10.0;
    dryGain.setCurrentAndTargetValue ((float) jmin (1.0, 2.0 * (1.0 - m)));
    wetGain.setCurrentAndTargetValue ((float) jmin (1.0, 2.0 * m));
}

void AlgorithmicReverb::processCircuit (float* samples, int n)
{
    // non usato: il pedale è stereo (PedalProcessor chiama processCircuitStereo)
    std::vector<float> right (samples, samples + n);
    processCircuitStereo (samples, right.data(), n);
}

void AlgorithmicReverb::processCircuitStereo (float* left, float* right, int n)
{
    const int m = roundToInt (mode->get());
    if (m != currentMode)
    {
        currentMode = m;
        engine.setVoicing (voicingFor (m));
    }
    engine.setControls (decaySeconds (decay->get()), preDelay->get() / 10.0 * 0.25,
                        (tone->get() - 5.0) / 5.0, mod->get() / 10.0);

    // MIX: fino a metà sale il bagnato con l'asciutto pieno, poi scende l'asciutto (10 = solo bagnato)
    const double mx = mix->get() / 10.0;
    dryGain.setTargetValue ((float) jmin (1.0, 2.0 * (1.0 - mx)));
    wetGain.setTargetValue ((float) jmin (1.0, 2.0 * mx));
    const float duckKnob = duck->get();

    for (int i = 0; i < n; ++i)
    {
        const float x = left[i];
        float l, r;
        engine.process (x, l, r);
        const float d = dryGain.getNextValue(), w = wetGain.getNextValue() * (float) ducker.process (x, duckKnob);
        left[i] = d * x + w * l;
        right[i] = d * x + w * r;
    }
}

String AlgorithmicReverb::getDiagnostics() const
{
    return "T60 1 kHz " + String (decaySeconds (decay->get()), 2) + " s";
}
