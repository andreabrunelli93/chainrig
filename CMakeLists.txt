cmake_minimum_required(VERSION 3.22)

project(ChainRig VERSION 0.6.0)

# Windows: runtime C++ statico, così sul computer di destinazione non serve installare il Visual C++ Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Bluetooth LE MIDI (pedaliere BT senza chiavetta USB). Richiede le intestazioni WinRT
# del Windows SDK: se la build fallisce con questa opzione, lasciala OFF.
option(CHAINRIG_BLUETOOTH_MIDI "Abilita MIDI Bluetooth LE su Windows (WinRT)" OFF)

# Se hai già JUCE sul disco, passa -DJUCE_PATH=C:/percorso/JUCE per non scaricarlo.
set(JUCE_PATH "" CACHE PATH "Percorso di una copia locale di JUCE (facoltativo)")

if(JUCE_PATH)
    add_subdirectory(${JUCE_PATH} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# Neural Amp Modeler (MIT): il motore delle catture NAM per il posto "NAM" integrato.
# Con -DNAM_PATH=... usi una copia locale di NeuralAmpModelerCore (con i sottomoduli).
set(NAM_PATH "" CACHE PATH "Percorso di una copia locale di NeuralAmpModelerCore (facoltativo)")

if(NOT NAM_PATH)
    include(FetchContent)
    FetchContent_Declare(nam_core
        GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore.git
        GIT_TAG v0.6.0
        GIT_SHALLOW TRUE
        GIT_SUBMODULES "Dependencies/eigen" "Dependencies/AudioDSPTools"
        SOURCE_SUBDIR _non_compilare_gli_strumenti)   # solo i sorgenti: il loro CMakeLists compila anche i tool
    FetchContent_MakeAvailable(nam_core)
    set(NAM_PATH ${nam_core_SOURCE_DIR})
endif()

# Ableton Link (GPLv2 o successiva, compatibile con l'AGPLv3): tempo condiviso con altri programmi
# (sequencer, Ableton Live, app sul telefono). Spento = niente Link, l'interruttore non compare.
option(CHAINRIG_LINK "Ableton Link per il tempo condiviso" ON)
if(CHAINRIG_LINK)
    include(FetchContent)
    FetchContent_Declare(link
        GIT_REPOSITORY https://github.com/Ableton/link.git
        GIT_TAG Link-4.1.1
        GIT_SHALLOW TRUE
        GIT_SUBMODULES modules/asio-standalone)
    FetchContent_GetProperties(link)
    if(NOT link_POPULATED)
        cmake_policy(PUSH)
        if(POLICY CMP0169)
            cmake_policy(SET CMP0169 OLD)
        endif()
        FetchContent_Populate(link)   # solo i sorgenti: il loro CMakeLists compila esempi e prove
        cmake_policy(POP)
    endif()
    include(${link_SOURCE_DIR}/AbletonLinkConfig.cmake)
    set(CMAKE_CXX_STANDARD 20)   # AbletonLinkConfig.cmake la porta a 17 per tutto il progetto
endif()

file(GLOB NAM_SOURCES "${NAM_PATH}/NAM/*.cpp" "${NAM_PATH}/NAM/*/*.cpp")
# OBJECT e non STATIC: le architetture si registrano con oggetti statici che il linker scarterebbe
add_library(nam_core OBJECT ${NAM_SOURCES})
target_include_directories(nam_core SYSTEM PUBLIC
    "${NAM_PATH}"
    "${NAM_PATH}/Dependencies/eigen"
    "${NAM_PATH}/Dependencies/nlohmann"
    "${NAM_PATH}/Dependencies/AudioDSPTools/dsp")
target_compile_definitions(nam_core PUBLIC NAM_ENABLE_A2_FAST)
if(WIN32)
    target_compile_definitions(nam_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
if(MSVC)
    target_compile_options(nam_core PRIVATE /bigobj /W0)
else()
    target_compile_options(nam_core PRIVATE -w)
endif()

juce_add_gui_app(ChainRig
    PRODUCT_NAME "ChainRig"
    COMPANY_NAME "ChainRig"
    BUNDLE_ID "com.chainrig.app"
    # Icona dell'app (JUCE genera .icns per macOS e .ico per Windows)
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/logo-1024.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/assets/logo-1024.png"
    # macOS: senza questo permesso l'ingresso della scheda audio arriva muto
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "ChainRig usa l'ingresso della scheda audio per la chitarra."
    # macOS 15: Ableton Link usa la rete locale (multicast) anche tra due programmi sullo stesso Mac
    PLIST_TO_MERGE "<plist><dict><key>NSLocalNetworkUsageDescription</key><string>ChainRig uses the local network for Ableton Link, to share the tempo with other music apps.</string></dict></plist>")

target_sources(ChainRig PRIVATE
    Source/Main.cpp
    Source/MacActivity.h
    Source/Engine.cpp
    Source/LinkSync.cpp
    Source/LinkSync.h
    Source/MainComponent.cpp
    Source/AudioSetupOverlay.cpp
    Source/AudioSetupOverlay.h
    Source/IntroOverlay.cpp
    Source/IntroOverlay.h
    Source/Look.cpp
    Source/Look.h
    Source/SlotArt.cpp
    Source/SlotArt.h
    Source/BuiltInParameter.h
    Source/BuiltIns.cpp
    Source/BuiltIns.h
    Source/NamProcessor.cpp
    Source/NamProcessor.h
    Source/Pedals/Artwork.cpp
    Source/Pedals/AutoSwell.cpp
    Source/Pedals/AutoSwell.h
    Source/Pedals/NoiseGate.cpp
    Source/Pedals/NoiseGate.h
    Source/Pedals/AlgorithmicReverb.cpp
    Source/Pedals/AlgorithmicReverb.h
    Source/Pedals/ShimmerReverb.cpp
    Source/Pedals/StudioReverb.cpp
    Source/Pedals/ShimmerReverb.h
    Source/Pedals/RainbowConsole.cpp
    Source/Pedals/SpectralFreeze.cpp
    Source/Pedals/RainbowConsole.h
    Source/Pedals/ReverbEngine.h
    Source/Pedals/AnalogDelay.cpp
    Source/Pedals/AnalogDelay.h
    Source/Pedals/DigitalDelay.cpp
    Source/Pedals/DigitalDelay.h
    Source/Pedals/InputKey.h
    Source/Pedals/Artwork.h
    Source/Pedals/BbdChorus.cpp
    Source/Pedals/BbdChorus.h
    Source/Pedals/BbdDelay.h
    Source/Pedals/CircuitModel.h
    Source/Pedals/Compander.h
    Source/Pedals/EnvelopeDetector.h
    Source/Pedals/OpAmpDistortion.cpp
    Source/Pedals/OpAmpDistortion.h
    Source/Pedals/SlewDistortion.cpp
    Source/Pedals/SlewDistortion.h
    Source/Pedals/GraphicEqualizer.cpp
    Source/Pedals/VocalStrip.cpp
    Source/Pedals/AcousticPreamp.cpp
    Source/Pedals/VocalDoubler.cpp
    Source/Pedals/LoFiVoice.cpp
    Source/Pedals/ChannelVocoder.cpp
    Source/Pedals/PitchCorrector.cpp
    Source/Pedals/VocalHarmonizer.cpp
    Source/Pedals/GraphicEqualizer.h
    Source/Pedals/VocalStrip.h
    Source/Pedals/AcousticPreamp.h
    Source/Pedals/RbjBiquad.h
    Source/Pedals/VocalDoubler.h
    Source/Pedals/LoFiVoice.h
    Source/Pedals/ChannelVocoder.h
    Source/Pedals/MidiKeyboard.h
    Source/Pedals/PitchCorrector.h
    Source/Pedals/VocalHarmonizer.h
    Source/Pedals/VoicePitch.h
    Source/Pedals/Ducker.h
    Source/Pedals/BbdFlanger.cpp
    Source/Pedals/BbdFlanger.h
    Source/Pedals/OpAmpOverdrive.cpp
    Source/Pedals/OpAmpOverdrive.h
    Source/Pedals/OtaCompressor.cpp
    Source/Pedals/OtaCompressor.h
    Source/Pedals/PedalEditor.cpp
    Source/Pedals/PedalArt.cpp
    Source/Pedals/PedalArt.h
    Source/Pedals/PedalProcessor.cpp
    Source/Pedals/PedalProcessor.h
    Source/Pedals/PitchPedal.cpp
    Source/Pedals/PitchPedal.h
    Source/Pedals/PolyOctaver.cpp
    Source/Pedals/PolyOctaver.h
    Source/Pedals/OctaveBank.h
    Source/Pedals/GrainShifter.h
    Source/Pedals/Expression.h
    Source/Pedals/StereoChorus.cpp
    Source/Pedals/StereoChorus.h
    Source/Pedals/Taper.h
    Source/Pedals/Pedals.cpp
    Source/Pedals/Pedals.h
    Source/Pedals/TransparentDrive.cpp
    Source/Pedals/TransistorFuzz.cpp
    Source/Pedals/TransistorFuzz.h
    Source/Pedals/TwoTransistorFuzz.cpp
    Source/Pedals/TwoTransistorFuzz.h
    Source/Pedals/DiscreteOpAmpDrive.cpp
    Source/Pedals/DiscreteOpAmpDrive.h
    Source/Pedals/JfetBooster.cpp
    Source/Pedals/JfetBooster.h
    Source/Pedals/InductorWah.cpp
    Source/Pedals/InductorWah.h
    Source/Pedals/JfetPhaser.cpp
    Source/Pedals/JfetPhaser.h
    Source/Pedals/OpticalVibe.cpp
    Source/Pedals/OpticalVibe.h
    Source/Pedals/VibeControl.h
    Source/Pedals/EnvelopeFilter.cpp
    Source/Pedals/EnvelopeFilter.h
    Source/Pedals/NonlinearCircuit.h
    Source/Pedals/TapeEcho.cpp
    Source/Pedals/TapeEcho.h
    Source/Pedals/TapeHysteresis.h
    Source/Pedals/TapeMachine.cpp
    Source/Pedals/TapeMachine.h
    Source/Pedals/TransparentDrive.h
    Source/Pedals/VcaCompressor.cpp
    Source/Pedals/VcaCompressor.h
    Source/Pedals/VcaTremolo.cpp
    Source/Pedals/VcaTremolo.h
    Source/PluginChooser.cpp
    Source/PluginChooser.h
    Source/PluginScanner.h
    Source/SetlistEditor.cpp
    Source/SetlistEditor.h
    Source/Recorder.h
    Source/Paths.h
    Source/UpdateChecker.h)

if(APPLE)
    target_sources(ChainRig PRIVATE Source/MacActivity.mm)   # App Nap (MacActivity.h)
endif()

target_compile_definitions(ChainRig PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=0
    JUCE_ASIO=1                       # usa le intestazioni ASIO incluse in JUCE (solo Windows)
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:ChainRig,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:ChainRig,JUCE_VERSION>")

if(CHAINRIG_LINK)
    target_link_libraries(ChainRig PRIVATE Ableton::Link)
    target_compile_definitions(ChainRig PRIVATE CHAINRIG_LINK=1)
endif()

if(WIN32 AND CHAINRIG_BLUETOOTH_MIDI)
    target_compile_definitions(ChainRig PRIVATE JUCE_USE_WINRT_MIDI=1)
endif()

juce_add_binary_data(ChainRigData SOURCES assets/buymeacoffee.png)

target_link_libraries(ChainRig
    PRIVATE
        ChainRigData
        nam_core
        juce::juce_dsp
        juce::juce_audio_utils
        juce::juce_audio_processors
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Strumento di prova dei pedali integrati (render offline e tempo per blocco), fuori dalla CI:
# cmake -B build -DCHAINRIG_PEDAL_LAB=ON && cmake --build build --target pedal_lab_render
option(CHAINRIG_PEDAL_LAB "Compila pedal_lab_render" OFF)
if(CHAINRIG_PEDAL_LAB)
    juce_add_console_app(pedal_lab_render PRODUCT_NAME "pedal_lab_render")
    target_sources(pedal_lab_render PRIVATE
        Tools/PedalLabRender.cpp
        Source/Pedals/PedalProcessor.cpp
        Source/Pedals/Artwork.cpp
        Source/Pedals/Pedals.cpp
        Source/Pedals/BbdChorus.cpp
        Source/Pedals/StereoChorus.cpp
        Source/Pedals/OpAmpDistortion.cpp
        Source/Pedals/SlewDistortion.cpp
        Source/Pedals/GraphicEqualizer.cpp
        Source/Pedals/VocalStrip.cpp
        Source/Pedals/AcousticPreamp.cpp
        Source/Pedals/VocalDoubler.cpp
        Source/Pedals/LoFiVoice.cpp
        Source/Pedals/ChannelVocoder.cpp
        Source/Pedals/PitchCorrector.cpp
        Source/Pedals/VocalHarmonizer.cpp
        Source/Pedals/BbdFlanger.cpp
        Source/Pedals/OpAmpOverdrive.cpp
        Source/Pedals/OtaCompressor.cpp
        Source/Pedals/TransparentDrive.cpp
        Source/Pedals/TransistorFuzz.cpp
        Source/Pedals/TwoTransistorFuzz.cpp
        Source/Pedals/DiscreteOpAmpDrive.cpp
        Source/Pedals/JfetBooster.cpp
        Source/Pedals/InductorWah.cpp
        Source/Pedals/JfetPhaser.cpp
        Source/Pedals/OpticalVibe.cpp
        Source/Pedals/EnvelopeFilter.cpp
        Source/Pedals/TapeEcho.cpp
        Source/Pedals/TapeMachine.cpp
        Source/Pedals/VcaTremolo.cpp
        Source/Pedals/PitchPedal.cpp
        Source/Pedals/PolyOctaver.cpp
        Source/Pedals/AutoSwell.cpp
        Source/Pedals/NoiseGate.cpp
        Source/Pedals/AlgorithmicReverb.cpp
        Source/Pedals/ShimmerReverb.cpp
        Source/Pedals/StudioReverb.cpp
        Source/Pedals/RainbowConsole.cpp
        Source/Pedals/SpectralFreeze.cpp
        Source/Pedals/AnalogDelay.cpp
        Source/Pedals/DigitalDelay.cpp
        Source/Pedals/VcaCompressor.cpp)
    target_compile_definitions(pedal_lab_render PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_AU=0
        JUCE_APPLICATION_VERSION_STRING="lab")
    target_link_libraries(pedal_lab_render
        PRIVATE
            juce::juce_audio_formats
            juce::juce_audio_processors
            juce::juce_gui_basics
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)

    # Prova del motore (due catene, uscite, preset, recupero) con una scheda audio finta:
    # CHAINRIG_TEST_HOME=/tmp/x-chainrig-engine-test CHAINRIG_NO_AUDIO_DEVICE=1 engine_test [cartella-preset]
    get_target_property(CHAINRIG_ENGINE_SOURCES ChainRig SOURCES)
    list(FILTER CHAINRIG_ENGINE_SOURCES EXCLUDE REGEX "Source/(Main|MainComponent)\\.cpp$")
    juce_add_console_app(engine_test PRODUCT_NAME "engine_test")
    target_sources(engine_test PRIVATE Tools/EngineTest.cpp ${CHAINRIG_ENGINE_SOURCES})
    target_compile_definitions(engine_test PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_AU=0
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_APPLICATION_VERSION_STRING="test")
    if(CHAINRIG_LINK)
        target_link_libraries(engine_test PRIVATE Ableton::Link)
        target_compile_definitions(engine_test PRIVATE CHAINRIG_LINK=1)
    endif()
    target_link_libraries(engine_test
        PRIVATE
            nam_core
            juce::juce_dsp
            juce::juce_audio_utils
            juce::juce_audio_processors
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)

    # La finestra di un pedale disegnata in un PNG, senza aprire l'app
    juce_add_console_app(pedal_snapshot PRODUCT_NAME "pedal_snapshot")
    target_sources(pedal_snapshot PRIVATE
        Tools/PedalSnapshot.cpp
        Source/Look.cpp
        Source/SlotArt.cpp
        Source/Pedals/Artwork.cpp
        Source/Pedals/PedalEditor.cpp
        Source/Pedals/PedalArt.cpp
        Source/Pedals/PedalProcessor.cpp
        Source/Pedals/Pedals.cpp
        Source/Pedals/BbdChorus.cpp
        Source/Pedals/StereoChorus.cpp
        Source/Pedals/OpAmpDistortion.cpp
        Source/Pedals/SlewDistortion.cpp
        Source/Pedals/GraphicEqualizer.cpp
        Source/Pedals/VocalStrip.cpp
        Source/Pedals/AcousticPreamp.cpp
        Source/Pedals/VocalDoubler.cpp
        Source/Pedals/LoFiVoice.cpp
        Source/Pedals/ChannelVocoder.cpp
        Source/Pedals/PitchCorrector.cpp
        Source/Pedals/VocalHarmonizer.cpp
        Source/Pedals/BbdFlanger.cpp
        Source/Pedals/OpAmpOverdrive.cpp
        Source/Pedals/OtaCompressor.cpp
        Source/Pedals/TransparentDrive.cpp
        Source/Pedals/TransistorFuzz.cpp
        Source/Pedals/TwoTransistorFuzz.cpp
        Source/Pedals/DiscreteOpAmpDrive.cpp
        Source/Pedals/JfetBooster.cpp
        Source/Pedals/InductorWah.cpp
        Source/Pedals/JfetPhaser.cpp
        Source/Pedals/OpticalVibe.cpp
        Source/Pedals/EnvelopeFilter.cpp
        Source/Pedals/TapeEcho.cpp
        Source/Pedals/TapeMachine.cpp
        Source/Pedals/VcaTremolo.cpp
        Source/Pedals/PitchPedal.cpp
        Source/Pedals/PolyOctaver.cpp
        Source/Pedals/AutoSwell.cpp
        Source/Pedals/NoiseGate.cpp
        Source/Pedals/AlgorithmicReverb.cpp
        Source/Pedals/ShimmerReverb.cpp
        Source/Pedals/StudioReverb.cpp
        Source/Pedals/RainbowConsole.cpp
        Source/Pedals/SpectralFreeze.cpp
        Source/Pedals/AnalogDelay.cpp
        Source/Pedals/DigitalDelay.cpp
        Source/Pedals/VcaCompressor.cpp)
    target_compile_definitions(pedal_snapshot PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_APPLICATION_VERSION_STRING="lab")
    target_link_libraries(pedal_snapshot
        PRIVATE
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)

    # Una cattura NAM offline in volt veri, per confrontarla con un pedale integrato
    juce_add_console_app(nam_render PRODUCT_NAME "nam_render")
    target_sources(nam_render PRIVATE Tools/NamRender.cpp)
    target_compile_definitions(nam_render PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(nam_render
        PRIVATE
            nam_core
            juce::juce_audio_formats
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
endif()

# I pedali integrati come plugin AU (solo macOS) e VST3, per Logic e gli altri DAW.
# cmake -B build-plugins -DCMAKE_BUILD_TYPE=Release -DCHAINRIG_PLUGINS=ON && cmake --build build-plugins --target ChainRigPlugins
# Dopo la compilazione JUCE li copia in ~/Library/Audio/Plug-Ins (Components e VST3).
option(CHAINRIG_PLUGINS "Compila i pedali integrati come plugin AU/VST3" OFF)
if(CHAINRIG_PLUGINS)
    # parti comuni a tutti i pedali (finestra, disegni, base del processore)
    set(CHAINRIG_PEDAL_COMMON_SOURCES
        Plugin/PedalPlugin.cpp
        Source/Look.cpp
        Source/SlotArt.cpp
        Source/Pedals/Artwork.cpp
        Source/Pedals/PedalEditor.cpp
        Source/Pedals/PedalArt.cpp
        Source/Pedals/PedalProcessor.cpp)

    if(APPLE)
        set(CHAINRIG_PLUGIN_FORMATS AU VST3)
    else()
        set(CHAINRIG_PLUGIN_FORMATS VST3)
    endif()

    # Il pedale è la classe in Source/Pedals/<class>.h/.cpp; code = Info::uniqueId (non cambiarlo mai:
    # i progetti dei DAW lo usano). Ogni plugin compila solo il suo pedale.
    function(chainrig_pedal_target_setup target class)
        target_sources(${target} PRIVATE ${CHAINRIG_PEDAL_COMMON_SOURCES} Source/Pedals/${class}.cpp)
        target_include_directories(${target} PRIVATE Source/Pedals)
        target_compile_definitions(${target} PRIVATE
            CHAINRIG_PEDAL_CLASS=${class}
            CHAINRIG_PEDAL_HEADER="${class}.h"
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_VST3_CAN_REPLACE_VST2=0
            JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")
    endfunction()

    set(CHAINRIG_PLUGIN_TARGETS "")
    set(CHAINRIG_PLUGIN_CLASSES "")
    # ultimo argomento facoltativo MIDI: il plugin riceve le note (AU "music effect", es. il Vocoder)
    function(chainrig_add_pedal_plugin target class code name vst3category bundle)
        set(midi_in FALSE)
        set(au_type kAudioUnitType_Effect)
        if("MIDI" IN_LIST ARGN)
            set(midi_in TRUE)
            set(au_type kAudioUnitType_MusicEffect)
        endif()
        juce_add_plugin(${target}
            PRODUCT_NAME "ChainRig ${name}"
            PLUGIN_NAME "${name}"
            COMPANY_NAME "ChainRig"
            BUNDLE_ID "com.chainrig.pedal.${bundle}"
            PLUGIN_MANUFACTURER_CODE Chrg
            PLUGIN_CODE ${code}
            FORMATS ${CHAINRIG_PLUGIN_FORMATS}
            IS_SYNTH FALSE
            NEEDS_MIDI_INPUT ${midi_in}
            NEEDS_MIDI_OUTPUT FALSE
            IS_MIDI_EFFECT FALSE
            AU_MAIN_TYPE ${au_type}
            VST3_CATEGORIES Fx ${vst3category}
            COPY_PLUGIN_AFTER_BUILD TRUE)
        chainrig_pedal_target_setup(${target} ${class})
        target_link_libraries(${target}
            PRIVATE
                juce::juce_audio_utils
                juce::juce_dsp
            PUBLIC
                juce::juce_recommended_config_flags
                juce::juce_recommended_lto_flags
                juce::juce_recommended_warning_flags)
        set(CHAINRIG_PLUGIN_TARGETS ${CHAINRIG_PLUGIN_TARGETS} ${target} PARENT_SCOPE)
        set(CHAINRIG_PLUGIN_CLASSES ${CHAINRIG_PLUGIN_CLASSES} ${class} PARENT_SCOPE)
    endfunction()

    chainrig_add_pedal_plugin(ChainRigKlone        TransparentDrive  TDR1 "Centurion Klone"    Distortion    klone)
    chainrig_add_pedal_plugin(ChainRigTubeScreamer OpAmpOverdrive    OAO1 "Tube Screamer"      Distortion    tubescreamer)
    chainrig_add_pedal_plugin(ChainRigShredMaster  OpAmpDistortion   DST1 "ShredMaster"        Distortion    shredmaster)
    chainrig_add_pedal_plugin(ChainRigRAT2         SlewDistortion    SLD1 "RAT2"               Distortion    rat2)
    chainrig_add_pedal_plugin(ChainRigBigMuff      TransistorFuzz    TFZ1 "Big Muff Pi"        Distortion    bigmuff)
    chainrig_add_pedal_plugin(ChainRigFuzzFace     TwoTransistorFuzz FFZ1 "Fuzz Face"          Distortion    fuzzface)
    chainrig_add_pedal_plugin(ChainRigBluesDriver  DiscreteOpAmpDrive BDR1 "Blues Driver"      Distortion    bluesdriver)
    chainrig_add_pedal_plugin(ChainRigEPBooster    JfetBooster       JFB1 "EP Booster"         Distortion    epbooster)
    chainrig_add_pedal_plugin(ChainRigDynaComp     OtaCompressor     OTC1 "Dyna Comp"          Dynamics      dynacomp)
    chainrig_add_pedal_plugin(ChainRigEmpressComp  VcaCompressor     VCA1 "Empress Compressor" Dynamics      empresscomp)
    chainrig_add_pedal_plugin(ChainRigSlowGear     AutoSwell         SWL1 "Slow Gear"          Dynamics      slowgear)
    chainrig_add_pedal_plugin(ChainRigNoiseGate    NoiseGate         NGT1 "Noise Gate"         Dynamics      noisegate)
    chainrig_add_pedal_plugin(ChainRigCryBaby      InductorWah       WAH1 "Cry Baby"           Filter        crybaby)
    chainrig_add_pedal_plugin(ChainRigGE7          GraphicEqualizer  GEQ1 "GE-7"               EQ            ge7)
    chainrig_add_pedal_plugin(ChainRigMuTron       EnvelopeFilter    ENV1 "Mu-Tron III"        Filter        mutron)
    chainrig_add_pedal_plugin(ChainRigSmallClone   BbdChorus         BBC1 "Small Clone"        Modulation    smallclone)
    chainrig_add_pedal_plugin(ChainRigSCFChorus    StereoChorus      SBC1 "SCF Chorus"         Modulation    scfchorus)
    chainrig_add_pedal_plugin(ChainRigM117         BbdFlanger        FLG1 "M-117 Flanger"      Modulation    m117)
    chainrig_add_pedal_plugin(ChainRigPhase90      JfetPhaser        PHS1 "Phase 90"           Modulation    phase90)
    chainrig_add_pedal_plugin(ChainRigUniVibe      OpticalVibe       VIB1 "Uni-Vibe"           Modulation    univibe)
    chainrig_add_pedal_plugin(ChainRigTR2          VcaTremolo        TRM1 "TR-2 Tremolo"       Modulation    tr2)
    chainrig_add_pedal_plugin(ChainRigWhammy       PitchPedal        PSH1 "Whammy"             "Pitch Shift" whammy)
    chainrig_add_pedal_plugin(ChainRigMicroPOG     PolyOctaver       POC1 "Micro POG"          "Pitch Shift" micropog)
    chainrig_add_pedal_plugin(ChainRigEchoplex     TapeMachine       TAP1 "Echoplex EP-3"      Delay         echoplex)
    chainrig_add_pedal_plugin(ChainRigSpaceEcho    TapeEcho          TEC1 "Space Echo RE-201"  Delay         spaceecho)
    chainrig_add_pedal_plugin(ChainRigCarbonCopy   AnalogDelay       BBD1 "Carbon Copy"        Delay         carboncopy)
    chainrig_add_pedal_plugin(ChainRigDD3          DigitalDelay      DDL1 "DD-3"               Delay         dd3)
    chainrig_add_pedal_plugin(ChainRigVocalTune    PitchCorrector    PTC1 "Vocal Tune"         "Pitch Shift" vocaltune)
    chainrig_add_pedal_plugin(ChainRigVocalDoubler VocalDoubler      DBL1 "Vocal Doubler"      Fx            vocaldoubler)
    chainrig_add_pedal_plugin(ChainRigHarmonizer   VocalHarmonizer   HRM1 "Vocal Harmonizer"   "Pitch Shift" vocalharmonizer)
    chainrig_add_pedal_plugin(ChainRigMegaphone    LoFiVoice         MGP1 "Megaphone"          Fx            megaphone)
    chainrig_add_pedal_plugin(ChainRigVocoder      ChannelVocoder    VOC1 "Vocoder"            Fx            vocoder MIDI)
    chainrig_add_pedal_plugin(ChainRigVocalStrip   VocalStrip        VOX1 "Vocal Strip"        EQ            vocalstrip)
    chainrig_add_pedal_plugin(ChainRigAcoustic     AcousticPreamp    ACP1 "Acoustic Preamp"    EQ            acousticpreamp)
    chainrig_add_pedal_plugin(ChainRigHugeSky      AlgorithmicReverb REV1 "HugeSky"            Reverb        hugesky)
    chainrig_add_pedal_plugin(ChainRigShimmer      ShimmerReverb     SHM1 "Shimmer MoonShine"  Reverb        shimmer)
    chainrig_add_pedal_plugin(ChainRigWallOfFame   StudioReverb      SRV1 "Wall of Fame"       Reverb        walloffame)
    chainrig_add_pedal_plugin(ChainRigRainbow      RainbowConsole    GLT1 "Rainbow Console"    Fx            rainbowconsole)
    chainrig_add_pedal_plugin(ChainRigSpectralFreeze SpectralFreeze  FRZ1 "Spectral Freeze"    Fx            spectralfreeze)

    # ogni pedale dell'elenco (Pedals.cpp) deve avere il suo plugin qui sopra
    file(READ Source/Pedals/Pedals.cpp CHAINRIG_PEDALS_LIST)
    string(REGEX MATCHALL "make_unique<[A-Za-z0-9_]+>" CHAINRIG_LISTED_PEDALS "${CHAINRIG_PEDALS_LIST}")
    foreach(entry ${CHAINRIG_LISTED_PEDALS})
        string(REGEX REPLACE "make_unique<([A-Za-z0-9_]+)>" "\\1" pedal_class "${entry}")
        if(NOT pedal_class IN_LIST CHAINRIG_PLUGIN_CLASSES)
            message(FATAL_ERROR "Il pedale ${pedal_class} non ha un plugin: aggiungi chainrig_add_pedal_plugin(...) in CMakeLists.txt")
        endif()
    endforeach()

    # tutti i plugin in un colpo: cmake --build build-plugins --target ChainRigPlugins
    add_custom_target(ChainRigPlugins)
    foreach(t ${CHAINRIG_PLUGIN_TARGETS})
        add_dependencies(ChainRigPlugins ${t}_VST3)
        if(APPLE)
            add_dependencies(ChainRigPlugins ${t}_AU)
        endif()
    endforeach()

    # La finestra del plugin (trim + pedale) in un PNG, senza DAW: pedal_plugin_snapshot out.png
    set(CHAINRIG_SNAPSHOT_PEDAL TransparentDrive CACHE STRING "Pedale disegnato da pedal_plugin_snapshot")
    juce_add_console_app(pedal_plugin_snapshot PRODUCT_NAME "pedal_plugin_snapshot")
    target_sources(pedal_plugin_snapshot PRIVATE Tools/PedalPluginSnapshot.cpp)
    chainrig_pedal_target_setup(pedal_plugin_snapshot ${CHAINRIG_SNAPSHOT_PEDAL})
    target_link_libraries(pedal_plugin_snapshot
        PRIVATE
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
endif()
