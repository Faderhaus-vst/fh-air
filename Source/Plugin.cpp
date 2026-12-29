#include "PbPlugin.h"
#include "AirDsp.h"
#include "AirEditor.h"

using namespace juce;

/** FH Air: Exciter für Glanz in oberen Mitten (Presence) und Höhen (Air). Pegelabhängig (Smooth): leise Höhen
    werden voll angehoben, laute kaum. Silk mischt erzeugte Obertöne dazu. Latenz 0. */
class AirProcessor : public pb::Processor
{
public:
    AirProcessor() : pb::Processor (createLayout())
    {
        const auto raw = [this] (const String& id) { return params.getRawParameterValue (id); };
        air = raw ("air"); presence = raw ("presence"); silk = raw ("silk"); airHz = raw ("airHz");
        presenceHz = raw ("presenceHz"); smooth = raw ("smooth"); mix = raw ("mix"); input = raw ("input");
        output = raw ("output"); autoGain = raw ("autoGain"); delta = raw ("delta");
       #if AIR_LOG
        airLog ("instance created");
        logTimer.owner = this;
        logTimer.startTimer (500);
       #endif
    }

   #if AIR_LOG
    // Nur im Test-Build: Protokoll in Dokumente\Faderhaus\FH Air (test) Log.txt, um zu sehen, was der Host tut
    ~AirProcessor() override { logTimer.stopTimer(); airLog ("instance deleted"); }

    void airLog (const String& what)
    {
        static const File file = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Faderhaus").getChildFile ("FH Air (test) Log.txt");
        file.getParentDirectory().createDirectory();
        file.appendText (Time::getCurrentTime().toString (true, true, true, true) + "  #" + String::toHexString ((pointer_sized_int) this).getLastCharacters (4)
                         + "  " + what + "  [air " + String (air->load(), 2) + ", presence " + String (presence->load(), 2)
                         + ", offline " + String (isNonRealtime() ? "yes" : "no") + "]\n");
    }

    void setStateInformation (const void* data, int size) override
    {
        airLog ("setStateInformation before (" + String (size) + " bytes)");
        pb::Processor::setStateInformation (data, size);
        airLog ("setStateInformation after");
    }

    void getStateInformation (MemoryBlock& dest) override
    {
        pb::Processor::getStateInformation (dest);
        airLog ("getStateInformation");
    }

    void setCurrentProgram (int index) override
    {
        airLog ("setCurrentProgram " + String (index) + " before (current " + String (getCurrentProgram()) + ")");
        pb::Processor::setCurrentProgram (index);
        airLog ("setCurrentProgram after");
    }

    void prepareToPlay (double sr, int block) override
    {
        pb::Processor::prepareToPlay (sr, block);
        airLog ("prepareToPlay " + String (sr) + " Hz, " + String (block));
    }

    struct LogTimer : public Timer
    {
        AirProcessor* owner = nullptr;
        float lastAir = -1.0f, lastPres = -1.0f; bool lastOffline = false;
        void timerCallback() override
        {
            const float a = owner->air->load(), p = owner->presence->load();
            if (a != lastAir || p != lastPres || owner->isNonRealtime() != lastOffline)
            {
                lastAir = a; lastPres = p; lastOffline = owner->isNonRealtime();
                owner->airLog ("values changed, blocks so far " + String (owner->blocks.load()));
            }
        }
    } logTimer;
    std::atomic<int> blocks { 0 };
   #endif

    // Reihenfolge und IDs nie ändern (gespeicherte Projekte); neue Parameter nur hinten anhängen.
    static pb::Layout createLayout()
    {
        pb::Layout layout;
        layout.add (pb::percentParam ("air", "param.air", 0.0f));
        layout.add (pb::percentParam ("presence", "param.presence", 0.0f));
        layout.add (pb::percentParam ("silk", "param.silk", 0.0f));
        layout.add (pb::hzParam ("airHz", "param.airHz", 4000.0f, 20000.0f, 9000.0f));
        layout.add (pb::hzParam ("presenceHz", "param.presenceHz", 1000.0f, 8000.0f, 2900.0f));
        layout.add (pb::percentParam ("smooth", "param.smooth", 0.3f));
        layout.add (pb::percentParam ("mix", "param.mix", 1.0f));
        layout.add (pb::dbParam ("input", "param.input", -12.0f, 12.0f, 0.0f));
        layout.add (pb::dbParam ("output", "param.output", -12.0f, 12.0f, 0.0f));
        layout.add (pb::boolParam ("autoGain", "param.autoGain", false));
        layout.add (pb::boolParam ("delta", "param.delta", false));
        layout.add (pb::boolParam ("link", "param.link", false));   // Presence und Air gemeinsam bewegen (nur Oberfläche)
        return layout;
    }

