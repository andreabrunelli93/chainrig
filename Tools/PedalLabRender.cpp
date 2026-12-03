// Strumento di prova dei pedali integrati, senza interfaccia né scheda audio:
//   pedal_lab_render "<identifier>" in.wav out.wav [--block 128] [--expression-sweep 2] [--key chiave.wav] [gain=7 tone=5 ...]
//   --expression-sweep S: pedale d'espressione MIDI da 0 a 127 in S secondi e ritorno, a scalini di 1/127
// Legge il WAV (canale sinistro), lo passa nel pedale a blocchi, scrive un WAV float a 2 canali
// e stampa il tempo per blocco rispetto al tempo disponibile.
// Con --list elenca i pedali.
//
// Un plugin VST3 esterno al posto del pedale (per misurarlo come riferimento, i file restano in locale):
//   pedal_lab_render --vst3 plugin.vst3 in.wav out.wav [--block 128] [--stereo-in] [--preroll 1] [--offline] ["Nome parametro=0.5" "Mode~Plate" ...]
//   --preroll S: secondi di silenzio passati al plugin prima del file (predefinito 1)
//   Nome=0.5 imposta il valore normalizzato 0-1, Nome~testo lo imposta dal testo mostrato dal plugin
//   (getValueForText). Il nome è quello del parametro o il suo ID, maiuscole indifferenti.
//   pedal_lab_render --vst3 plugin.vst3 --params [Nome=…]: elenca i parametri con valore e testo.

#include <juce_audio_formats/juce_audio_formats.h>
#include "../Source/Pedals/Pedals.h"
#include "../Source/Pedals/Expression.h"
#include "../Source/Pedals/InputKey.h"

using namespace juce;

// La finestra del pedale non serve qui (e porterebbe con sé tutta l'interfaccia)
AudioProcessorEditor* PedalProcessor::createEditor() { return nullptr; }

static double percentile (std::vector<double> v, double q)
{
    if (v.empty())
        return 0.0;
    std::sort (v.begin(), v.end());
    return v[(size_t) jlimit (0, (int) v.size() - 1, (int) (q * (double) v.size()))];
}

// Legge il WAV d'ingresso: sinistro su entrambi i canali, o i due canali con --stereo-in
static bool readInput (const String& path, bool stereo, AudioBuffer<float>& audio, double& rate)
{
    AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (File::getCurrentWorkingDirectory().getChildFile (path)));
    if (reader == nullptr)
    {
        std::cerr << "non riesco a leggere " << path << "\n";
        return false;
    }
    const int length = (int) reader->lengthInSamples;
    rate = reader->sampleRate;
    audio.setSize (2, length);
    audio.clear();
    reader->read (&audio, 0, length, 0, true, stereo && reader->numChannels > 1);
    if (! (stereo && reader->numChannels > 1))
        audio.copyFrom (1, 0, audio, 0, 0, length);
    return true;
}

