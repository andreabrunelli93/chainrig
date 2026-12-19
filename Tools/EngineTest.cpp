// Prova del motore (Engine) senza interfaccia e senza scheda audio vera: una scheda finta con 2 ingressi
// e 4 uscite, il cui callback lo chiama questo programma, blocco per blocco.
//
//   CHAINRIG_TEST_HOME=/tmp/qualcosa-chainrig-engine-test CHAINRIG_NO_AUDIO_DEVICE=1 engine_test [cartella-preset]
//
// CHAINRIG_TEST_HOME (vedi Paths.h) sposta impostazioni, registro, preset e registrazioni in una cartella di
// prova: il programma rifiuta di partire senza, e si ferma subito se le impostazioni finiscono altrove.
// (HOME non basta: su macOS JUCE non la legge.) I preset eventualmente passati vengono copiati lì e caricati
// come prova di compatibilità (la catena della chitarra deve restare uguale).

#include "../Source/Engine.h"
#include "../Source/BuiltIns.h"
#include "../Source/Pedals/PedalProcessor.h"
#include "../Source/Pedals/StudioReverb.h"
#include "../Source/Pedals/LoFiVoice.h"
#include "../Source/Pedals/ChannelVocoder.h"
#include "../Source/Pedals/SpectralFreeze.h"
#include "../Source/Pedals/OpticalVibe.h"
#include "../Source/Pedals/TwoTransistorFuzz.h"
#include "../Source/Pedals/DiscreteOpAmpDrive.h"
#include "../Source/Pedals/AcousticPreamp.h"
#include "../Source/Pedals/Expression.h"
#include "../Source/Pedals/MidiKeyboard.h"
#include "../Source/Paths.h"
#include "../Source/LinkSync.h"
#include <juce_audio_formats/juce_audio_formats.h>

using namespace juce;

namespace
{
    constexpr int blockSize = 128;
    constexpr double sampleRate = 48000.0;
    int failures = 0;

    void expect (bool condition, const String& what)
    {
        std::cout << (condition ? "  ok    " : "  FAIL  ") << what << std::endl;
        if (! condition)
            ++failures;
    }

    //==============================================================================
    struct FakeDevice final : public AudioIODevice
    {
        // "Monitor": come un monitor HDMI/DisplayPort, 2 uscite e nessun ingresso
        explicit FakeDevice (const String& deviceName = "Test device") : AudioIODevice (deviceName, "Test"), monitor (deviceName == "Monitor") {}
        ~FakeDevice() override   { stop(); }

        StringArray getOutputChannelNames() override   { return monitor ? StringArray { "Out 1", "Out 2" } : StringArray { "Out 1", "Out 2", "Out 3", "Out 4" }; }
        StringArray getInputChannelNames() override    { return monitor ? StringArray() : StringArray { "In 1", "In 2" }; }
        const bool monitor;
        Array<double> getAvailableSampleRates() override { return { sampleRate }; }
        Array<int> getAvailableBufferSizes() override  { return { blockSize }; }
        int getDefaultBufferSize() override            { return blockSize; }

        String open (const BigInteger& ins, const BigInteger& outs, double, int) override
        {
            activeIns = monitor ? BigInteger() : ins & BigInteger (3);
            activeOuts = outs & BigInteger (monitor ? 3 : 15);
            opened = true;
            return {};
        }

        void close() override                          { stop(); opened = false; }
        bool isOpen() override                         { return opened; }

        void start (AudioIODeviceCallback* cb) override
        {
            if (cb != nullptr)
            {
                cb->audioDeviceAboutToStart (this);
                callback = cb;
            }
        }

        void stop() override
        {
            if (auto* cb = std::exchange (callback, nullptr))
                cb->audioDeviceStopped();
        }

        // di solito "non suona": così le dissolvenze di rewire() non aspettano un callback che arriva solo da qui.
        // Con playing = true rewire() aspetta (fino alla scadenza) e poi rialza solo la catena cambiata.
        bool isPlaying() override                      { return playing; }
        bool playing = false;
        String getLastError() override                 { return {}; }
        int getCurrentBufferSizeSamples() override     { return blockSize; }
        double getCurrentSampleRate() override         { return sampleRate; }
        int getCurrentBitDepth() override              { return 32; }
        BigInteger getActiveOutputChannels() const override { return activeOuts; }
        BigInteger getActiveInputChannels() const override  { return activeIns; }
        int getOutputLatencyInSamples() override       { return 0; }
        int getInputLatencyInSamples() override        { return 0; }

        /** in: 2 canali; out: 4 canali (quelli non attivi restano a zero). Lunghezza multipla del blocco. */
        void run (const AudioBuffer<float>& in, AudioBuffer<float>& out)
        {
            out.clear();
            jassert (callback != nullptr);

            for (int pos = 0; pos + blockSize <= in.getNumSamples(); pos += blockSize)
            {
                std::vector<const float*> ins;
                std::vector<float*> outs;

                for (int ch = 0; ch < 2; ++ch)
                    if (activeIns[ch])
                        ins.push_back (in.getReadPointer (ch, pos));

                for (int ch = 0; ch < 4; ++ch)
                    if (activeOuts[ch])
                        outs.push_back (out.getWritePointer (ch, pos));

                callback->audioDeviceIOCallbackWithContext (ins.data(), (int) ins.size(), outs.data(), (int) outs.size(),
                                                            blockSize, {});
            }
        }

        BigInteger activeIns, activeOuts;
        bool opened = false;
        AudioIODeviceCallback* callback = nullptr;
    };

    FakeDevice* currentDevice = nullptr;

    struct FakeType final : public AudioIODeviceType
    {
        FakeType() : AudioIODeviceType ("Test") {}
        void scanForDevices() override                                   {}
        StringArray getDeviceNames (bool) const override                 { return { "Test device", "Monitor" }; }
        int getDefaultDeviceIndex (bool) const override                  { return 0; }
        int getIndexOfDevice (AudioIODevice* d, bool) const override     { return d != nullptr && d->getName() == "Monitor" ? 1 : 0; }
        bool hasSeparateInputsAndOutputs() const override                { return false; }

        AudioIODevice* createDevice (const String& outputName, const String&) override
        {
            currentDevice = new FakeDevice (outputName.isNotEmpty() ? outputName : String ("Test device"));
            return currentDevice;
        }
    };

    //==============================================================================
    void pump (int ms = 100)
    {
        MessageManager::getInstance()->runDispatchLoopUntil (ms);
    }

    AudioBuffer<float> signals (int numSamples, std::function<float (int)> guitar, std::function<float (int)> voice)
    {
        AudioBuffer<float> in (2, numSamples);
        for (int i = 0; i < numSamples; ++i)
        {
            in.setSample (0, i, guitar != nullptr ? guitar (i) : 0.0f);
            in.setSample (1, i, voice != nullptr ? voice (i) : 0.0f);
        }
        return in;
    }

    std::function<float (int)> sine (double freq, float amp)
    {
        return [freq, amp] (int i) { return amp * (float) std::sin (MathConstants<double>::twoPi * freq * i / sampleRate); };
    }

    std::function<float (int)> impulseAt (int at)
    {
        return [at] (int i) { return i == at ? 1.0f : 0.0f; };
    }

    AudioBuffer<float> run (const AudioBuffer<float>& in)
    {
        AudioBuffer<float> out (4, in.getNumSamples());
        currentDevice->run (in, out);
        return out;
    }

    /** Massima differenza tra out[ch] e il riferimento, dal campione `from`. */
    float maxDiff (const AudioBuffer<float>& out, int ch, std::function<float (int)> reference, int from = 0)
    {
        float worst = 0.0f;
        for (int i = from; i < out.getNumSamples(); ++i)
            worst = jmax (worst, std::abs (out.getSample (ch, i) - (reference != nullptr ? reference (i) : 0.0f)));
        return worst;
    }

    int firstNonZero (const AudioBuffer<float>& out, int ch, float threshold = 1.0e-4f)
    {
        for (int i = 0; i < out.getNumSamples(); ++i)
            if (std::abs (out.getSample (ch, i)) > threshold)
                return i;
        return -1;
    }

    const PluginDescription* builtIn (const String& name)
    {
        for (auto& e : BuiltIns::all())
            if (e.description.name == name)
                return &e.description;
        return nullptr;
    }

    bool load (Engine& engine, int slot, const String& name)
    {
        String error;
        auto* d = builtIn (name);
        return d != nullptr && engine.loadPluginIntoSlot (slot, *d, error);
    }

    void setParameter (AudioProcessor& p, const String& name, float normalised)
    {
        for (auto* param : p.getParameters())
            if (param->getName (64).equalsIgnoreCase (name))
                param->setValueNotifyingHost (normalised);
    }

    /** Riassunto di un preset per confrontarlo: per ogni posto nome/bypass/etichetta/tipo, per ogni pedale modo/posti. */
    String summary (const var& root)
    {
        String s;
        if (auto* slots = root["slots"].getArray())
            for (int i = 0; i < slots->size(); ++i)
            {
                const auto& slot = slots->getReference (i);
                s << i << ":" << slot["name"].toString() << "|" << ((bool) slot["bypassed"] ? "B" : "-") << "|" << slot["label"].toString()
                  << "|" << slot["kind"].toString() << "\n";
            }

        if (auto* buttons = root["buttons"].getArray())
            for (auto& b : *buttons)
                s << "B:" << b["label"].toString() << "|" << b["mode"].toString() << "|" << JSON::toString (b["slots"], true)
                  << "|" << JSON::toString (b["sceneOn"], true) << "\n";

        s << "bpm:" << root["bpm"].toString() << "\n";
        return s;
    }
}

