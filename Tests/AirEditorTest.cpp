// Editor-Test für FH Air (im Prozess, gegen den Plugin-Code gelinkt wie EditorSnapshot): zieht Presence und Air
// per Mausereignis auf 100 %, prüft, dass der Host davon erfährt (Listener wie ein Host), speichert den Zustand
// und lädt ihn in eine neue Instanz.

#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdio>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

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

    /** Hört mit wie ein Host: zählt Gesten und merkt sich den letzten gemeldeten Wert je Parameter. */
    struct FakeHost : public AudioProcessorListener
    {
        std::map<int, float> last;
        std::map<int, int> begins, ends;
        void audioProcessorParameterChanged (AudioProcessor*, int index, float v) override { last[index] = v; }
        void audioProcessorChanged (AudioProcessor*, const ChangeDetails&) override {}
        void audioProcessorParameterChangeGestureBegin (AudioProcessor*, int index) override { ++begins[index]; }
        void audioProcessorParameterChangeGestureEnd (AudioProcessor*, int index) override { ++ends[index]; }
    };

    int indexOf (AudioProcessor& p, const String& id)
    {
        auto& ps = p.getParameters();
        for (int i = 0; i < ps.size(); ++i)
            if (auto* wid = dynamic_cast<AudioProcessorParameterWithID*> (ps[i]))
                if (wid->paramID == id)
                    return i;
        return -1;
    }

    void drag (Component& c, Point<float> from, Point<float> to, ModifierKeys mods = {})
    {
        auto source = Desktop::getInstance().getMainMouseSource();
        const auto now = Time::getCurrentTime();
        const auto ev = [&] (Point<float> p, bool dragged)
        {
            return MouseEvent (source, p, mods.withFlags (ModifierKeys::leftButtonModifier), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                               &c, &c, now, from, now, 1, dragged);
        };
        c.mouseDown (ev (from, false));
        for (int i = 1; i <= 10; ++i)
            c.mouseDrag (ev (from + (to - from) * ((float) i / 10.0f), true));
        c.mouseUp (ev (to, true));
    }

    float gainAt12k (AudioProcessor& p, int block = 512, bool offline = false)
    {
        constexpr double sr = 44100.0;
        p.setNonRealtime (offline);
        p.setPlayConfigDetails (2, 2, sr, block);
        p.prepareToPlay (sr, block);
        AudioBuffer<float> buf (2, block);
        MidiBuffer midi;
        double phase = 0.0, inSum = 0.0, outSum = 0.0;
        const int blocks = 40960 / block * 2;
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < block; ++i)
            {
                const float v = 0.01f * (float) std::sin (phase);
                phase += MathConstants<double>::twoPi * 12000.0 / sr;
                buf.setSample (0, i, v); buf.setSample (1, i, v);
                if (b >= blocks / 2) inSum += (double) v * v;
            }
            p.processBlock (buf, midi);
            if (b >= blocks / 2)
                for (int i = 0; i < block; ++i)
                    outSum += (double) buf.getSample (0, i) * buf.getSample (0, i);
        }
        p.releaseResources();
        return (float) (10.0 * std::log10 ((outSum + 1e-30) / (inSum + 1e-30)));
    }
}