    StringArray getEditorParameters() const override { return {}; }   // eigener Editor (createEditor)

    Colour getPluginColour() const override { return airui::airColour(); }

    // Werks-Presets: nur Abweichungen vom Standard (Air 0 %, Presence 0 % = neutral wie das Vorbild beim Start, Silk 0 %,
    // Air 9 kHz, Presence 2,9 kHz, Smooth 30 %, Mix 100 %, Auto Gain aus, Link aus)
    std::vector<pb::Preset> getFactoryPresets() const override
    {
        return {
            { "cat.vocal",  "preset.vocalSheen",   { { "air", 45 }, { "presence", 25 }, { "airHz", 9500 } } },
            { "cat.vocal",  "preset.vocalAir",     { { "air", 65 }, { "presence", 10 }, { "airHz", 11500 }, { "smooth", 75 } } },
            { "cat.vocal",  "preset.vocalFront",   { { "air", 30 }, { "presence", 55 }, { "presenceHz", 2500 } } },
            { "cat.vocal",  "preset.rapVocal",     { { "air", 40 }, { "presence", 45 }, { "silk", 50 }, { "presenceHz", 3300 } } },
            { "cat.vocal",  "preset.backing",      { { "air", 55 }, { "presence", 0 }, { "smooth", 85 }, { "mix", 70 } } },
            { "cat.mix",    "preset.acoustic",     { { "air", 40 }, { "presence", 30 }, { "silk", 15 } } },
            { "cat.mix",    "preset.drumBus",      { { "air", 35 }, { "presence", 20 }, { "silk", 55 }, { "smooth", 40 } } },
            { "cat.master", "preset.masterAir",    { { "air", 25 }, { "presence", 10 }, { "airHz", 11000 }, { "smooth", 70 } } },
            { "cat.repair", "preset.dull",         { { "air", 75 }, { "presence", 40 }, { "silk", 60 }, { "airHz", 7000 } } },
        };
    }

    AudioProcessorEditor* createEditor() override
    {
        if (SystemStats::getEnvironmentVariable ("PB_DEMO", {}) == "1")
            loadDemo();
        return new airui::Editor (*this, dsp.meter);
    }

    void prepareDsp (double newSampleRate, int maxBlockSize, int numChannels) override
    {
        dsp.prepare (newSampleRate, maxBlockSize, numChannels);
    }

    void resetDsp() override { dsp.reset(); }

    void processDsp (AudioBuffer<float>& buffer) override
    {
       #if AIR_LOG
        blocks.fetch_add (1, std::memory_order_relaxed);
       #endif
        dsp.process (buffer, settings());
    }

private:
    AirDsp::Settings settings() const
    {
        AirDsp::Settings s;
        s.air = air->load();
        s.presence = presence->load();
        s.silk = silk->load();
        s.airHz = airHz->load();
        s.presenceHz = presenceHz->load();
        s.smooth = smooth->load();
        s.mix = mix->load();
        s.inputDb = input->load();
        s.outputDb = output->load();
        s.autoGain = autoGain->load() > 0.5f;
        s.delta = delta->load() > 0.5f;
        return s;
    }

    /** Editor-Bild ohne Host: eine dumpfe "Stimme" (Grundton + Formanten + leises Rauschen) durch den DSP. */
    void loadDemo()
    {
        const double sr = 48000.0;
        dsp.prepare (sr, 1024, 2);
        Random rng (7);
        float lp = 0.0f;
        AudioBuffer<float> buffer (2, 1024);
        const auto s = settings();
        for (int round = 0; round < 60; ++round)
        {
            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                const double t = (round * buffer.getNumSamples() + i) / sr;
                float v = 0.0f;
                for (int h = 1; h <= 24; ++h)
                    v += 0.12f / (float) h * (float) std::sin (MathConstants<double>::twoPi * 180.0 * h * t);
                const float white = rng.nextFloat() * 2.0f - 1.0f;
                lp += 0.35f * (white - lp);
                v += 0.012f * lp;
                buffer.setSample (0, i, v);
                buffer.setSample (1, i, 0.98f * v);
            }
            dsp.process (buffer, s);
        }
    }

    std::atomic<float>* air = nullptr, *presence = nullptr, *silk = nullptr, *airHz = nullptr, *presenceHz = nullptr,
                       *smooth = nullptr, *mix = nullptr, *input = nullptr, *output = nullptr, *autoGain = nullptr, *delta = nullptr;
    AirDsp dsp;
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AirProcessor(); }
