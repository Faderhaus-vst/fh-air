// Host-Test für FH Air: lädt das gebaute VST3 wie eine DAW, stellt Presence und Air auf 100 %, öffnet und schließt
// den Editor, speichert den Zustand über den Host, lädt ihn in eine NEUE Instanz (wie FL beim Rendern) und misst die
// Anhebung bei 12 kHz. Das Ziehen im Editor prüft PbAirEditorTest (im Prozess).
//
//   PbAirHostTest.exe <Pfad zur .vst3>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cstdio>

using namespace juce;

namespace
{
    int failures = 0;

    void check (bool ok, const String& what)
    {
        std::printf ("  [%s] %s\n", ok ? " OK " : "FAIL", what.toRawUTF8());
        if (! ok)
            ++failures;
    }

    AudioProcessorParameter* find (AudioPluginInstance& p, const String& name)
    {
        for (auto* prm : p.getParameters())
            if (prm->getName (64).equalsIgnoreCase (name))
                return prm;
        return nullptr;
    }

    /** Anhebung (dB) eines 12-kHz-Sinus bei -40 dBFS (leise Höhen) nach 0,5 s. */
    float gainAt12k (AudioPluginInstance& p)
    {
        constexpr double sr = 44100.0;
        constexpr int block = 512;
        p.setPlayConfigDetails (2, 2, sr, block);
        p.prepareToPlay (sr, block);
        AudioBuffer<float> buf (2, block);
        MidiBuffer midi;
        double phase = 0.0, inSum = 0.0, outSum = 0.0;
        for (int b = 0; b < 80; ++b)
        {
            for (int i = 0; i < block; ++i)
            {
                const float v = 0.01f * (float) std::sin (phase);
                phase += MathConstants<double>::twoPi * 12000.0 / sr;
                buf.setSample (0, i, v); buf.setSample (1, i, v);
                if (b >= 40) inSum += (double) v * v;
            }
            p.processBlock (buf, midi);
            if (b >= 40)
                for (int i = 0; i < block; ++i)
                    outSum += (double) buf.getSample (0, i) * buf.getSample (0, i);
        }
        p.releaseResources();
        return (float) (10.0 * std::log10 ((outSum + 1e-30) / (inSum + 1e-30)));
    }

}

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("Aufruf: PbAirHostTest <FH Air.vst3>\n");
        return 2;
    }

    ScopedJuceInitialiser_GUI gui;
    std::printf ("FH Air - Host-Test (VST3)\n\n");

    AudioPluginFormatManager formats;
    addDefaultFormatsToManager (formats);
    VST3PluginFormat vst3;
    OwnedArray<PluginDescription> found;
    vst3.findAllTypesForFile (found, String::fromUTF8 (argv[1]));
    check (! found.isEmpty(), "Plugin gefunden");
    if (found.isEmpty())
        return 1;

    String error;
    auto first = formats.createPluginInstance (*found[0], 44100.0, 512, error);
    check (first != nullptr, "Instanz angelegt " + error);
    if (first == nullptr)
        return 1;

    const float dflt = gainAt12k (*first);
    std::printf ("  [info] Standardwerte: 12 kHz %+.1f dB\n", dflt);
    if (auto* ag = find (*first, "Auto Gain"))
    {
        ag->setValueNotifyingHost (0.0f);
        std::printf ("  [info] ohne Auto Gain: 12 kHz %+.1f dB\n", gainAt12k (*first));
        if (auto* a = find (*first, "Air")) { a->setValueNotifyingHost (1.0f); std::printf ("  [info] Air 100 %% (Host): 12 kHz %+.1f dB\n", gainAt12k (*first)); a->setValueNotifyingHost (0.35f); }
        ag->setValueNotifyingHost (1.0f);
    }

    // Wie ein Host: Air und Presence auf 100 % (Gesten wie bei Automation), Editor öffnen und schließen
    auto* air = find (*first, "Air");
    auto* presence = find (*first, "Presence");
    check (air != nullptr && presence != nullptr, "Parameter Air und Presence gefunden");
    if (air == nullptr || presence == nullptr)
        return 1;
    for (auto* prm : { air, presence })
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (1.0f);
        prm->endChangeGesture();
    }
    {
        std::unique_ptr<AudioProcessorEditor> editor (first->createEditorIfNeeded());
        check (editor != nullptr, "Editor geöffnet");
        if (editor != nullptr)
        {
            editor->addToDesktop (ComponentPeer::windowHasTitleBar);
            editor->setVisible (true);
            MessageManager::getInstance()->runDispatchLoopUntil (500);
        }
    }
    MessageManager::getInstance()->runDispatchLoopUntil (200);
    check (air->getValue() > 0.99f && presence->getValue() > 0.99f,
           "nach Editor auf/zu: Air " + String (air->getValue(), 2) + ", Presence " + String (presence->getValue(), 2));
    const float live = gainAt12k (*first);
    check (live > dflt + 6.0f, "Klang in derselben Instanz: 12 kHz " + String (live, 1) + " dB");

    MemoryBlock state;
    first->getStateInformation (state);

    // Neue Instanz wie beim Rendern / Neuladen des Projekts
    auto second = formats.createPluginInstance (*found[0], 44100.0, 512, error);
    check (second != nullptr, "zweite Instanz angelegt");
    if (second == nullptr)
        return 1;
    second->setStateInformation (state.getData(), (int) state.getSize());
    MessageManager::getInstance()->runDispatchLoopUntil (100);
    auto* air2 = find (*second, "Air");
    auto* pres2 = find (*second, "Presence");
    check (air2 != nullptr && air2->getValue() > 0.99f && pres2 != nullptr && pres2->getValue() > 0.99f,
           "nach Zustand laden: Air " + String (air2 != nullptr ? air2->getValue() : -1.0f, 2)
           + ", Presence " + String (pres2 != nullptr ? pres2->getValue() : -1.0f, 2));
    const float restored = gainAt12k (*second);
    check (restored > dflt + 6.0f && std::abs (restored - live) < 1.0f,
           "Klang nach Zustand laden: 12 kHz " + String (restored, 1) + " dB (wie vorher " + String (live, 1) + ")");

    std::printf ("\n%s\n", failures == 0 ? "ALLE PRUEFUNGEN BESTANDEN" : "PRUEFUNG(EN) FEHLGESCHLAGEN");
    return failures == 0 ? 0 : 1;
}
