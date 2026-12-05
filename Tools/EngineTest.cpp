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
#include "../Source/Paths.h"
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
