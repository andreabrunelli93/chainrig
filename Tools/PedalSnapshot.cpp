// Disegna la finestra di un pedale integrato in un PNG, senza aprire l'app (per controllarne l'aspetto):
//   pedal_snapshot "<identifier>" out.png [gain=7 ...] [--scale 2]
//   pedal_snapshot --board out.png [--scale 0.5]   tutte le finestre dei pedali in una griglia
//   pedal_snapshot --thumbs out.png [--height 190]  le miniature dei posti: pedali, testata e cassa,
//                                                   cartuccia, scatole neutre

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Source/Pedals/Pedals.h"
#include "../Source/Look.h"
#include "../Source/SlotArt.h"
#include "../Source/Pedals/PedalArt.h"

using namespace juce;

int main (int argc, char* argv[])
{
    ScopedJuceInitialiser_GUI gui;

    StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (String::fromUTF8 (argv[i]));

    if (args.size() < 2)
    {
        std::cerr << "uso: pedal_snapshot \"<identifier>\" out.png [param=valore ...] [--scale 2]\n";
        return 2;
    }

    const auto writePng = [] (const Image& image, const String& name)
    {
        const File file = File::getCurrentWorkingDirectory().getChildFile (name);
        file.deleteFile();
        FileOutputStream out (file);
        PNGImageFormat png;
        return out.openedOk() && png.writeImageToStream (image, out);
    };

    if (args[0] == "--board")
    {
        float scale = 0.5f;
        if (const int i = args.indexOf ("--scale"); i >= 0 && i + 1 < args.size())
            scale = args[i + 1].getFloatValue();

        StageLookAndFeel stage;
        LookAndFeel::setDefaultLookAndFeel (&stage);
        const auto& entries = Pedals::all();
        const int columns = 6, gap = 12;
        const int cw = roundToInt (440.0f * scale), ch = roundToInt (760.0f * scale);
        const int rows = ((int) entries.size() + columns - 1) / columns;
        Image board (Image::ARGB, columns * (cw + gap) + gap, rows * (ch + gap) + gap, true);
        {
            Graphics g (board);
            g.fillAll (Colour (0xff0b0c0e));
            for (size_t i = 0; i < entries.size(); ++i)
            {
                auto pedal = entries[i].create();
                std::unique_ptr<AudioProcessorEditor> editor (pedal->createEditor());
                const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, scale);
                g.drawImageAt (image, gap + (int) (i % columns) * (cw + gap), gap + (int) (i / columns) * (ch + gap));
            }
        }
        LookAndFeel::setDefaultLookAndFeel (nullptr);
        if (! writePng (board, args[1]))
            return 1;
        std::cout << args[1] << ": " << board.getWidth() << " x " << board.getHeight() << "\n";
        return 0;
    }

    if (args[0] == "--thumbs")
    {
        float h = 190.0f;
        if (const int i = args.indexOf ("--height"); i >= 0 && i + 1 < args.size())
            h = args[i + 1].getFloatValue();
        const float w = h * PedalArt::width / PedalArt::height, gap = 16.0f;
        const auto& entries = Pedals::all();
        const int items = (int) entries.size() + 5, columns = 11;
        const int rows = (items + columns - 1) / columns;
        Image board (Image::ARGB, roundToInt ((float) columns * (w + gap) + gap), roundToInt ((float) rows * (h + gap) + gap), true);
        Graphics g (board);
        g.fillAll (Colour (0xff16181b));
        int n = 0;
        const auto cell = [&] { const auto r = juce::Rectangle<float> (gap + (float) (n % columns) * (w + gap), gap + (float) (n / columns) * (h + gap), w, h); ++n; return r; };
        for (auto& e : entries)
        {
            auto pedal = e.create();
            const auto image = PedalArt::renderEnclosure (*pedal, h / PedalArt::height);
            PedalArt::drawThumbnail (g, *pedal, image, cell(), n % 3 != 1);
        }
        g.drawImageAt (SlotArt::render (SlotArt::Art::ampCab, Engine::SlotKind::amp, (int) w, (int) h), (int) cell().getX(), (int) (gap + (float) ((n - 1) / columns) * (h + gap)));
        g.drawImageAt (SlotArt::render (SlotArt::Art::capture, Engine::SlotKind::amp, (int) w, (int) h), (int) cell().getX(), (int) (gap + (float) ((n - 1) / columns) * (h + gap)));
        for (auto kind : { Engine::SlotKind::reverb, Engine::SlotKind::delay, Engine::SlotKind::fx })
            SlotArt::draw (g, SlotArt::Art::generic, kind, cell());
        if (! writePng (board, args[1]))
            return 1;
        std::cout << args[1] << ": " << board.getWidth() << " x " << board.getHeight() << "\n";
        return 0;
    }

    auto* entry = Pedals::find (args[0]);
    if (entry == nullptr)
    {
        std::cerr << "pedale sconosciuto: " << args[0] << "\n";
        return 2;
    }

    float scale = 2.0f;
    if (const int i = args.indexOf ("--scale"); i >= 0 && i + 1 < args.size())
        scale = args[i + 1].getFloatValue();

    auto pedal = entry->create();
    for (auto& a : args)
        if (a.contains ("="))
            for (auto* k : pedal->getControls())
                if (k->getParameterID() == a.upToFirstOccurrenceOf ("=", false, false))
                    k->set (a.fromFirstOccurrenceOf ("=", false, false).getFloatValue());

    StageLookAndFeel look;
    LookAndFeel::setDefaultLookAndFeel (&look);
    {
        std::unique_ptr<AudioProcessorEditor> editor (pedal->createEditor());
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, scale);

        const File file = File::getCurrentWorkingDirectory().getChildFile (args[1]);
        file.deleteFile();
        FileOutputStream out (file);
        PNGImageFormat png;
        if (! out.openedOk() || ! png.writeImageToStream (image, out))
        {
            std::cerr << "non riesco a scrivere " << args[1] << "\n";
            return 1;
        }
        std::cout << args[1] << ": " << editor->getWidth() << " x " << editor->getHeight() << " (x" << scale << ")\n";
    }
    LookAndFeel::setDefaultLookAndFeel (nullptr);
    return 0;
}
