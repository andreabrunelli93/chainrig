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
    ReverbEngine::Voicing v;
    if (m == 2)   // Room
    {
        v.preDelayMs = 0.0;
        v.lineMinMs = 4.0;  v.lineMaxMs = 110.0;   // prima 3-25: risonanze nella coda
        v.diffuserMs = { 0.7, 1.1, 1.7, 2.5, 3.7, 5.3 };
        v.diffusion = 0.7;
        v.lowRatio = 1.09;  v.lowCornerHz = 400.0;
        v.highRatio = 0.78; v.highCornerHz = 6000.0;
        v.inputHighPassHz = 160.0; v.inputHighPassQ = 0.7;
        v.toneShelfHz = 6000.0; v.toneShelfDb = -14.0;
        v.wetGain = 1.88;
        v.modulationMs = 0.15;
    }
    else if (m == 1)   // Plate
    {
        v.preDelayMs = 0.0;
        v.lineMinMs = 6.0;  v.lineMaxMs = 130.0;   // prima 6-35: poche risonanze ben separate, suono metallico
        v.diffuserMs = { 0.7, 1.1, 1.7, 2.6, 3.9, 5.9 };
        v.diffusion = 0.75;
        v.lowRatio = 1.01;  v.lowCornerHz = 300.0;
        v.highRatio = 0.77; v.highCornerHz = 5000.0;
        v.inputHighPassHz = 200.0; v.inputHighPassQ = 0.55;
        v.toneShelfHz = 7000.0; v.toneShelfDb = -3.0;
        v.wetGain = 0.85;
        v.modulationMs = 0.2;
    }
    else          // Hall
    {
        v.preDelayMs = 0.0;   // le linee più corte (28 ms) danno già il ritardo misurato
        v.lineMinMs = 28.0; v.lineMaxMs = 150.0;
        v.diffuserMs = { 1.3, 2.1, 3.4, 5.3, 8.1, 11.9 };   // 6 diffusori: la coda è fitta da subito come nelle IR
        v.diffusion = 0.72;
        v.lowRatio = 1.17;  v.lowCornerHz = 400.0;
        v.highRatio = 0.64; v.highCornerHz = 6500.0;
        v.inputHighPassHz = 70.0; v.inputHighPassQ = 0.6;
        v.toneShelfHz = 5500.0; v.toneShelfDb = -9.0;
        v.wetGain = 1.41;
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