int main()
{
    ScopedJuceInitialiser_GUI gui;
    std::printf ("FH Air - Editor-Test\n\n");

    std::unique_ptr<AudioProcessor> proc (createPluginFilter());
    FakeHost host;
    proc->addListener (&host);
    const float dflt = gainAt12k (*proc);

    std::unique_ptr<AudioProcessorEditor> editor (proc->createEditorAndMakeActive());
    check (editor != nullptr, "Editor angelegt");
    if (editor == nullptr)
        return 1;
    editor->setSize (800, 500);

    drag (*editor, { 190.0f, 202.0f }, { 190.0f, -100.0f });
    drag (*editor, { 610.0f, 202.0f }, { 610.0f, -100.0f });

    const int iPres = indexOf (*proc, "presence"), iAir = indexOf (*proc, "air");
    auto& ps = proc->getParameters();
    check (ps[iPres]->getValue() > 0.99f && ps[iAir]->getValue() > 0.99f,
           "Regler gezogen: Presence " + String (ps[iPres]->getValue(), 2) + ", Air " + String (ps[iAir]->getValue(), 2));
    check (host.last.count (iAir) && host.last[iAir] > 0.99f && host.last.count (iPres) && host.last[iPres] > 0.99f,
           "Host hat die Werte bekommen (Air " + String (host.last.count (iAir) ? host.last[iAir] : -1.0f, 2) + ")");
    check (host.begins[iAir] == host.ends[iAir] && host.begins[iAir] >= 1, "Gesten vollständig (Air " + String (host.begins[iAir]) + "/" + String (host.ends[iAir]) + ")");

    // Link: Presence und Air zurück, Link an, nur Air ziehen -> Presence wandert mit
    {
        const int iLink = indexOf (*proc, "link");
        ps[iLink]->setValueNotifyingHost (1.0f);
        ps[iPres]->setValueNotifyingHost (0.2f);
        ps[iAir]->setValueNotifyingHost (0.35f);
        drag (*editor, { 610.0f, 202.0f }, { 610.0f, 162.0f });   // 40 px = +0,2
        check (std::abs (ps[iAir]->getValue() - 0.55f) < 0.02f && std::abs (ps[iPres]->getValue() - 0.4f) < 0.02f,
               "Link: Air " + String (ps[iAir]->getValue(), 2) + ", Presence " + String (ps[iPres]->getValue(), 2) + " (erwartet 0,55 / 0,40)");
        check (host.begins[iPres] == host.ends[iPres], "Link: Gesten für Presence vollständig");
        ps[iLink]->setValueNotifyingHost (0.0f);
        drag (*editor, { 190.0f, 202.0f }, { 190.0f, -100.0f });
        drag (*editor, { 610.0f, 202.0f }, { 610.0f, -100.0f });
    }

    const float live = gainAt12k (*proc);
    check (live > dflt + 6.0f, "Klang: 12 kHz " + String (dflt, 1) + " -> " + String (live, 1) + " dB");

    editor = nullptr;   // Fenster schließen darf nichts zurücksetzen
    check (ps[iAir]->getValue() > 0.99f, "nach dem Schließen des Editors: Air " + String (ps[iAir]->getValue(), 2));

    MemoryBlock state;
    proc->getStateInformation (state);
    std::unique_ptr<AudioProcessor> second (createPluginFilter());
    second->setStateInformation (state.getData(), (int) state.getSize());
    auto& ps2 = second->getParameters();
    check (ps2[iAir]->getValue() > 0.99f && ps2[iPres]->getValue() > 0.99f,
           "neue Instanz mit Zustand: Air " + String (ps2[iAir]->getValue(), 2) + ", Presence " + String (ps2[iPres]->getValue(), 2));
    // Wie manche Hosts beim Rendern: Programm noch einmal setzen
    second->setCurrentProgram (second->getCurrentProgram());
    check (ps2[iAir]->getValue() > 0.99f, "nach setCurrentProgram: Air " + String (ps2[iAir]->getValue(), 2));
    const float restored = gainAt12k (*second);
    const float offline4096 = gainAt12k (*second, 4096, true);
    check (std::abs (offline4096 - live) < 0.5f, "Offline-Rendern mit 4096er Blöcken: 12 kHz " + String (offline4096, 1) + " dB");
    const float rt256 = gainAt12k (*second, 256, false);
    check (std::abs (rt256 - live) < 0.5f, "Abspielen mit 256er Blöcken: 12 kHz " + String (rt256, 1) + " dB");
    check (std::abs (restored - live) < 0.5f, "Klang der neuen Instanz: 12 kHz " + String (restored, 1) + " dB");
    // Editor in der neuen Instanz öffnen darf nichts ändern
    {
        std::unique_ptr<AudioProcessorEditor> e2 (second->createEditorAndMakeActive());
        e2 = nullptr;
        check (ps2[iAir]->getValue() > 0.99f, "Editor öffnen/schließen in neuer Instanz: Air " + String (ps2[iAir]->getValue(), 2));
    }

    proc->removeListener (&host);
    std::printf ("\n%s\n", failures == 0 ? "ALLE PRUEFUNGEN BESTANDEN" : "PRUEFUNG(EN) FEHLGESCHLAGEN");
    return failures == 0 ? 0 : 1;
}