static bool writeOutput (const String& path, const AudioBuffer<float>& audio, double rate)
{
    const File outFile = File::getCurrentWorkingDirectory().getChildFile (path);
    outFile.deleteFile();
    WavAudioFormat wav;
    std::unique_ptr<OutputStream> stream = std::make_unique<FileOutputStream> (outFile);
    auto writer = wav.createWriterFor (stream, AudioFormatWriterOptions{}
                                                   .withSampleRate (rate)
                                                   .withNumChannels (2)
                                                   .withBitsPerSample (32)
                                                   .withSampleFormat (AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (writer == nullptr)
    {
        std::cerr << "non riesco a scrivere " << path << "\n";
        return false;
    }
    writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    return true;
}

static int countBad (const AudioBuffer<float>& audio)
{
    int bad = 0;
    for (int c = 0; c < audio.getNumChannels(); ++c)
        for (int i = 0; i < audio.getNumSamples(); ++i)
            if (! std::isfinite (audio.getSample (c, i)))
                ++bad;
    return bad;
}

// Valore normalizzato per un testo. Molti VST3 non implementano getValueForText (Valhalla dà 0 o il numero
// così com'è): allora si cerca nell'intervallo 0-1 il testo uguale (scelte) o il numero più vicino (con bisezione)
static float valueForText (AudioProcessorParameter& p, const String& text)
{
    // alcuni plugin (Valhalla) descrivono sempre il valore attuale, qualunque v si passi: si imposta prima
    const auto shown = [&p] (float v) { p.setValue (v); return p.getText (v, 256).trim(); };
    if (const float v = p.getValueForText (text); shown (v).equalsIgnoreCase (text))
        return v;

    const int points = 4000;
    for (int i = 0; i <= points; ++i)
        if (shown ((float) i / points).equalsIgnoreCase (text))
            return (float) i / points;

    if (! text.containsAnyOf ("0123456789"))
    {
        std::cerr << "testo non trovato: " << text << "\n";
        return p.getValue();
    }
    const double target = text.getDoubleValue();
    const auto number = [&] (float v) { return shown (v).getDoubleValue(); };
    int best = 0;
    for (int i = 1; i <= points; ++i)
        if (std::abs (number ((float) i / points) - target) < std::abs (number ((float) best / points) - target))
            best = i;
    // bisezione tra i vicini, se il numero cresce o cala in modo monotono
    float lo = (float) jmax (0, best - 1) / points, hi = (float) jmin (points, best + 1) / points;
    const bool rising = number (hi) >= number (lo);
    if ((number (lo) - target) * (number (hi) - target) <= 0.0)
        for (int k = 0; k < 40; ++k)
        {
            const float mid = 0.5f * (lo + hi);
            if ((number (mid) < target) == rising)
                lo = mid;
            else
                hi = mid;
        }
    else
        lo = hi = (float) best / points;
    return std::abs (number (lo) - target) <= std::abs (number (hi) - target) ? lo : hi;
}

// Parametri "Nome=0.5" (normalizzato) o "Nome~testo" di un plugin esterno
static bool setHostedParameters (AudioProcessor& plugin, const StringArray& args, int first)
{
    bool ok = true;
    for (int i = first; i < args.size(); ++i)
    {
        const bool byText = args[i].contains ("~") && ! args[i].upToFirstOccurrenceOf ("~", false, false).contains ("=");
        const auto sep = byText ? "~" : "=";
        if (! args[i].contains (sep) || args[i].startsWith ("--"))
            continue;
        const auto name = args[i].upToFirstOccurrenceOf (sep, false, false).trim();
        const auto value = args[i].fromFirstOccurrenceOf (sep, false, false).trim();
        AudioProcessorParameter* found = nullptr;
        for (auto* p : plugin.getParameters())
        {
            auto id = String();
            if (auto* h = dynamic_cast<HostedAudioProcessorParameter*> (p))
                id = h->getParameterID();
            if (p->getName (256).equalsIgnoreCase (name) || id.equalsIgnoreCase (name))
                found = p;
        }
        if (found == nullptr)
        {
            std::cerr << "parametro sconosciuto: " << name << " (usa --params)\n";
            ok = false;
            continue;
        }
        const float v = byText ? valueForText (*found, value) : jlimit (0.0f, 1.0f, value.getFloatValue());
        found->setValueNotifyingHost (v);
        if (byText)
            std::cerr << name << " = " << found->getText (found->getValue(), 256) << " " << found->getLabel()
                      << " (" << String (found->getValue(), 6) << ")\n";
    }
    return ok;
}

static int runVst3 (const StringArray& args)
{
    // VST3 sul Mac vuole il MessageManager anche senza finestre
    ScopedJuceInitialiser_GUI gui;

    VST3PluginFormat format;
    OwnedArray<PluginDescription> types;
    const auto file = File::getCurrentWorkingDirectory().getChildFile (args[1]);
    format.findAllTypesForFile (types, file.getFullPathName());
    if (types.isEmpty())
    {
        std::cerr << "nessun plugin VST3 in " << file.getFullPathName() << "\n";
        return 2;
    }

    const bool listOnly = args.contains ("--params");
    int block = 128;
    if (const int i = args.indexOf ("--block"); i >= 0 && i + 1 < args.size())
        block = jmax (1, args[i + 1].getIntValue());

    AudioBuffer<float> audio;
    double rate = 48000.0;
    if (! listOnly && (args.size() < 4 || ! readInput (args[2], args.contains ("--stereo-in"), audio, rate)))
    {
        if (args.size() < 4)
            std::cerr << "uso: pedal_lab_render --vst3 plugin.vst3 in.wav out.wav [Nome=0.5 Nome~testo ...]\n";
        return 1;
    }

    String error;
    auto plugin = format.createInstanceFromDescription (*types[0], rate, block, error);
    if (plugin == nullptr)
    {
        std::cerr << "non riesco a creare " << types[0]->name << ": " << error << "\n";
        return 1;
    }

    AudioProcessor::BusesLayout stereo;
    stereo.inputBuses.add (AudioChannelSet::stereo());
    stereo.outputBuses.add (AudioChannelSet::stereo());
    if (! plugin->setBusesLayout (stereo))
        std::cerr << "attenzione: il plugin non accetta 2 in / 2 out\n";
    plugin->setPlayConfigDetails (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels(), rate, block);

    const bool ok = setHostedParameters (*plugin, args, listOnly ? 2 : 4);

    if (listOnly)
    {
        std::cout << types[0]->name << " " << types[0]->version << " (" << types[0]->manufacturerName << ")\n";
        int index = 0;
        for (auto* p : plugin->getParameters())
        {
            auto id = String();
            if (auto* h = dynamic_cast<HostedAudioProcessorParameter*> (p))
                id = h->getParameterID();
            std::cout << "  " << index++ << "  " << p->getName (256) << "  [" << id << "]  " << String (p->getValue(), 4)
                      << "  = " << p->getText (p->getValue(), 256) << " " << p->getLabel() << "\n";
        }
        return ok ? 0 : 1;
    }
    if (! ok)
        return 2;

    // --offline: come un bounce del DAW (i plugin dei pedali usano allora la copia con più oversampling)
    plugin->setNonRealtime (args.contains ("--offline"));
    plugin->prepareToPlay (rate, block);

    const int length = audio.getNumSamples();
    const int channels = jmax (2, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels());
    AudioBuffer<float> work (channels, block);
    MidiBuffer midi;

    // Silenzio prima del file: i parametri appena impostati scorrono verso il valore nei primi blocchi
    // (VintageVerb perde quasi del tutto un impulso al primo campione)
    double preroll = 1.0;
    if (const int i = args.indexOf ("--preroll"); i >= 0 && i + 1 < args.size())
        preroll = jmax (0.0, args[i + 1].getDoubleValue());
    for (int done = 0; done < (int) (preroll * rate); done += block)
    {
        work.clear();
        plugin->processBlock (work, midi);
    }
    std::vector<double> times;
    double total = 0.0;
    for (int start = 0; start < length; start += block)
    {
        const int n = jmin (block, length - start);
        work.setSize (channels, n, false, false, true);
        work.clear();
        for (int c = 0; c < 2; ++c)
            work.copyFrom (c, 0, audio, c, start, n);
        midi.clear();
        const auto t0 = Time::getHighResolutionTicks();
        plugin->processBlock (work, midi);
        const double seconds = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - t0);
        total += seconds;
        times.push_back (seconds);
        for (int c = 0; c < 2; ++c)
            audio.copyFrom (c, start, work, jmin (c, plugin->getTotalNumOutputChannels() - 1), 0, n);
    }
    plugin->releaseResources();

    const int bad = countBad (audio);
    if (! writeOutput (args[3], audio, rate))
        return 1;

    const double budget = block / rate;
    std::cout << types[0]->name << " " << types[0]->version << ": " << times.size() << " blocchi da " << block << " a " << rate
              << " Hz, latenza " << plugin->getLatencySamples() << " campioni, coda " << String (plugin->getTailLengthSeconds(), 2) << " s\n"
              << "  tempo medio " << String (100.0 * total / (double) times.size() / budget, 2) << "% del blocco, 99,9 percentile "
              << String (100.0 * percentile (times, 0.999) / budget, 1) << "%\n"
              << "  NaN/Inf: " << bad << "\n";
    return bad == 0 ? 0 : 1;
}

int main (int argc, char* argv[])
{
    StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (String::fromUTF8 (argv[i]));

    if (args.size() >= 2 && args[0] == "--vst3")
        return runVst3 (args);

    if (args.contains ("--list"))
    {
        for (auto& p : Pedals::all())
            std::cout << p.info.identifier << "  (" << p.info.name << ")\n";
        return 0;
    }

    // --describe "<identifier>" [param=valore ...]: descrizione del plugin e stato (base64 di JUCE) da
    // incollare in un preset di prova scritto a mano (chiavi "plugin" e "state" di un posto)
    if (args.size() >= 2 && args[0] == "--describe")
    {
        auto* e = Pedals::find (args[1]);
        if (e == nullptr)
            return 2;
        auto pedal = e->create();
        for (int i = 2; i < args.size(); ++i)
            for (auto* k : pedal->getControls())
                if (k->getParameterID() == args[i].upToFirstOccurrenceOf ("=", false, false))
                    k->set (args[i].fromFirstOccurrenceOf ("=", false, false).getFloatValue());
        MemoryBlock state;
        pedal->getStateInformation (state);
        std::cout << PedalProcessor::describe (e->info).createXml()->toString (XmlElement::TextFormat().singleLine()) << "\n"
                  << state.toBase64Encoding() << "\n";
        return 0;
    }

    if (args.size() < 3)
    {
        std::cerr << "uso: pedal_lab_render \"<identifier>\" in.wav out.wav [--block 128] [--os N] [param=valore ...]\n";
        return 2;
    }

    auto* entry = Pedals::find (args[0]);
    if (entry == nullptr)
    {
        std::cerr << "pedale sconosciuto: " << args[0] << " (usa --list)\n";
        return 2;
    }

    int block = 128;
    if (const int i = args.indexOf ("--block"); i >= 0 && i + 1 < args.size())
        block = jmax (1, args[i + 1].getIntValue());

    double sweepSeconds = 0.0;
    if (const int i = args.indexOf ("--expression-sweep"); i >= 0 && i + 1 < args.size())
        sweepSeconds = jmax (0.01, args[i + 1].getDoubleValue());

    AudioBuffer<float> audio;
    double rate = 48000.0;
    if (! readInput (args[1], args.contains ("--stereo-in"), audio, rate))
        return 1;
    const int length = audio.getNumSamples();

    AudioFormatManager formats;
    formats.registerBasicFormats();

    // --key file.wav: segnale dello stadio d'ingresso (InputKey) per i pedali che lo usano (noise gate)
    AudioBuffer<float> keyAudio;
    if (const int i = args.indexOf ("--key"); i >= 0 && i + 1 < args.size())
    {
        std::unique_ptr<AudioFormatReader> keyReader (formats.createReaderFor (File::getCurrentWorkingDirectory().getChildFile (args[i + 1])));
        if (keyReader == nullptr)
        {
            std::cerr << "non riesco a leggere " << args[i + 1] << "\n";
            return 1;
        }
        keyAudio.setSize (1, length);
        keyAudio.clear();
        keyReader->read (&keyAudio, 0, jmin (length, (int) keyReader->lengthInSamples), 0, true, false);
    }

    auto pedal = entry->create();
    pedal->setPlayConfigDetails (2, 2, rate, block);

    // --os N: ordine di oversampling diverso da quello del pedale (2^N), per scegliere quello giusto
    if (const int i = args.indexOf ("--os"); i >= 0 && i + 1 < args.size())
        pedal->setOversamplingOrder (args[i + 1].getIntValue());

    for (int i = 3; i < args.size(); ++i)
    {
        if (! args[i].contains ("="))
            continue;
        const auto id = args[i].upToFirstOccurrenceOf ("=", false, false);
        const auto value = args[i].fromFirstOccurrenceOf ("=", false, false).getFloatValue();
        bool found = false;
        for (auto* k : pedal->getControls())
            if (k->getParameterID() == id)
            {
                k->set (value);
                found = true;
            }
        if (! found)
            std::cerr << "manopola sconosciuta: " << id << "\n";
    }

    pedal->prepareToPlay (rate, block);

    MidiBuffer midi;
    double total = 0.0, worst = 0.0;
    int blocks = 0, worstBlock = 0;
    std::vector<double> times;
    for (int start = 0; start < length; start += block)
    {
        const int n = jmin (block, length - start);
        AudioBuffer<float> view (audio.getArrayOfWritePointers(), 2, start, n);
        if (sweepSeconds > 0.0)
        {
            const double t = std::fmod ((double) start / rate / sweepSeconds, 2.0);   // 0 … 2: su e giù
            const int cc = jlimit (0, 127, (int) std::floor ((t < 1.0 ? t : 2.0 - t) * 127.0 + 0.5));
            ExpressionPedal::value = (float) cc / 127.0f;
        }
        if (keyAudio.getNumSamples() > 0)
            InputKey::publish (pedal->getInputKeySource(), keyAudio.getReadPointer (0, start), n);
        const auto t0 = Time::getHighResolutionTicks();
        pedal->processBlock (view, midi);
        const double seconds = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - t0);
        total += seconds;
        times.push_back (seconds);
        if (seconds > worst)
        {
            worst = seconds;
            worstBlock = blocks;
        }
        ++blocks;
    }

    const int bad = countBad (audio);
    if (! writeOutput (args[2], audio, rate))
        return 1;

    const double budget = block / rate;
    std::cout << entry->info.name << ": " << blocks << " blocchi da " << block << " a " << rate << " Hz, latenza "
              << pedal->getLatencySamples() << " campioni\n"
              << "  tempo medio " << String (total / blocks * 1e6, 1) << " us (" << String (100.0 * total / blocks / budget, 2)
              << "% del blocco), massimo " << String (worst * 1e6, 1) << " us (" << String (100.0 * worst / budget, 1)
              << "%, blocco " << worstBlock << ")\n"
              << "  99,9 percentile " << String (100.0 * percentile (times, 0.999) / budget, 1) << "% del blocco\n"
              << "  NaN/Inf: " << bad << "\n";
    if (const auto diagnostics = pedal->getDiagnostics(); diagnostics.isNotEmpty())
        std::cout << "  " << diagnostics << "\n";
    return bad == 0 ? 0 : 1;
}
