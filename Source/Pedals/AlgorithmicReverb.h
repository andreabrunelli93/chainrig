#pragma once

#include "PedalProcessor.h"
#include "ReverbEngine.h"
#include "Ducker.h"

//==============================================================================
/** Riverbero integrato (progetto originale, `ReverbEngine`), con le modalità tarate su IR misurate di
    un riverbero digitale da pedale (tempo di decadimento per banda, timbro, attacco, pre-delay:
    nota locale). Ingresso mono (sinistro), uscita stereo decorrelata. Comandi: DECAY (T60 a 1 kHz),
    PRE-DELAY, TONE, MOD, MIX, il selettore della modalità e DUCK (abbassa il bagnato mentre suoni o canti). */
class AlgorithmicReverb final : public PedalProcessor
{
public:
    AlgorithmicReverb();

    static Info getInfo();
    static ReverbEngine::Voicing voicingFor (int mode);
    static double decaySeconds (double knob) noexcept   { return 0.4 * std::pow (30.0, knob / 10.0); }

    double getTailLengthSeconds() const override;
    juce::String getDiagnostics() const override;

protected:
    void prepareCircuit (double rate) override;
    void processCircuit (float* samples, int n) override;
    void processCircuitStereo (float* left, float* right, int n) override;

private:
    BuiltInParameter* decay = nullptr;
    BuiltInParameter* preDelay = nullptr;
    BuiltInParameter* tone = nullptr;
    BuiltInParameter* mod = nullptr;
    BuiltInParameter* mix = nullptr;
    BuiltInParameter* mode = nullptr;
    BuiltInParameter* duck = nullptr;
    Ducker ducker;

    ReverbEngine engine;
    juce::SmoothedValue<float> dryGain, wetGain;
    int currentMode = -1;
};
