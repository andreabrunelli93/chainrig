#pragma once

#include <juce_core/juce_core.h>

//==============================================================================
/** Cartelle dell'utente usate da ChainRig (impostazioni, registro, preset, registrazioni).

    CHAINRIG_TEST_HOME (solo per i programmi di prova) le sposta tutte dentro una cartella di prova:
    su macOS JUCE non legge HOME, quindi senza questa variabile una prova scriverebbe nelle cartelle vere. */
namespace Paths
{
    inline juce::File testHome()
    {
        const auto path = juce::SystemStats::getEnvironmentVariable ("CHAINRIG_TEST_HOME", {});
        return path.isNotEmpty() ? juce::File (path) : juce::File();
    }

    inline juce::File special (juce::File::SpecialLocationType type)
    {
        const auto home = testHome();

        if (home == juce::File())
            return juce::File::getSpecialLocation (type);

        if (type == juce::File::userDocumentsDirectory)       return home.getChildFile ("Documents");
        if (type == juce::File::userApplicationDataDirectory) return home.getChildFile ("Library");
        if (type == juce::File::userHomeDirectory)            return home;
        return juce::File::getSpecialLocation (type);
    }

    /** Dove stanno ChainRig.settings, scan.log e il file di recupero. */
    inline juce::File settingsFolder()
    {
       #if JUCE_MAC
        return special (juce::File::userApplicationDataDirectory).getChildFile ("Application Support").getChildFile ("ChainRig");
       #else
        return special (juce::File::userApplicationDataDirectory).getChildFile ("ChainRig");
       #endif
    }
}
