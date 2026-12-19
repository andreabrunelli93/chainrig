#include "Pedals.h"
#include "TransparentDrive.h"
#include "OtaCompressor.h"
#include "OpAmpOverdrive.h"
#include "OpAmpDistortion.h"
#include "SlewDistortion.h"
#include "TransistorFuzz.h"
#include "TwoTransistorFuzz.h"
#include "DiscreteOpAmpDrive.h"
#include "JfetBooster.h"
#include "InductorWah.h"
#include "JfetPhaser.h"
#include "OpticalVibe.h"
#include "BbdFlanger.h"
#include "EnvelopeFilter.h"
#include "GraphicEqualizer.h"
#include "BbdChorus.h"
#include "StereoChorus.h"
#include "VcaCompressor.h"
#include "TapeMachine.h"
#include "TapeEcho.h"
#include "VcaTremolo.h"
#include "PitchPedal.h"
#include "PolyOctaver.h"
#include "AutoSwell.h"
#include "NoiseGate.h"
#include "AlgorithmicReverb.h"
#include "ShimmerReverb.h"
#include "StudioReverb.h"
#include "RainbowConsole.h"
#include "SpectralFreeze.h"
#include "AnalogDelay.h"
#include "DigitalDelay.h"
#include "VocalStrip.h"
#include "AcousticPreamp.h"
#include "VocalDoubler.h"
#include "LoFiVoice.h"
#include "ChannelVocoder.h"
#include "PitchCorrector.h"
#include "VocalHarmonizer.h"

namespace Pedals
{
    const std::vector<Entry>& all()
    {
        static const std::vector<Entry> entries
        {
            { TransparentDrive::getInfo(), [] { return std::make_unique<TransparentDrive>(); } },
            { OtaCompressor::getInfo(),    [] { return std::make_unique<OtaCompressor>(); } },
            { VcaCompressor::getInfo(),    [] { return std::make_unique<VcaCompressor>(); } },
            { OpAmpOverdrive::getInfo(),   [] { return std::make_unique<OpAmpOverdrive>(); } },
            { OpAmpDistortion::getInfo(),  [] { return std::make_unique<OpAmpDistortion>(); } },
            { SlewDistortion::getInfo(),   [] { return std::make_unique<SlewDistortion>(); } },
            { TransistorFuzz::getInfo(),   [] { return std::make_unique<TransistorFuzz>(); } },
            { TwoTransistorFuzz::getInfo(), [] { return std::make_unique<TwoTransistorFuzz>(); } },
            { DiscreteOpAmpDrive::getInfo(), [] { return std::make_unique<DiscreteOpAmpDrive>(); } },
            { JfetBooster::getInfo(),      [] { return std::make_unique<JfetBooster>(); } },
            { InductorWah::getInfo(),      [] { return std::make_unique<InductorWah>(); } },
            { EnvelopeFilter::getInfo(),   [] { return std::make_unique<EnvelopeFilter>(); } },
            { GraphicEqualizer::getInfo(), [] { return std::make_unique<GraphicEqualizer>(); } },
            { BbdChorus::getInfo(),        [] { return std::make_unique<BbdChorus>(); } },
            { StereoChorus::getInfo(),     [] { return std::make_unique<StereoChorus>(); } },
            { BbdFlanger::getInfo(),       [] { return std::make_unique<BbdFlanger>(); } },
            { JfetPhaser::getInfo(),       [] { return std::make_unique<JfetPhaser>(); } },
            { OpticalVibe::getInfo(),      [] { return std::make_unique<OpticalVibe>(); } },
            { VcaTremolo::getInfo(),       [] { return std::make_unique<VcaTremolo>(); } },
            { TapeMachine::getInfo(),      [] { return std::make_unique<TapeMachine>(); } },
            { TapeEcho::getInfo(),         [] { return std::make_unique<TapeEcho>(); } },
            { PitchPedal::getInfo(),       [] { return std::make_unique<PitchPedal>(); } },
            { PolyOctaver::getInfo(),      [] { return std::make_unique<PolyOctaver>(); } },
            { AutoSwell::getInfo(),        [] { return std::make_unique<AutoSwell>(); } },
            { NoiseGate::getInfo(),        [] { return std::make_unique<NoiseGate>(); } },
            { AlgorithmicReverb::getInfo(), [] { return std::make_unique<AlgorithmicReverb>(); } },
            { ShimmerReverb::getInfo(),    [] { return std::make_unique<ShimmerReverb>(); } },
            { StudioReverb::getInfo(),     [] { return std::make_unique<StudioReverb>(); } },
            { RainbowConsole::getInfo(),   [] { return std::make_unique<RainbowConsole>(); } },
            { SpectralFreeze::getInfo(),   [] { return std::make_unique<SpectralFreeze>(); } },
            { AnalogDelay::getInfo(),      [] { return std::make_unique<AnalogDelay>(); } },
            { DigitalDelay::getInfo(),     [] { return std::make_unique<DigitalDelay>(); } },
            { PitchCorrector::getInfo(),   [] { return std::make_unique<PitchCorrector>(); } },
            { AcousticPreamp::getInfo(),   [] { return std::make_unique<AcousticPreamp>(); } },
            { VocalStrip::getInfo(),       [] { return std::make_unique<VocalStrip>(); } },
            { VocalDoubler::getInfo(),     [] { return std::make_unique<VocalDoubler>(); } },
            { LoFiVoice::getInfo(),        [] { return std::make_unique<LoFiVoice>(); } },
            { ChannelVocoder::getInfo(),   [] { return std::make_unique<ChannelVocoder>(); } },
            { VocalHarmonizer::getInfo(),  [] { return std::make_unique<VocalHarmonizer>(); } },
        };
        return entries;
    }

    const Entry* find (const juce::String& identifier)
    {
        for (auto& e : all())
            if (e.info.identifier == identifier)
                return &e;
        return nullptr;
    }
}
