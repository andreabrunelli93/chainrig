// La finestra del plugin di un pedale (trim + pedale) disegnata in un PNG, senza DAW.
// Apre e chiude l'editor due volte: la seconda è il caso "riaperta" che nei posti dava l'editor generico.
//   pedal_plugin_snapshot out.png

#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>

using namespace juce;

AudioProcessor* JUCE_CALLTYPE createPluginFilter();

int main (int argc, char* argv[])
{
    ScopedJuceInitialiser_GUI gui;

    if (argc < 2)
    {
        std::cerr << "uso: pedal_plugin_snapshot out.png\n";
        return 1;
    }

    std::unique_ptr<AudioProcessor> plugin (createPluginFilter());
    plugin->setPlayConfigDetails (1, 2, 48000.0, 128);
    plugin->prepareToPlay (48000.0, 128);

    for (int round = 0; round < 2; ++round)
    {
        std::unique_ptr<AudioProcessorEditor> editor (plugin->createEditorAndMakeActive());
        if (editor == nullptr)
        {
            std::cerr << "nessun editor (giro " << round + 1 << ")\n";
            return 1;
        }
        std::cout << "giro " << round + 1 << ": " << editor->getWidth() << " x " << editor->getHeight() << "\n";

        if (round == 1)
        {
            const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
            File out = File::getCurrentWorkingDirectory().getChildFile (argv[1]);
            out.deleteFile();
            FileOutputStream stream (out);
            PNGImageFormat png;
            if (! stream.openedOk() || ! png.writeImageToStream (image, stream))
                return 1;
        }

        plugin->editorBeingDeleted (editor.get());
        editor.reset();
    }

    plugin->releaseResources();
    return 0;
}