//==============================================================================
int main (int argc, char** argv)
{
    const auto home = Paths::testHome();
    if (! home.getFullPathName().contains ("chainrig-engine-test") || SystemStats::getEnvironmentVariable ("CHAINRIG_NO_AUDIO_DEVICE", {}) != "1"
         || ! Paths::settingsFolder().isAChildOf (home) || ! Paths::special (File::userDocumentsDirectory).isAChildOf (home))
    {
        std::cerr << "Run with CHAINRIG_TEST_HOME=<folder containing 'chainrig-engine-test'> CHAINRIG_NO_AUDIO_DEVICE=1" << std::endl;
        return 2;
    }

    ScopedJuceInitialiser_GUI juceInit;
    const File presetSource (argc > 1 ? String (argv[1]) : String());

    // le impostazioni del motore devono stare nella cartella di prova: altrimenti via subito, senza distruttori
    const auto checkIsolated = [&home] (Engine& e)
    {
        if (! e.props().getFile().isAChildOf (home))
        {
            std::cerr << "Settings outside the test folder: " << e.props().getFile().getFullPathName() << std::endl;
            std::_Exit (3);
        }
    };

    {
        Engine engine;
        checkIsolated (engine);
        engine.deviceManager.addAudioDeviceType (std::make_unique<FakeType>());
        engine.deviceManager.setCurrentAudioDeviceType ("Test", true);

        auto setup = engine.deviceManager.getAudioDeviceSetup();
        setup.inputDeviceName = setup.outputDeviceName = "Test device";
        setup.sampleRate = sampleRate;
        setup.bufferSize = blockSize;
        setup.useDefaultInputChannels = setup.useDefaultOutputChannels = false;
        setup.inputChannels.setRange (0, 2, true);
        setup.outputChannels.setRange (0, 2, true);
        const auto error = engine.deviceManager.setAudioDeviceSetup (setup, true);
        pump();

        std::cout << "Device" << std::endl;
        expect (error.isEmpty() && currentDevice != nullptr && currentDevice->callback != nullptr, "fake device running " + error);
        if (currentDevice == nullptr || currentDevice->callback == nullptr)
            return 1;

        const int n = blockSize * 40;
        const auto guitar = sine (220.0, 0.25f), voice = sine (1000.0, 0.2f);

        //==========================================================================
        std::cout << "Defaults: voice input off" << std::endl;
        expect (engine.getVoiceInputChannel() == -1 && ! engine.isVoiceConnected(), "voice input is off by default");
        {
            auto out = run (signals (n, guitar, voice));
            if (SystemStats::getEnvironmentVariable ("ENGINE_TEST_DEBUG", {}) == "1")
                for (int i : { 0, 1, 2, 100, 127, 128, 129, 500, 2000, 5000 })
                    std::cout << "        " << i << ": out " << out.getSample (0, i) << " " << out.getSample (1, i) << "  guitar " << guitar (i)
                              << "  voice " << voice (i) << std::endl;
            expect (maxDiff (out, 0, guitar) < 1.0e-6f && maxDiff (out, 1, guitar) < 1.0e-6f,
                    "empty guitar chain: outputs 1-2 = guitar input only (input 2 not mixed in)");
        }

        //==========================================================================
        std::cout << "Startup audio device choice: silent until confirmed" << std::endl;
        {
            const auto savedBefore = engine.props().getValue ("audioDevice");
            engine.requireAudioDeviceChoice();
            expect (engine.isAudioDeviceChoicePending(), "choice pending");

            auto held = run (signals (n, guitar, voice));
            expect (held.getMagnitude (0, n) == 0.0f && held.getMagnitude (1, n) == 0.0f, "outputs exactly silent while the device is not confirmed");

            // un cambio di scheda mentre si sceglie non sostituisce quella salvata
            const auto original = engine.deviceManager.getAudioDeviceSetup();
            auto monitor = original;
            monitor.inputDeviceName = monitor.outputDeviceName = "Monitor";
            monitor.useDefaultInputChannels = monitor.useDefaultOutputChannels = true;
            engine.deviceManager.setAudioDeviceSetup (monitor, true);
            pump();
            expect (currentDevice != nullptr && currentDevice->monitor, "switched device while choosing");
            engine.saveSettings();
            const bool keptWhileSwitched = engine.props().getValue ("audioDevice") == savedBefore;
            engine.deviceManager.setAudioDeviceSetup (original, true);
            pump();
            expect (currentDevice != nullptr && ! currentDevice->monitor, "back to the interface");
            expect (keptWhileSwitched && engine.props().getValue ("audioDevice") == savedBefore, "unconfirmed device not saved");

            engine.confirmAudioDevice (false);
            expect (! engine.isAudioDeviceChoicePending() && ! engine.getAskAudioDeviceAtStartup(), "confirmed, don't ask again saved");
            expect (engine.props().getXmlValue ("audioDevice") != nullptr
                        && engine.props().getXmlValue ("audioDevice")->getStringAttribute ("audioOutputDeviceName") == "Test device",
                    "confirmed device saved");

            auto out = run (signals (n, guitar, voice));
            const int settle = blockSize * 8;   // dissolvenze dopo il cambio di scheda
            expect (maxDiff (out, 0, guitar, settle) < 1.0e-6f && maxDiff (out, 1, guitar, settle) < 1.0e-6f,
                    "after START outputs 1-2 = guitar input");

            engine.setAskAudioDeviceAtStartup (true);
            expect (engine.getAskAudioDeviceAtStartup(), "ask again restored");

            expect (Engine::isBuiltInAudioDevice ("Microfono MacBook Pro", true) && Engine::isBuiltInAudioDevice ("MacBook Pro Speakers", false)
                        && Engine::isBuiltInAudioDevice ("Microphone Array (Realtek(R) Audio)", true)
                        && ! Engine::isBuiltInAudioDevice ("Clarett 2Pre USB", true) && ! Engine::isBuiltInAudioDevice ("Focusrite USB ASIO", false),
                    "built-in microphone and speakers recognised (always ask), interfaces not");
        }

        //==========================================================================
        std::cout << "Voice on input 2, mixed" << std::endl;
        engine.setVoiceInputChannel (1);
        expect (engine.isVoiceConnected(), "voice connected");
        {
            auto out = run (signals (n, guitar, voice));
            const auto sum = [&] (int i) { return guitar (i) + voice (i); };
            expect (maxDiff (out, 0, sum) < 1.0e-6f && maxDiff (out, 1, sum) < 1.0e-6f, "outputs 1-2 = guitar + voice");
        }

        //==========================================================================
        std::cout << "Switch to a device without inputs and back" << std::endl;
        {
            const auto switchTo = [&] (const String& name, bool defaults)
            {
                auto s = engine.deviceManager.getAudioDeviceSetup();
                s.inputDeviceName = s.outputDeviceName = name;
                s.useDefaultInputChannels = s.useDefaultOutputChannels = defaults;
                const auto e = engine.deviceManager.setAudioDeviceSetup (s, true);
                pump();
                return e;
            };

            expect (switchTo ("Monitor", true).isEmpty() && currentDevice != nullptr && currentDevice->monitor, "switched to a monitor (no inputs)");
            expect (switchTo ("Test device", true).isEmpty() && currentDevice != nullptr && ! currentDevice->monitor, "back to the interface");
            std::cout << "        active ins " << currentDevice->activeIns.toString (2) << ", outs " << currentDevice->activeOuts.toString (2) << std::endl;

            auto out = run (signals (n, guitar, voice));
            const auto sum = [&] (int i) { return guitar (i) + voice (i); };
            const int settle = blockSize * 8;   // dissolvenze dopo il cambio
            expect (maxDiff (out, 0, sum, settle) < 1.0e-6f && maxDiff (out, 1, sum, settle) < 1.0e-6f,
                    "after the switch outputs 1-2 = guitar + voice again (max diff "
                        + String (jmax (maxDiff (out, 0, sum, settle), maxDiff (out, 1, sum, settle))) + ")");

            // come prima della prova (canali scelti a mano)
            auto s = engine.deviceManager.getAudioDeviceSetup();
            s.useDefaultInputChannels = s.useDefaultOutputChannels = false;
            s.inputChannels.clear();  s.inputChannels.setRange (0, 2, true);
            s.outputChannels.clear(); s.outputChannels.setRange (0, 2, true);
            engine.deviceManager.setAudioDeviceSetup (s, true);
            pump();
        }

        //==========================================================================
        std::cout << "Latency: a 4x pedal on one chain must not delay the other" << std::endl;
        expect (load (engine, 0, "ShredMaster"), "ShredMaster in guitar slot 1");
        pump();
        {
            auto out = run (signals (n, nullptr, impulseAt (1000)));
            expect (firstNonZero (out, 0) == 1000, "voice impulse arrives at sample 1000 (got " + String (firstNonZero (out, 0)) + ")");
        }
        const int shredLatency = engine.getSlotProcessor (0)->getLatencySamples();
        std::cout << "        ShredMaster latency " << shredLatency << " samples" << std::endl;
        engine.clearSlot (0);
        expect (load (engine, Engine::firstSlot (Engine::voiceChain), "ShredMaster"), "ShredMaster in voice slot 1");
        pump();
        {
            auto out = run (signals (n, impulseAt (1000), nullptr));
            expect (firstNonZero (out, 0) == 1000, "guitar impulse arrives at sample 1000 (got " + String (firstNonZero (out, 0)) + ")");
        }
        engine.clearSlot (Engine::firstSlot (Engine::voiceChain));

        //==========================================================================
        std::cout << "Tuner, kill and voice mute" << std::endl;
        {
            engine.setTunerActive (true);
            run (signals (n, guitar, voice));   // rampe
            auto out = run (signals (n, guitar, voice));
            expect (maxDiff (out, 0, voice) < 1.0e-6f, "tuner open: guitar muted, voice still plays");
            engine.setTunerActive (false);
            run (signals (n, guitar, voice));
        }
        {
            engine.setButtonMode (0, Engine::ButtonMode::kill);
            engine.setButtonActive (0, true);
            run (signals (n, guitar, voice));
            auto out = run (signals (n, guitar, voice));
            expect (maxDiff (out, 0, voice) < 1.0e-6f, "kill held: guitar muted, voice still plays");
            engine.setButtonActive (0, false);
            engine.setButtonMode (0, Engine::ButtonMode::toggle);
            run (signals (n, guitar, voice));

            engine.setButtonMode (Engine::firstButton (Engine::voiceChain), Engine::ButtonMode::kill);
            expect (engine.getButton (Engine::firstButton (Engine::voiceChain)).mode != Engine::ButtonMode::kill,
                    "a voice footswitch cannot be a kill switch");
        }
        {
            engine.setInputMuted (Engine::voiceChain, true);
            run (signals (n, guitar, voice));
            auto out = run (signals (n, guitar, voice));
            expect (maxDiff (out, 0, guitar) < 1.0e-6f, "voice MUTE: only the guitar plays");
            engine.setInputMuted (Engine::voiceChain, false);
            run (signals (n, guitar, voice));
        }

        //==========================================================================
        std::cout << "Unchosen plugin files" << std::endl;
        {
            const String a = "/Fake/Unused A.vst3", b = "/Fake/Unused B.vst3";
            auto& list = engine.knownPlugins;
            auto* format = engine.formatManager.getFormat (0);

            engine.setUnchosenPluginFiles ({ a, b });
            expect (list.getBlacklistedFiles().contains (a) && list.getBlacklistedFiles().contains (b),
                    "unticked files are skipped by a full scan");

            OwnedArray<PluginDescription> found;
            expect (format != nullptr && ! list.scanAndAddFile (a, true, found, *format) && found.isEmpty(),
                    "a scan does not open an unticked file");

            engine.setUnchosenPluginFiles ({ b });
            expect (! list.getBlacklistedFiles().contains (a) && engine.getUnchosenPluginFiles() == StringArray { b },
                    "ticking a file again lets the scan add it");

            engine.setUnchosenPluginFiles ({});
            expect (! list.getBlacklistedFiles().contains (b), "list of unticked files cleared");
        }

        //==========================================================================
        std::cout << "Hold footswitch" << std::endl;
        {
            const int glitchSlot = 6, otherSlot = 7, hold = 2;
            expect (load (engine, glitchSlot, "Rainbow Console"), "Rainbow Console in slot 7");
            auto* glitch = dynamic_cast<PedalProcessor*> (engine.getSlotProcessor (glitchSlot));
            expect (glitch != nullptr && glitch->supportsHold(), "Rainbow Console supports hold");

            engine.setButtonMode (hold, Engine::ButtonMode::hold);
            engine.setButtonControlsSlot (hold, glitchSlot, true);
            expect (engine.getButton (hold).mode == Engine::ButtonMode::hold && engine.getButton (hold).label == "HOLD", "footswitch 3 in hold mode");
            expect (engine.getButtonDisplayName (hold).containsIgnoreCase ("Rainbow"), "hold footswitch shows the slot name");
            expect (glitch != nullptr && glitch->holdState == 1, "released: pedal told it is on a hold footswitch");

            engine.toggleButton (hold);
            expect (! engine.getButton (hold).active, "a tap does not latch a hold footswitch");

            // rilasciato: la chitarra passa uguale (il pedale non è in bypass ma è asciutto)
            run (signals (n, guitar, voice));
            auto out = run (signals (n, guitar, voice));
            // qui la voce è collegata e in mix: 1-2 = chitarra + voce
            const auto mix = [&] (int i) { return guitar (i) + voice (i); };
            expect (maxDiff (out, 0, mix) < 1.0e-6f, "released: guitar passes unchanged through the glitch pedal (max diff " + String (maxDiff (out, 0, mix)) + ")");

            engine.setButtonActive (hold, true);
            expect (glitch != nullptr && glitch->holdState == 2 && engine.isSlotActive (glitchSlot), "held: pedal told it is pressed");
            run (signals (n, guitar, voice));
            out = run (signals (n, guitar, voice));
            expect (maxDiff (out, 0, mix) > 1.0e-3f, "held: the guitar is glitched");
            engine.setButtonActive (hold, false);
            expect (glitch != nullptr && glitch->holdState == 1, "released again");

            // un pedale che non sa fare hold: bypass finché non è premuto
            expect (load (engine, otherSlot, "EP Booster"), "EP Booster in slot 8");
            engine.setButtonControlsSlot (hold, otherSlot, true);
            auto* other = dynamic_cast<PedalProcessor*> (engine.getSlotProcessor (otherSlot));
            expect (! engine.isSlotActive (otherSlot) && other != nullptr && other->holdState == 0, "other pedal: off while released");
            engine.setButtonActive (hold, true);
            expect (engine.isSlotActive (otherSlot), "other pedal: on while held");

            // salvato come "hold", ricaricato mai premuto
            const auto file = engine.getPresetFolder (Engine::guitarChain).getChildFile ("Test hold.chainrig");
            expect (engine.savePreset (Engine::guitarChain, file), "hold preset saved");
            expect (JSON::parse (file)["buttons"][hold]["mode"].toString() == "hold", "saved with mode hold");
            String errors;
            expect (engine.loadPreset (Engine::guitarChain, file, errors), "hold preset loaded " + errors);
            expect (engine.getButton (hold).mode == Engine::ButtonMode::hold && ! engine.getButton (hold).active,
                    "loaded: hold mode, never held at load");
            glitch = dynamic_cast<PedalProcessor*> (engine.getSlotProcessor (glitchSlot));
            expect (glitch != nullptr && glitch->holdState == 1, "loaded: pedal knows it is on a released hold footswitch");

            // tolto dal pedale HOLD: torna un pedale normale
            engine.setButtonControlsSlot (hold, glitchSlot, false);
            expect (glitch != nullptr && glitch->holdState == 0, "unassigned: hold state cleared");
            engine.setButtonControlsSlot (hold, glitchSlot, true);
            engine.setButtonMode (hold, Engine::ButtonMode::toggle);
            expect (glitch != nullptr && glitch->holdState == 0 && engine.getButton (hold).label != "HOLD", "switch mode: hold cleared, label back");

            engine.setButtonControlsSlot (hold, glitchSlot, false);
            engine.setButtonControlsSlot (hold, otherSlot, false);
            engine.clearSlot (glitchSlot);
            engine.clearSlot (otherSlot);
            file.deleteFile();
            run (signals (n, guitar, voice));
        }

        //==========================================================================
        std::cout << "Ableton Link (tempo only)" << std::endl;
        if (! Engine::isLinkAvailable())
            std::cout << "        skipped: built without CHAINRIG_LINK" << std::endl;
        else
        {
            const auto silence = [&] { run (signals (blockSize * 4, nullptr, nullptr)); };
            const auto waitFor = [&] (std::function<bool()> condition, int ms)
            {
                for (int t = 0; t < ms && ! condition(); t += 50)
                {
                    silence();
                    engine.pollLink();
                    pump (50);
                }
                silence();
                engine.pollLink();
                return condition();
            };

            expect (! engine.isLinkEnabled() && ! engine.props().getBoolValue ("linkEnabled", false), "off by default");

            // l'Engine non espone LinkSync: il tempo della sessione lo legge un secondo programma (peer).
            // Prima il peer da solo: se trova un'altra app Link (sequencer, Live, telefono) la prova
            // cambierebbe il tempo a quella: si salta
            LinkSync peer;
            peer.setEnabled (true, 140.0);
            Thread::sleep (2000);
            const bool alone = peer.numPeers() == 0;

            if (! alone)
                std::cout << "        skipped: another Link app is on the network (" << peer.numPeers() << " peers)" << std::endl;

            engine.setBpm (100.0);
            if (alone)
                engine.setLinkEnabled (true);
            expect (! alone || engine.props().getBoolValue ("linkEnabled", false), "switch saved in the settings");
            const bool connected = alone && waitFor ([&] { return engine.getLinkPeers() == 1 && peer.numPeers() == 1; }, 8000);
            expect (! alone || connected, "a second Link app on this computer is seen: LINK " + String (engine.getLinkPeers()));

            if (connected)
            {
                // il peer c'era prima: ChainRig adotta il suo tempo e non lo cambia
                expect (waitFor ([&] { return approximatelyEqual (engine.getBpm(), 140.0); }, 3000),
                        "joining a running session takes its tempo (" + String (engine.getBpm(), 2) + ")");
                waitFor ([] { return false; }, 1000);
                expect (std::abs (peer.getSessionTempo() - 140.0) < 0.01 && approximatelyEqual (engine.getBpm(), 140.0),
                        "joining does not change the other app's tempo (session " + String (peer.getSessionTempo(), 3) + ")");

                const auto file = engine.getPresetFolder (Engine::guitarChain).getChildFile ("Test link.chainrig");
                expect (engine.savePreset (Engine::guitarChain, file) && ! engine.hasUnsavedChanges (Engine::guitarChain), "saved: no unsaved changes");
                peer.setSessionTempoAsPeer (133.0);
                expect (waitFor ([&] { return approximatelyEqual (engine.getBpm(), 133.0); }, 3000),
                        "tempo from the other app becomes the BPM (" + String (engine.getBpm(), 3) + ")");
                expect (! engine.hasUnsavedChanges (Engine::guitarChain), "a tempo from Link does not mark the preset as changed");

                // fuori dalla gamma: limitato qui, non ripubblicato (niente eco, niente gara)
                peer.setSessionTempoAsPeer (20.0);
                expect (waitFor ([&] { return approximatelyEqual (engine.getBpm(), 30.0); }, 3000), "20 BPM from Link is limited to 30 here");
                waitFor ([] { return false; }, 500);
                expect (std::abs (peer.getSessionTempo() - 20.0) < 0.01,
                        "the received tempo is not published back (session " + String (peer.getSessionTempo(), 3) + ")");

                engine.setBpm (125.0);
                expect (waitFor ([&] { return std::abs (peer.getSessionTempo() - 125.0) < 0.01; }, 3000), "a BPM set here reaches the other app");

                for (int t = 0; t < 3; ++t)
                {
                    if (t > 0)
                        Thread::sleep (500);
                    engine.tapTempo();
                }
                const double tapped = engine.getBpm();   // 500 ms + il tempo della chiamata: 118-120
                expect (tapped >= 117.0 && tapped <= 121.0, "TAP: " + String (tapped, 1) + " BPM");
                expect (waitFor ([&] { return std::abs (peer.getSessionTempo() - tapped) < 0.01; }, 3000), "TAP reaches the other app");

                // preset: con il tempo si pubblica; senza, resta quello della sessione (non 120)
                engine.setBpm (90.0);
                expect (engine.savePreset (Engine::guitarChain, file), "preset with tempo saved");
                peer.setSessionTempoAsPeer (140.0);
                waitFor ([&] { return approximatelyEqual (engine.getBpm(), 140.0); }, 3000);
                String errors;
                expect (engine.loadPreset (Engine::guitarChain, file, errors) && approximatelyEqual (engine.getBpm(), 90.0), "preset tempo loaded");
                expect (waitFor ([&] { return std::abs (peer.getSessionTempo() - 90.0) < 0.01; }, 3000), "preset tempo reaches the other app");

                auto root = JSON::parse (file);
                if (auto* object = root.getDynamicObject())
                    object->removeProperty ("bpm");
                file.replaceWithText (JSON::toString (root));
                peer.setSessionTempoAsPeer (111.0);
                waitFor ([&] { return approximatelyEqual (engine.getBpm(), 111.0); }, 3000);
                expect (engine.loadPreset (Engine::guitarChain, file, errors) && approximatelyEqual (engine.getBpm(), 111.0),
                        "a preset without tempo keeps the Link tempo (" + String (engine.getBpm(), 1) + ")");
                file.deleteFile();

                // DD-3 a 1/4 con una sinusoide: il tempo cambia mentre suona, nessun salto
                const int ddSlot = 6;
                expect (load (engine, ddSlot, "DD-3"), "DD-3 in slot 7");
                if (auto* dd = engine.getSlotProcessor (ddSlot))
                {
                    setParameter (*dd, "Mode", 3.0f / 5.0f);
                    setParameter (*dd, "F.Back", 0.0f);
                    setParameter (*dd, "E.Level", 1.0f);
                }

                peer.setSessionTempoAsPeer (120.0);
                waitFor ([&] { return approximatelyEqual (engine.getBpm(), 120.0); }, 3000);

                int offset = 0;
                const auto tone = [&offset] (int i) { return 0.125f * (float) std::sin (MathConstants<double>::twoPi * 220.0 * (offset + i) / sampleRate); };
                const auto worstStep = [] (const AudioBuffer<float>& out)
                {
                    float worst = 0.0f;
                    for (int i = 2; i < out.getNumSamples(); ++i)
                        worst = jmax (worst, std::abs (out.getSample (0, i) - 2.0f * out.getSample (0, i - 1) + out.getSample (0, i - 2)));
                    return worst;
                };

                const int chunk = blockSize * 375;   // 1 s
                for (int k = 0; k < 2; ++k, offset += chunk)
                    run (signals (chunk, tone, nullptr));   // eco a regime
                const float steady = worstStep (run (signals (chunk, tone, nullptr)));
                offset += chunk;

                peer.setSessionTempoAsPeer (100.0);   // 500 -> 600 ms mentre suona
                float during = 0.0f;
                for (int k = 0; k < 40 && ! approximatelyEqual (engine.getBpm(), 100.0); ++k, offset += blockSize * 4)
                {
                    during = jmax (during, worstStep (run (signals (blockSize * 4, tone, nullptr))));
                    pump (5);
                }
                expect (approximatelyEqual (engine.getBpm(), 100.0), "DD-3 got the new tempo");
                during = jmax (during, worstStep (run (signals (chunk, tone, nullptr))));
                offset += chunk;
                expect (during < steady * 1.5f, "no click while the delay time follows the tempo (second difference "
                                                    + String (during, 5) + " vs " + String (steady, 5) + " steady)");

                engine.clearSlot (ddSlot);
            }

            engine.setLinkEnabled (false);
            peer.setEnabled (false, 0.0);
            expect (! engine.isLinkEnabled() && engine.getLinkPeers() == 0, "switched off");
            engine.setBpm (120.0);
            silence();
        }

        //==========================================================================
        std::cout << "Voice on outputs 3-4 and recording" << std::endl;
        {
            auto s = engine.deviceManager.getAudioDeviceSetup();   // la scheda di prova parte con 2 uscite attive
            engine.setVoiceOutput (Engine::VoiceOutput::separate);
            pump();
            expect (engine.isVoiceOutputSeparate(), "outputs 3-4 enabled and used");

            String recError;
            expect (engine.getRecorder().start (recError), "REC started " + recError);
            auto out = run (signals (n, guitar, voice));
            const auto file = engine.getRecorder().stop();
            pump (300);

            expect (maxDiff (out, 0, guitar) < 1.0e-6f && maxDiff (out, 1, guitar) < 1.0e-6f, "outputs 1-2 = guitar");
            expect (maxDiff (out, 2, voice) < 1.0e-6f && maxDiff (out, 3, voice) < 1.0e-6f, "outputs 3-4 = voice");

            WavAudioFormat wav;
            std::unique_ptr<AudioFormatReader> reader (wav.createReaderFor (file.createInputStream().release(), true));
            expect (reader != nullptr && reader->lengthInSamples == n, "WAV written (" + file.getFileName() + ")");
            if (reader != nullptr)
            {
                AudioBuffer<float> rec (2, (int) reader->lengthInSamples);
                reader->read (&rec, 0, rec.getNumSamples(), 0, true, true);
                const auto sum = [&] (int i) { return guitar (i) + voice (i); };
                expect (maxDiff (rec, 0, sum) < 1.0e-5f && maxDiff (rec, 1, sum) < 1.0e-5f,
                        "the recording has the whole mix (guitar + voice), max diff " + String (maxDiff (rec, 0, sum)));
            }

            engine.setVoiceOutput (Engine::VoiceOutput::mix);
            pump();
            auto mixed = run (signals (n, guitar, voice));
            const auto sum = [&] (int i) { return guitar (i) + voice (i); };
            expect (maxDiff (mixed, 0, sum) < 1.0e-6f && maxDiff (mixed, 2, nullptr) < 1.0e-9f, "back to mixed: 1-2 = sum, 3-4 silent");
        }

        //==========================================================================
        std::cout << "Fades: changing one board does not dip the other" << std::endl;
        {
            engine.setVoiceOutput (Engine::VoiceOutput::separate);   // 1-2 chitarra, 3-4 voce: si misurano da sole
            pump();
            currentDevice->playing = true;

            const int voiceSlot = Engine::firstSlot (Engine::voiceChain) + 5;
            expect (load (engine, voiceSlot, "GE-7"), "pedal loaded into a voice slot while playing");
            auto out = run (signals (n, guitar, voice));
            expect (maxDiff (out, 0, guitar) < 1.0e-6f && maxDiff (out, 1, guitar) < 1.0e-6f,
                    "guitar exact on every sample (no fade)");
            // qui nessuno fa suonare la scheda mentre rewire() aspetta: la dissolvenza si vede come una discesa e risalita
            expect (out.getMagnitude (2, blockSize, blockSize) < 0.8f * out.getMagnitude (2, 20 * blockSize, 10 * blockSize),
                    "voice dipped while its chain changed (the fade ran)");
            engine.clearSlot (voiceSlot);
            run (signals (n, guitar, voice));

            expect (load (engine, 3, "GE-7"), "pedal loaded into a guitar slot while playing");
            out = run (signals (n, guitar, voice));
            expect (maxDiff (out, 2, voice) < 1.0e-6f && maxDiff (out, 3, voice) < 1.0e-6f, "voice exact on every sample (no fade)");
            expect (out.getMagnitude (0, blockSize, blockSize) < 0.8f * out.getMagnitude (0, 20 * blockSize, 10 * blockSize),
                    "guitar dipped while its chain changed (the fade ran)");
            engine.clearSlot (3);
            run (signals (n, guitar, voice));

            currentDevice->playing = false;
            engine.setVoiceOutput (Engine::VoiceOutput::mix);
            pump();
        }

        //==========================================================================
        std::cout << "Noise gate on the voice listens to the microphone" << std::endl;
        {
            const int gateSlot = Engine::firstSlot (Engine::voiceChain);
            expect (load (engine, gateSlot, "Noise Gate"), "Noise Gate in voice slot 1");
            auto* gate = dynamic_cast<PedalProcessor*> (engine.getSlotProcessor (gateSlot));
            expect (gate != nullptr && gate->getInputKeySource() == Engine::voiceChain, "its key source is the voice input");

            // voce debole (sotto la soglia), chitarra forte: con la chiave sbagliata il gate si aprirebbe
            setParameter (*engine.getSlotProcessor (gateSlot), "Threshold", 0.7f);
            setParameter (*engine.getSlotProcessor (gateSlot), "Reduction", 1.0f);
            const auto quietVoice = sine (500.0, 0.001f), loudGuitar = sine (220.0, 0.5f);
            run (signals (n * 2, loudGuitar, quietVoice));
            auto out = run (signals (n * 2, loudGuitar, quietVoice));
            const auto voiceOnly = [&] (int i) { return out.getSample (0, i) - loudGuitar (i); };
            float leak = 0.0f;
            for (int i = n; i < n * 2; ++i)
                leak = jmax (leak, std::abs (voiceOnly (i)));
            expect (leak < 1.0e-5f, "quiet voice stays gated while the guitar is loud (leak " + String (leak, 8) + ")");
            engine.clearSlot (gateSlot);
        }

        //==========================================================================
        std::cout << "Vocal Harmonizer on the voice hears the guitar chords" << std::endl;
        {
            const int harmonySlot = Engine::firstSlot (Engine::voiceChain);
            expect (load (engine, harmonySlot, "Vocal Harmonizer"), "Vocal Harmonizer in voice slot 1");
            auto* harmonizer = dynamic_cast<PedalProcessor*> (engine.getSlotProcessor (harmonySlot));
            expect (harmonizer != nullptr, "it is a built-in pedal");

            // Sol maggiore sulla chitarra (Sol, Si, Re su due ottave), voce muta: l'accordo arriva dalla catena 0
            const auto chord = [] (int i)
            {
                float s = 0.0f;
                for (double hz : { 98.0, 123.47, 146.83, 196.0, 246.94, 293.66 })
                    s += 0.05f * (float) std::sin (MathConstants<double>::twoPi * hz * i / sampleRate);
                return s;
            };
            AudioBuffer<float> out;
            for (int pass = 0; pass < 3; ++pass)   // ~0,64 s
                out = run (signals (n * 2, chord, nullptr));
            const auto status = harmonizer != nullptr ? harmonizer->getPanelStatus() : String();
            expect (status.contains ("GUITAR G") && ! status.contains ("GUITAR Gm"), "chord G read from the guitar input (" + status + ")");
            bool finite = true;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < out.getNumSamples(); ++i)
                    finite = finite && std::isfinite (out.getSample (ch, i));
            expect (finite, "output is finite");

            // LEARN, poi la finestra si chiude prima degli 8 s: la tonalità trovata va subito in KEY
            if (harmonizer != nullptr)
            {
                setParameter (*harmonizer, "Learn key", 1.0f);
                // un accordo solo è ambiguo (Sol-Si-Re è anche metà di Si minore): giro G-C-D-G
                for (auto notes : { std::vector<double> { 98.0, 123.47, 146.83, 196.0, 246.94, 293.66 },
                                    std::vector<double> { 130.81, 164.81, 196.0, 261.63, 329.63 },
                                    std::vector<double> { 146.83, 220.0, 293.66, 369.99 },
                                    std::vector<double> { 98.0, 123.47, 146.83, 196.0, 246.94, 293.66 } })
                {
                    const auto strum = [notes] (int i)
                    {
                        float s = 0.0f;
                        for (double hz : notes)
                            s += 0.05f * (float) std::sin (MathConstants<double>::twoPi * hz * i / sampleRate);
                        return s;
                    };
                    for (int pass = 0; pass < 2; ++pass)
                        run (signals (n * 2, strum, nullptr));
                }
                harmonizer->editorClosed();
                const auto after = harmonizer->getPanelStatus();
                expect (after.startsWith ("KEY G major") && ! after.contains ("LEARNING"),
                        "LEARN ends when the window closes and sets the key (" + after + ")");

                // preset di fabbrica: ognuno si riconosce dopo averlo applicato, KEY resta quella della canzone
                const auto& presets = harmonizer->getFactoryPresets();
                expect (presets.size() >= 10 && harmonizer->getNumPrograms() == (int) presets.size(), "ten or more factory presets, also as programs");
                bool allFound = true;
                for (int i = 0; i < (int) presets.size(); ++i)
                {
                    harmonizer->setCurrentProgram (i);
                    allFound = allFound && harmonizer->getCurrentProgram() == i && harmonizer->findFactoryPreset() == i;
                }
                expect (allFound, "each preset is recognised after applying it");
                expect (harmonizer->getPanelStatus().startsWith ("KEY G major"), "presets keep the learned key");
                setParameter (*harmonizer, "Tight", 0.55f);
                expect (harmonizer->findFactoryPreset() == -1, "a knob moved by hand = no preset (Edited)");
                harmonizer->applyFactoryPreset (0);
                expect (harmonizer->findFactoryPreset() == 0 && std::abs (harmonizer->getKnobs()[2]->get() - 3.0f) < 0.01f,
                        "first preset brings the defaults back");
            }
            engine.clearSlot (harmonySlot);
        }

        //==========================================================================
        std::cout << "Wall of Fame factory presets" << std::endl;
        {
            StudioReverb reverb;
            const auto& presets = reverb.getFactoryPresets();
            expect (presets.size() >= 10 && reverb.getNumPrograms() == (int) presets.size(), "ten or more factory presets, also as programs");
            expect (reverb.findFactoryPreset() == 0, "the defaults are the first preset");
            bool allFound = true;
            for (int i = 0; i < (int) presets.size(); ++i)
            {
                reverb.setCurrentProgram (i);
                allFound = allFound && reverb.getCurrentProgram() == i && reverb.findFactoryPreset() == i;
            }
            expect (allFound, "each preset is recognised after applying it");
            reverb.getKnobs()[0]->setValueNotifyingHost (0.33f);
            expect (reverb.findFactoryPreset() == -1, "a knob moved by hand = no preset (Edited)");
            reverb.applyFactoryPreset (0);
            expect (reverb.findFactoryPreset() == 0 && std::abs (reverb.getKnobs()[0]->get() - 5.0f) < 0.01f, "first preset brings the defaults back");
        }

        //==========================================================================
        std::cout << "Megaphone factory presets" << std::endl;
        {
            LoFiVoice megaphone;
            const auto& presets = megaphone.getFactoryPresets();
            expect (presets.size() >= 6 && megaphone.getNumPrograms() == (int) presets.size(), "six or more factory presets, also as programs");
            expect (megaphone.findFactoryPreset() == 0, "the defaults are the first preset");
            bool allFound = true;
            for (int i = 0; i < (int) presets.size(); ++i)
            {
                megaphone.setCurrentProgram (i);
                allFound = allFound && megaphone.getCurrentProgram() == i && megaphone.findFactoryPreset() == i;
            }
            expect (allFound, "each preset is recognised after applying it");
            megaphone.applyFactoryPreset (0);
            expect (megaphone.findFactoryPreset() == 0, "first preset brings the defaults back");

            const int voiceSlot = Engine::firstSlot (Engine::voiceChain) + 5;
            expect (load (engine, voiceSlot, "Megaphone") && engine.getSlotKind (voiceSlot) == Engine::SlotKind::fx,
                    "Megaphone loads on the voice as an FX slot");
            engine.clearSlot (voiceSlot);
        }

        //==========================================================================
        std::cout << "Uni-Vibe presets and expression speed" << std::endl;
        {
            OpticalVibe vibe;
            const auto& presets = vibe.getFactoryPresets();
            expect (vibe.findFactoryPreset() == 0, "the defaults are the first preset");
            bool allFound = true;
            for (int i = 0; i < (int) presets.size(); ++i)
            {
                vibe.setCurrentProgram (i);
                allFound = allFound && vibe.findFactoryPreset() == i;
            }
            expect (allFound, "each preset is recognised after applying it");
            vibe.applyFactoryPreset (0);

            const float before = ExpressionPedal::value.load();
            ExpressionPedal::value = 0.25f;
            expect (std::abs (vibe.getKnobDisplayValue (0) - 2.5f) < 0.01f, "the expression pedal drives SPEED");
            ExpressionPedal::value = before;
            expect (std::abs (vibe.getKnobDisplayValue (0) - vibe.getKnobs()[0]->get()) < 0.01f || before >= 0.0f,
                    "without the expression pedal SPEED is the knob");

            const int slot = Engine::firstSlot (Engine::guitarChain) + 6;
            expect (load (engine, slot, "Uni-Vibe") && engine.getSlotKind (slot) == Engine::SlotKind::modulation,
                    "Uni-Vibe loads as a modulation slot");
            engine.clearSlot (slot);
        }

        //==========================================================================
        std::cout << "Fuzz Face cleans up with the guitar volume" << std::endl;
        {
            TwoTransistorFuzz fuzz;
            const auto& presets = fuzz.getFactoryPresets();
            expect (fuzz.findFactoryPreset() == 0, "the defaults are the first preset");
            bool allFound = true;
            for (int i = 0; i < (int) presets.size(); ++i)
            {
                fuzz.setCurrentProgram (i);
                allFound = allFound && fuzz.findFactoryPreset() == i;
            }
            expect (allFound, "each preset is recognised after applying it");

            // sinusoide a 330 Hz, -18 dBFS: col volume della chitarra abbassato il suono si pulisce (quota della
            // fondamentale) ma il livello resta quasi uguale: a FUZZ 10 C2 toglie la retroazione e bastano pochi mV
            // per saturare, come nel circuito (guadagno al collettore di Q2 ~78 dB)
            const double rate = 48000.0;
            const int block = 256;
            auto setParam = [&] (const char* id, float normalised)
            {
                for (auto* param : fuzz.getParameters())
                    if (auto* hosted = dynamic_cast<HostedAudioProcessorParameter*> (param); hosted != nullptr && hosted->getParameterID() == id)
                        param->setValueNotifyingHost (normalised);
            };
            auto measure = [&] (int preset, float guitarKnob, int type)
            {
                fuzz.applyFactoryPreset (preset);
                setParam ("guitar", guitarKnob / 10.0f);
                setParam ("transistor", (float) type);
                fuzz.setPlayConfigDetails (2, 2, rate, block);
                fuzz.prepareToPlay (rate, block);
                AudioBuffer<float> audio (2, block);
                MidiBuffer midi;
                double re = 0.0, im = 0.0, energy = 0.0;
                bool finite = true;
                int64 t = 0;
                for (int b = 0; b < 200; ++b)
                {
                    for (int i = 0; i < block; ++i, ++t)
                        audio.setSample (0, i, 0.125f * (float) std::sin (MathConstants<double>::twoPi * 330.0 * (double) t / rate));
                    audio.copyFrom (1, 0, audio, 0, 0, block);
                    fuzz.processBlock (audio, midi);
                    if (b < 100)
                        continue;
                    for (int i = 0; i < block; ++i)
                    {
                        const double y = audio.getSample (0, i), ph = MathConstants<double>::twoPi * 330.0 * (double) (t - block + i) / rate;
                        finite = finite && std::isfinite (y);
                        re += y * std::cos (ph);
                        im += y * std::sin (ph);
                        energy += y * y;
                    }
                }
                const double count = 100.0 * block;
                const double fundamental = 2.0 * (re * re + im * im) / (count * count), total = energy / count;
                return std::make_tuple (total, fundamental / jmax (1e-30, total), finite);
            };
            for (int kind = 0; kind < 2; ++kind)
            {
                const auto [loud, pureLoud, ok1] = measure (0, 10.0f, kind);
                const auto [soft, pureSoft, ok2] = measure (0, 5.0f, kind);
                const auto [low, pureLow, ok3] = measure (0, 2.0f, kind);
                const String name = kind == 0 ? "germanium" : "silicon";
                std::cout << "    " << name << ": rms " << Decibels::gainToDecibels (std::sqrt (loud)) << " / " << Decibels::gainToDecibels (std::sqrt (soft))
                          << " / " << Decibels::gainToDecibels (std::sqrt (low)) << " dBFS, fundamental share " << pureLoud << " / " << pureSoft
                          << " / " << pureLow << " (GUITAR VOL 10 / 5 / 2)" << std::endl;
                expect (ok1 && ok2 && ok3 && loud > 0.0, name + ": finite output");
                expect (pureSoft > pureLoud + 0.05 && pureLow > pureSoft, name + ": lower GUITAR VOL is cleaner (more of the fundamental)");
                expect (low > loud * 0.5 && low < loud * 2.0, name + ": the level stays within 3 dB (the fuzz still saturates)");
            }
            // cambio di transistor mentre suona: dissolvenza, niente salti (seconda differenza come a regime).
            // FUZZ 3 e segnale debole: uscita quasi sinusoidale, un salto si vedrebbe subito
            {
                fuzz.applyFactoryPreset (0);
                setParam ("fuzz", 0.3f);
                fuzz.setPlayConfigDetails (2, 2, rate, block);
                fuzz.prepareToPlay (rate, block);
                AudioBuffer<float> audio (2, block);
                MidiBuffer midi;
                int64 t = 0;
                float prev1 = 0.0f, prev2 = 0.0f, steady = 0.0f, during = 0.0f;
                for (int b = 0; b < 160; ++b)
                {
                    if (b == 100)
                        setParam ("transistor", 1.0f);
                    for (int i = 0; i < block; ++i, ++t)
                        audio.setSample (0, i, 0.01f * (float) std::sin (MathConstants<double>::twoPi * 110.0 * (double) t / rate));
                    audio.copyFrom (1, 0, audio, 0, 0, block);
                    fuzz.processBlock (audio, midi);
                    for (int i = 0; i < block; ++i)
                    {
                        const float y = audio.getSample (0, i), d2 = std::abs (y - 2.0f * prev1 + prev2);
                        if (b >= 60 && b < 100) steady = jmax (steady, d2);
                        if (b >= 100)           during = jmax (during, d2);
                        prev2 = prev1;
                        prev1 = y;
                    }
                }
                std::cout << "    switch: second difference " << during << " (steady " << steady << ")" << std::endl;
                expect (during <= steady * 1.5f, "switching transistor while playing does not click");
            }
            fuzz.applyFactoryPreset (0);

            const int slot = Engine::firstSlot (Engine::guitarChain) + 6;
            expect (load (engine, slot, "Fuzz Face") && engine.getSlotKind (slot) == Engine::SlotKind::drive,
                    "Fuzz Face loads as a drive slot");
            engine.clearSlot (slot);
        }

        //==========================================================================
        std::cout << "Blues Driver modes and presets" << std::endl;
        {
            DiscreteOpAmpDrive drive;
            const auto& presets = drive.getFactoryPresets();
            expect (drive.findFactoryPreset() == 0, "the defaults are the first preset");
            bool allFound = true;
            for (int i = 0; i < (int) presets.size(); ++i)
            {
                drive.setCurrentProgram (i);
                allFound = allFound && drive.findFactoryPreset() == i;
            }
            expect (allFound, "each preset is recognised after applying it");

            const double rate = 48000.0;
            const int block = 256;
            auto setParam = [&] (const char* id, float normalised)
            {
                for (auto* param : drive.getParameters())
                    if (auto* hosted = dynamic_cast<HostedAudioProcessorParameter*> (param); hosted != nullptr && hosted->getParameterID() == id)
                        param->setValueNotifyingHost (normalised);
            };
            // sinusoide: livello d'uscita e quota della fondamentale dopo 100 blocchi; switchAt = blocco in cui
            // passa a Custom (-1 = mai), con la seconda differenza massima prima e dopo
            struct Result { double rms, pure; bool finite; float steady, during; };
            auto run = [&] (float gainKnob, int custom, double freq, float amplitude, int switchAt)
            {
                drive.applyFactoryPreset (0);
                setParam ("gain", gainKnob / 10.0f);
                setParam ("mode", (float) custom);
                drive.setPlayConfigDetails (2, 2, rate, block);
                drive.prepareToPlay (rate, block);
                AudioBuffer<float> audio (2, block);
                MidiBuffer midi;
                double re = 0.0, im = 0.0, energy = 0.0;
                Result r { 0.0, 0.0, true, 0.0f, 0.0f };
                float prev1 = 0.0f, prev2 = 0.0f;
                int64 t = 0;
                for (int b = 0; b < 200; ++b)
                {
                    if (b == switchAt)
                        setParam ("mode", 1.0f);
                    for (int i = 0; i < block; ++i, ++t)
                        audio.setSample (0, i, amplitude * (float) std::sin (MathConstants<double>::twoPi * freq * (double) t / rate));
                    audio.copyFrom (1, 0, audio, 0, 0, block);
                    drive.processBlock (audio, midi);
                    for (int i = 0; i < block; ++i)
                    {
                        const float y = audio.getSample (0, i), d2 = std::abs (y - 2.0f * prev1 + prev2);
                        r.finite = r.finite && std::isfinite (y);
                        if (switchAt >= 0 && b >= switchAt - 40 && b < switchAt) r.steady = jmax (r.steady, d2);
                        if (switchAt >= 0 && b >= switchAt)                      r.during = jmax (r.during, d2);
                        prev2 = prev1;
                        prev1 = y;
                        if (b >= 100)
                        {
                            const double ph = MathConstants<double>::twoPi * freq * (double) (t - block + i) / rate;
                            re += y * std::cos (ph);
                            im += y * std::sin (ph);
                            energy += (double) y * y;
                        }
                    }
                }
                const double count = 100.0 * block;
                r.rms = std::sqrt (energy / count);
                r.pure = 2.0 * (re * re + im * im) / (count * count) / jmax (1e-30, energy / count);
                return r;
            };
            // -30 dBFS a 330 Hz: GAIN 0 quasi pulito, GAIN 10 distorto e più forte
            const auto low = run (0.0f, 0, 330.0, 0.0316f, -1), high = run (10.0f, 0, 330.0, 0.0316f, -1);
            std::cout << "    GAIN 0 / 10: rms " << Decibels::gainToDecibels (low.rms) << " / " << Decibels::gainToDecibels (high.rms)
                      << " dBFS, fundamental share " << low.pure << " / " << high.pure << std::endl;
            expect (low.finite && high.finite && low.pure > 0.99 && high.pure < 0.95 && high.rms > low.rms * 2.0,
                    "more GAIN is louder and more distorted");
            // piccolo segnale a 200 Hz: Custom un po' più forte (C27 più grande, bassi del primo stadio meno tagliati)
            const auto stdQuiet = run (5.0f, 0, 200.0, 0.001f, -1), customQuiet = run (5.0f, 1, 200.0, 0.001f, -1);
            std::cout << "    Standard / Custom at 200 Hz: " << Decibels::gainToDecibels (stdQuiet.rms) << " / "
                      << Decibels::gainToDecibels (customQuiet.rms) << " dBFS" << std::endl;
            expect (customQuiet.rms > stdQuiet.rms * 1.05 && customQuiet.rms < stdQuiet.rms * 2.0, "Custom is a little louder at 200 Hz");
            // a 0 dBFS nessun NaN
            const auto hot = run (10.0f, 1, 82.0, 1.0f, -1);
            expect (hot.finite && hot.rms < 2.0, "a 0 dBFS input stays finite and bounded");
            // cambio di modo mentre suona: dissolvenza, nessun salto (GAIN 0 e segnale debole: uscita quasi sinusoidale)
            const auto sw = run (0.0f, 0, 110.0, 0.003f, 120);
            std::cout << "    mode switch: second difference " << sw.during << " (steady " << sw.steady << ")" << std::endl;
            expect (sw.during <= sw.steady * 1.5f, "switching mode while playing does not click");
            drive.applyFactoryPreset (0);

            const int slot = Engine::firstSlot (Engine::guitarChain) + 6;
            expect (load (engine, slot, "Blues Driver") && engine.getSlotKind (slot) == Engine::SlotKind::drive,
                    "Blues Driver loads as a drive slot");
            engine.clearSlot (slot);
        }

        //==========================================================================
        std::cout << "Acoustic Preamp presets, phase and switches" << std::endl;
        {
            AcousticPreamp preamp;
            const auto& presets = preamp.getFactoryPresets();
            expect (preamp.findFactoryPreset() == 0, "the defaults are the first preset");
            bool allFound = true;
            for (int i = 0; i < (int) presets.size(); ++i)
            {
                preamp.setCurrentProgram (i);
                allFound = allFound && preamp.findFactoryPreset() == i;
            }
            expect (allFound, "each preset is recognised after applying it");

            const double rate = 48000.0;
            const int block = 256;
            auto setParam = [&] (const char* id, float normalised)
            {
                for (auto* param : preamp.getParameters())
                    if (auto* hosted = dynamic_cast<HostedAudioProcessorParameter*> (param); hosted != nullptr && hosted->getParameterID() == id)
                        param->setValueNotifyingHost (normalised);
            };
            // sinusoide a 110 Hz, -20 dBFS; al blocco switchAt `change` sposta un comando; seconda differenza
            // massima nei 40 blocchi prima e in quelli dopo; uscita degli ultimi 40 blocchi
            struct Result { float steady = 0, during = 0, after = 0; bool finite = true; std::vector<float> tail; };
            auto run = [&] (std::function<void()> prepare, std::function<void()> change, int switchAt)
            {
                preamp.applyFactoryPreset (0);
                setParam ("comp", 0.0f);
                if (prepare) prepare();
                preamp.setPlayConfigDetails (2, 2, rate, block);
                preamp.prepareToPlay (rate, block);
                AudioBuffer<float> audio (2, block);
                MidiBuffer midi;
                Result r;
                float prev1 = 0.0f, prev2 = 0.0f;
                int64 t = 0;
                for (int b = 0; b < 200; ++b)
                {
                    if (b == switchAt && change)
                        change();
                    for (int i = 0; i < block; ++i, ++t)
                        audio.setSample (0, i, 0.1f * (float) std::sin (MathConstants<double>::twoPi * 110.0 * (double) t / rate));
                    audio.copyFrom (1, 0, audio, 0, 0, block);
                    preamp.processBlock (audio, midi);
                    for (int i = 0; i < block; ++i)
                    {
                        const float y = audio.getSample (0, i), d2 = std::abs (y - 2.0f * prev1 + prev2);
                        r.finite = r.finite && std::isfinite (y);
                        if (b >= switchAt - 40 && b < switchAt) r.steady = jmax (r.steady, d2);
                        if (b >= switchAt)                      r.during = jmax (r.during, d2);
                        if (b >= 160)                           r.after = jmax (r.after, d2);
                        if (b >= 160)                           r.tail.push_back (y);
                        prev2 = prev1;
                        prev1 = y;
                    }
                }
                return r;
            };

            // PHASE: inversione esatta a regime
            const auto straight = run ({}, {}, 120);
            const auto inverted = run ([&] { setParam ("phase", 1.0f); }, {}, 120);
            double residual = 0.0, reference = 0.0;
            for (size_t i = 0; i < straight.tail.size(); ++i)
            {
                residual = jmax (residual, (double) std::abs (straight.tail[i] + inverted.tail[i]));
                reference = jmax (reference, (double) std::abs (straight.tail[i]));
            }
            expect (reference > 0.01 && residual < reference * 1e-6, "PHASE inverts the output exactly");

            // comandi mossi mentre suona: nessun salto
            const std::pair<const char*, std::function<void()>> changes[] {
                { "PHASE",        [&] { setParam ("phase", 1.0f); } },
                { "NOTCH on",     [&] { setParam ("notchon", 1.0f); setParam ("notch", 0.4f); } },
                { "SHAPE",        [&] { setParam ("shape", 1.0f); } },
                { "BODY 5 -> 10", [&] { setParam ("body", 1.0f); } },
                { "NOTCH FREQ",   [&] { setParam ("notch", 0.1f); } },
                { "PIEZO 5 -> 0", [&] { setParam ("piezo", 0.0f); } },
                { "COMP 3 -> 10", [&] { setParam ("comp", 1.0f); } },
            };
            bool noClicks = true, finite = true;
            for (auto& [name, change] : changes)
            {
                const auto r = run ([&] { setParam ("notchon", std::string (name) == "NOTCH FREQ" ? 1.0f : 0.0f); }, change, 120);
                // a regime dopo il cambio l'uscita può essere più forte (BODY alza i bassi): conta il maggiore
                std::cout << "    " << name << ": second difference " << r.during << " (steady " << r.steady
                          << " before, " << r.after << " after)" << std::endl;
                noClicks = noClicks && r.during <= jmax (r.steady, r.after) * 1.5f;
                finite = finite && r.finite;
            }
            expect (finite, "the output stays finite");
            expect (noClicks, "PHASE, NOTCH, SHAPE, BODY, PIEZO and COMP change without clicks");
            preamp.applyFactoryPreset (0);

            const int slot = Engine::firstSlot (Engine::guitarChain) + 6;
            expect (load (engine, slot, "Acoustic Preamp") && engine.getSlotKind (slot) == Engine::SlotKind::eq,
                    "Acoustic Preamp loads as an EQ slot");
            engine.clearSlot (slot);
        }

        //==========================================================================
        std::cout << "Vocoder plays MIDI notes" << std::endl;
        {
            // le note di qualunque porta arrivano alla tastiera condivisa (thread MIDI di Engine)
            engine.injectMidi (MidiMessage::noteOn (3, 60, (uint8) 100));
            expect (MidiKeyboard::shared.held (60) > 0, "a note from the keyboard is held (any channel)");
            engine.injectMidi (MidiMessage::controllerEvent (1, 64, 127));
            engine.injectMidi (MidiMessage::noteOff (3, 60));
            expect (MidiKeyboard::shared.held (60) > 0, "sustain pedal keeps it after note off");
            engine.injectMidi (MidiMessage::controllerEvent (1, 64, 0));
            expect (MidiKeyboard::shared.held (60) == 0, "sustain up releases it");

            // plugin: le note arrivano nel MidiBuffer
            ChannelVocoder vocoder;
            const double rate = 48000.0;
            const int block = 256;
            vocoder.setPlayConfigDetails (2, 2, rate, block);
            vocoder.prepareToPlay (rate, block);
            AudioBuffer<float> audio (2, block);
            int64 t = 0;
            auto run = [&] (int blocks, MidiBuffer midi)
            {
                float peak = 0.0f;
                for (int b = 0; b < blocks; ++b)
                {
                    for (int i = 0; i < block; ++i, ++t)
                        audio.setSample (0, i, 0.1f * (float) std::sin (MathConstants<double>::twoPi * 180.0 * (double) t / rate));
                    vocoder.processBlock (audio, midi);
                    midi.clear();
                    peak = jmax (peak, audio.getMagnitude (0, 0, block));
                }
                return peak;
            };
            expect (run (40, {}) == 0.0f, "voice without keys: silence");
            MidiBuffer on;
            on.addEvent (MidiMessage::noteOn (1, 57, (uint8) 100), 0);
            expect (run (40, on) > 0.01f, "note from the MidiBuffer plays the synth");
            MidiBuffer off;
            off.addEvent (MidiMessage::noteOff (1, 57), 0);
            run (400, off);   // RELEASE predefinito 80 ms
            expect (run (10, {}) == 0.0f, "after note off and release: silence again");
            expect (vocoder.acceptsMidi(), "vocoder accepts MIDI");
            bool allFound = vocoder.findFactoryPreset() == 0;
            for (int i = 0; i < vocoder.getNumPrograms(); ++i)
            {
                vocoder.setCurrentProgram (i);
                allFound = allFound && vocoder.findFactoryPreset() == i;
            }
            expect (allFound && vocoder.getNumPrograms() >= 6, "vocoder factory presets recognised (defaults first)");

            const int voiceSlot = Engine::firstSlot (Engine::voiceChain) + 6;
            expect (load (engine, voiceSlot, "Vocoder") && engine.getSlotKind (voiceSlot) == Engine::SlotKind::fx,
                    "Vocoder loads on the voice as an FX slot");
            engine.clearSlot (voiceSlot);
        }

        //==========================================================================
        std::cout << "Spectral Freeze follows the guitar" << std::endl;
        {
            SpectralFreeze freeze;
            const double rate = 48000.0;
            const int block = 256;
            freeze.setPlayConfigDetails (2, 2, rate, block);
            freeze.prepareToPlay (rate, block);
            for (auto* c : freeze.getControls())
                if (c->getParameterID() == "dry")
                    c->set (0.0f);   // solo il suono congelato
            AudioBuffer<float> audio (2, block);
            MidiBuffer midi;
            int64 t = 0;
            // nota pizzicata (La 110 Hz, armoniche che calano) per `seconds`, poi silenzio
            const auto pluck = [&] (int64 start, double f)
            {
                const double s = (double) (t - start) / rate;
                if (s < 0.0 || s > 0.6)
                    return 0.0f;
                double v = 0.0;
                for (int k = 1; k <= 6; ++k)
                    v += 0.08 / k * std::exp (-(1.0 + 0.7 * k) * s) * std::sin (MathConstants<double>::twoPi * k * f * s);
                return (float) v;
            };
            auto run = [&] (int blocks, bool bypassed, int64 noteAt = -1, double f = 110.0)
            {
                float peak = 0.0f;
                for (int b = 0; b < blocks; ++b)
                {
                    for (int i = 0; i < block; ++i, ++t)
                        audio.setSample (0, i, noteAt >= 0 ? pluck (noteAt, f) : 0.0f);
                    audio.copyFrom (1, 0, audio, 0, 0, block);
                    if (bypassed)
                        freeze.processBlockBypassed (audio, midi);
                    else
                        freeze.processBlock (audio, midi);
                    peak = jmax (peak, audio.getMagnitude (0, 0, block));
                }
                return peak;
            };
            expect (run (40, false) == 0.0f, "silence in: exact silence out");
            const int64 note = t;
            run (150, false, note);   // 0,8 s: nota e cattura
            const float held = run (40, false);
            expect (held > 0.005f, "Auto: the note goes on after the guitar stops (peak " + String (held) + ")");
            expect (freeze.getDiagnostics().contains ("catture 1"), "one capture for one note: " + freeze.getDiagnostics());

            // spento con il pedale: l'asciutto passa e il suono sfuma, poi silenzio esatto
            const float tail = run (5, true);
            expect (tail > 0.001f, "bypassed: the frozen sound fades instead of stopping");
            run (400, true);
            expect (run (10, true) == 0.0f, "bypassed: after the fade, exact silence");

            bool allFound = freeze.findFactoryPreset() == -1;   // DRY mosso a mano qui sopra
            for (int i = 0; i < freeze.getNumPrograms(); ++i)
            {
                freeze.setCurrentProgram (i);
                allFound = allFound && freeze.findFactoryPreset() == i;
            }
            expect (allFound && freeze.getNumPrograms() >= 6, "Spectral Freeze factory presets recognised");
            expect (freeze.supportsHold(), "Spectral Freeze supports the HOLD footswitch");

            const int guitarSlot = 8;
            expect (load (engine, guitarSlot, "Spectral Freeze") && engine.getSlotKind (guitarSlot) == Engine::SlotKind::fx,
                    "Spectral Freeze loads on the guitar as an FX slot");
            engine.clearSlot (guitarSlot);
        }

        //==========================================================================
        std::cout << "Presets per chain" << std::endl;
        {
            const int voiceSlot = Engine::firstSlot (Engine::voiceChain) + 2;   // posto 3 della voce
            const int voiceButton = Engine::firstButton (Engine::voiceChain);
            expect (load (engine, voiceSlot, "Big Muff Pi") || load (engine, voiceSlot, "Centurion Klone"), "pedal in voice slot 3");
            engine.setButtonControlsSlot (voiceButton, voiceSlot, true);
            engine.setButtonControlsSlot (voiceButton, 2, true);   // posto della chitarra: rifiutato
            expect (engine.getButton (voiceButton).slots == Array<int> { voiceSlot }, "voice footswitch takes only voice slots");

            const auto voiceFile = engine.getPresetFolder (Engine::voiceChain).getChildFile ("Test voice.chainrig");
            expect (engine.savePreset (Engine::voiceChain, voiceFile), "voice preset saved in " + voiceFile.getParentDirectory().getFileName());
            const var saved = JSON::parse (voiceFile);
            expect (saved["chain"].toString() == "voice" && ! saved.hasProperty ("bpm"), "voice preset: chain=voice, no bpm");
            expect (saved["slots"][2]["plugin"].toString().isNotEmpty() && saved["slots"].size() == Engine::numSlots,
                    "voice preset uses local slot numbers (0-9)");
            expect (JSON::toString (saved["buttons"][0]["slots"], true) == "[2]", "voice footswitch saved with local slot 2");

            // la chitarra: un preset, poi un altro; la voce non deve muoversi
            expect (load (engine, 4, "Centurion Klone"), "Klone in guitar slot 5");
            engine.setButtonControlsSlot (1, 4, true);
            engine.setBpm (97.0);
            const auto guitarFile = engine.getPresetFolder (Engine::guitarChain).getChildFile ("Test guitar.chainrig");
            expect (engine.savePreset (Engine::guitarChain, guitarFile), "guitar preset saved");
            const var guitarSaved = JSON::parse (guitarFile);
            expect (! guitarSaved.hasProperty ("chain") && (double) guitarSaved["bpm"] == 97.0, "guitar preset: same format as before (bpm, no chain key)");

            auto* voicePedal = engine.getSlotProcessor (voiceSlot);
            engine.newEmptyPreset (Engine::guitarChain);
            expect (engine.isSlotEmpty (4) && engine.getSlotProcessor (voiceSlot) == voicePedal, "new guitar preset: voice chain untouched");
            String errors;
            expect (engine.loadPreset (Engine::guitarChain, guitarFile, errors), "guitar preset loaded " + errors);
            expect (! engine.isSlotEmpty (4) && engine.getButton (1).slots == Array<int> { 4 }, "guitar slot and footswitch restored");
            expect (engine.getSlotProcessor (voiceSlot) == voicePedal, "voice pedal is the same instance after a guitar preset change");
            expect (! engine.hasUnsavedChanges (Engine::voiceChain) && ! engine.hasUnsavedChanges (Engine::guitarChain), "both clean");

            engine.newEmptyPreset (Engine::voiceChain);
            expect (engine.isSlotEmpty (voiceSlot) && ! engine.isSlotEmpty (4), "new voice preset: guitar untouched");
            expect (engine.loadPreset (Engine::voiceChain, voiceFile, errors), "voice preset loaded " + errors);
            expect (! engine.isSlotEmpty (voiceSlot) && engine.getButton (voiceButton).slots == Array<int> { voiceSlot },
                    "voice slot 3 and voice footswitch restored at global indices");
            expect (approximatelyEqual (engine.getBpm(), 97.0), "loading a voice preset keeps the guitar tempo");

            // modifiche: solo la catena toccata
            engine.setSlotUserBypass (voiceSlot, true);
            expect (engine.hasUnsavedChanges (Engine::voiceChain) && ! engine.hasUnsavedChanges (Engine::guitarChain),
                    "bypass on a voice slot marks only the voice preset as changed");
            engine.setSlotUserBypass (voiceSlot, false);
            engine.savePreset (Engine::voiceChain, voiceFile);
            pump (1700);   // oltre i 1,5 s in cui i cambi dei plugin dopo un caricamento si ignorano
            setParameter (*engine.getSlotProcessor (4), "Gain", 0.9f);
            pump (1200);
            expect (engine.hasUnsavedChanges (Engine::guitarChain) && ! engine.hasUnsavedChanges (Engine::voiceChain),
                    "turning a guitar knob marks only the guitar preset as changed");

            // spostamenti: dentro la catena sì, tra le catene no
            engine.moveSlot (voiceSlot, 4);
            expect (! engine.isSlotEmpty (voiceSlot), "a voice slot cannot be moved into the guitar chain");
            engine.moveSlot (voiceSlot, Engine::firstSlot (Engine::voiceChain) + 7);
            expect (engine.isSlotEmpty (voiceSlot) && ! engine.isSlotEmpty (Engine::firstSlot (Engine::voiceChain) + 7)
                     && engine.getButton (voiceButton).slots == Array<int> { Engine::firstSlot (Engine::voiceChain) + 7 },
                    "move inside the voice chain, footswitch follows");
        }

        //==========================================================================
        std::cout << "Setlist with a voice preset" << std::endl;
        {
            Array<Engine::SetlistEntry> songs;
            songs.add ({ "Song A", "Test guitar", "Test voice" });
            songs.add ({ "Song B", "Test guitar", {} });
            const auto setlistFile = engine.getSetlistFolder().getChildFile ("Test.chainset");
            expect (engine.saveSetlist (setlistFile, songs), "setlist saved");
            const auto read = Engine::readSetlist (setlistFile);
            expect (read.size() == 2 && read[0].voicePreset == "Test voice" && read[1].voicePreset.isEmpty(), "voice preset read back");

            engine.newEmptyPreset (Engine::voiceChain);
            String errors;
            expect (engine.loadSetlistEntry (0, errors), "song A loaded " + errors);
            expect (engine.getCurrentPresetFile (Engine::voiceChain).getFileNameWithoutExtension() == "Test voice", "song A sets the voice preset");
            auto* voicePedal = engine.getSlotProcessor (Engine::firstSlot (Engine::voiceChain) + 2);
            expect (engine.loadSetlistEntry (1, errors), "song B loaded " + errors);
            expect (engine.getSlotProcessor (Engine::firstSlot (Engine::voiceChain) + 2) == voicePedal,
                    "song B (no voice preset) leaves the voice as it is");
            engine.closeSetlist();
        }

        //==========================================================================
        std::cout << "Rename and duplicate presets" << std::endl;
        {
            String errors, renameError;
            const auto guitarFile = engine.getPresetFileByName (Engine::guitarChain, "Test guitar");
            const auto voiceFile = engine.getPresetFileByName (Engine::voiceChain, "Test voice");
            expect (engine.loadPreset (Engine::guitarChain, guitarFile, errors), "guitar preset loaded " + errors);
            expect (engine.loadPreset (Engine::voiceChain, voiceFile, errors), "voice preset loaded " + errors);

            // due scalette: una aperta, una no
            Array<Engine::SetlistEntry> openSongs, otherSongs;
            openSongs.add ({ "One", "Test guitar", "Test voice" });
            openSongs.add ({ "Two", "Other", {} });
            otherSongs.add ({ "Three", "Test guitar", {} });
            const auto openFile = engine.getSetlistFolder().getChildFile ("Rename open.chainset");
            const auto otherFile = engine.getSetlistFolder().getChildFile ("Rename other.chainset");
            expect (Engine::writeSetlistFile (otherFile, otherSongs), "setlist written without opening it");
            expect (engine.getCurrentSetlistFile() != otherFile, "writing a setlist file does not open it");
            expect (engine.saveSetlist (openFile, openSongs), "setlist saved and opened");

            engine.setSlotUserBypass (4, true);   // modifica non salvata: deve restare
            expect (engine.hasUnsavedChanges (Engine::guitarChain), "guitar preset changed before the rename");
            expect (engine.renamePreset (Engine::guitarChain, "Renamed guitar", renameError), "guitar preset renamed ");
            const auto renamed = engine.getPresetFileByName (Engine::guitarChain, "Renamed guitar");
            expect (renamed.existsAsFile() && ! guitarFile.exists(), "file renamed on disk");
            expect (engine.getCurrentPresetFile (Engine::guitarChain) == renamed, "current preset follows the new name");
            expect (engine.props().getValue ("lastPreset") == renamed.getFullPathName(), "lastPreset follows the new name");
            expect (engine.hasUnsavedChanges (Engine::guitarChain), "unsaved changes survive the rename");
            expect (engine.getSetlist()[0].preset == "Renamed guitar" && engine.getSetlist()[1].preset == "Other",
                    "open setlist updated in memory");
            expect (Engine::readSetlist (openFile)[0].preset == "Renamed guitar", "open setlist updated on disk");
            expect (Engine::readSetlist (otherFile)[0].preset == "Renamed guitar" && engine.getCurrentSetlistFile() == openFile,
                    "other setlist updated on disk and not opened");

            expect (! engine.renamePreset (Engine::guitarChain, "Renamed guitar", renameError), "same name refused: ");
            engine.getPresetFileByName (Engine::guitarChain, "Taken").replaceWithText ("{}");
            expect (! engine.renamePreset (Engine::guitarChain, "Taken", renameError) && renamed.existsAsFile(), "existing name refused: ");
            expect (! engine.renamePreset (Engine::guitarChain, "   ", renameError), "empty name refused: ");
            expect (engine.renamePreset (Engine::guitarChain, "renamed GUITAR", renameError)
                     && engine.getCurrentPresetFile (Engine::guitarChain).getFileName() == "renamed GUITAR.chainrig"
                     && engine.getPresetFolder (Engine::guitarChain).findChildFiles (File::findFiles, false, "renamed GUITAR.chainrig")
                            .getFirst().getFileName() == "renamed GUITAR.chainrig",
                    "rename that changes only the case");

            expect (engine.renamePreset (Engine::voiceChain, "Renamed voice", renameError), "voice preset renamed ");
            expect (engine.getSetlist()[0].voicePreset == "Renamed voice" && engine.props().getValue ("lastVoicePreset").endsWith ("Renamed voice.chainrig"),
                    "voice rename updates voicePreset and lastVoicePreset");

            const auto guitarText = engine.getCurrentPresetFile (Engine::guitarChain).loadFileAsString();
            expect (engine.duplicatePreset (Engine::guitarChain, "Copy of guitar", renameError), "guitar preset duplicated ");
            const auto copy = engine.getPresetFileByName (Engine::guitarChain, "Copy of guitar");
            expect (copy.loadFileAsString() == guitarText, "copy has the saved content");
            expect (engine.getCurrentPresetFile (Engine::guitarChain).getFileName() == "renamed GUITAR.chainrig"
                     && engine.hasUnsavedChanges (Engine::guitarChain), "after duplicating, the current preset (and its changes) stays");
            expect (! engine.duplicatePreset (Engine::guitarChain, "Copy of guitar", renameError), "duplicate onto an existing name refused");

            // di nuovo come prima, per le prove dopo
            engine.setSlotUserBypass (4, false);
            expect (engine.renamePreset (Engine::guitarChain, "Test guitar", renameError) && engine.renamePreset (Engine::voiceChain, "Test voice", renameError),
                    "names restored ");
            copy.deleteFile();
            engine.getPresetFileByName (Engine::guitarChain, "Taken").deleteFile();
            engine.closeSetlist();
            openFile.deleteFile();
            otherFile.deleteFile();
        }

        //==========================================================================
        if (presetSource.isDirectory())
        {
            std::cout << "Existing guitar presets (copies)" << std::endl;
            for (const auto& original : presetSource.findChildFiles (File::findFiles, false, "*.chainrig"))
            {
                const auto copy = engine.getPresetFolder (Engine::guitarChain).getChildFile (original.getFileName());
                original.copyFileTo (copy);
                String errors;
                const auto t0 = Time::getMillisecondCounterHiRes();
                const bool ok = engine.loadPreset (Engine::guitarChain, copy, errors);
                const auto ms = Time::getMillisecondCounterHiRes() - t0;
                const auto resaved = copy.getSiblingFile ("resaved.chainrig");
                engine.savePreset (Engine::guitarChain, resaved);
                const bool same = summary (JSON::parse (original)) == summary (JSON::parse (resaved));
                expect (ok && same, original.getFileName() + ": loads and saves back the same chain (" + String (ms, 0) + " ms)"
                                       + (errors.isNotEmpty() ? " errors: " + errors : String()));
                if (! same)
                    std::cout << summary (JSON::parse (original)) << "---\n" << summary (JSON::parse (resaved)) << std::endl;
                resaved.deleteFile();
            }
        }

        // recupero: scritto ogni 10 s se c'è qualcosa da salvare
        std::cout << "Recovery file" << std::endl;
        String reloadErrors;
        engine.loadPreset (Engine::guitarChain, engine.getPresetFileByName (Engine::guitarChain, "Test guitar"), reloadErrors);
        engine.setSlotUserBypass (4, true);
        pump (10600);
        const auto recovery = engine.props().getFile().getSiblingFile ("recovery.chainrig");
        const var rec = JSON::parse (recovery);
        expect (rec["version"].toString() == "2" && rec["guitar"].isObject() && rec["voice"].isObject(),
                "recovery v2 has both chains");
        expect (rec["voice"]["slots"][2]["plugin"].toString().isNotEmpty() && rec["guitar"]["slots"][4]["plugin"].toString().isNotEmpty(),
                "recovery contains the voice and guitar pedals");
    }

    // ripristino di un file di recupero vecchio (solo chitarra, alla radice) e di uno nuovo
    {
        std::cout << "Recovery restore" << std::endl;
        const auto settingsDir = Paths::settingsFolder();
        const auto guitarPreset = Paths::special (File::userDocumentsDirectory).getChildFile ("ChainRig/Preset/Test guitar.chainrig");
        auto old = JSON::parse (guitarPreset);
        if (auto* obj = old.getDynamicObject())
        {
            obj->setProperty ("recoveryOf", guitarPreset.getFullPathName());
            obj->setProperty ("dirty", true);
        }
        settingsDir.getChildFile ("recovery.chainrig").replaceWithText (JSON::toString (old));

        Engine engine;
        checkIsolated (engine);
        engine.deviceManager.addAudioDeviceType (std::make_unique<FakeType>());
        engine.deviceManager.setCurrentAudioDeviceType ("Test", true);
        pump();
        expect (! engine.isSlotEmpty (4) && engine.hasUnsavedChanges (Engine::guitarChain), "old recovery file restores the guitar (dirty)");
        expect (engine.getCurrentPresetFile (Engine::voiceChain).getFileName() == "Test voice.chainrig"
                 && ! engine.isSlotEmpty (Engine::firstSlot (Engine::voiceChain) + 2),
                "voice comes back from its last preset");
    }

    std::cout << (failures == 0 ? "ALL PASSED" : String (failures) + " FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
