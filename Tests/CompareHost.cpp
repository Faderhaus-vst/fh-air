// Vergleichs-Host (nur Messung, nicht Teil der Tests): lädt ein VST3, zeigt seine Parameter mit Startwerten und misst
// den Frequenzgang (Terzbänder, Ausgang minus Eingang) auf dem Nachbau einer echten Spur bei gewählten Reglerstellungen.
//
//   PbAirCompare.exe <plugin.vst3> list
//   PbAirCompare.exe <plugin.vst3> measure "<Param A>=0.5" "<Param B>=1" ...

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <complex>
#include <cstdio>

using namespace juce;

namespace
{
    constexpr double sr = 44100.0;
    const double bands[] = { 50, 100, 200, 400, 800, 1000, 1500, 2000, 3000, 4000, 5000, 6000, 8000, 10000, 12000, 14000, 16000, 18000, 20000 };

    float floorAmt = 0.006f, rmsDb = -19.0f;

    AudioBuffer<float> track (double seconds)
    {
        AudioBuffer<float> b (2, (int) (seconds * sr));
        Random rng (5);
        IIRFilter lp1, lp2;
        lp1.setCoefficients (IIRCoefficients::makeLowPass (sr, 4000.0, 0.54));
        lp2.setCoefficients (IIRCoefficients::makeLowPass (sr, 4000.0, 1.31));
        float b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
        double sum = 0.0;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float w = rng.nextFloat() * 2.0f - 1.0f;
            b0 = 0.99886f * b0 + w * 0.0555179f; b1 = 0.99332f * b1 + w * 0.0750759f;
            b2 = 0.96900f * b2 + w * 0.1538520f; b3 = 0.86650f * b3 + w * 0.3104856f;
            b4 = 0.55000f * b4 + w * 0.5329522f; b5 = -0.7616f * b5 - w * 0.0168980f;
            const float p = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362f;
            b6 = w * 0.115926f;
            const float v = lp2.processSingleSampleRaw (lp1.processSingleSampleRaw (p)) + floorAmt * p;
            b.setSample (0, i, v); b.setSample (1, i, v);
            sum += (double) v * v;
        }
        b.applyGain ((float) (Decibels::decibelsToGain ((double) rmsDb) / std::sqrt (sum / b.getNumSamples())));
        return b;
    }

    double bandEnergy (const AudioBuffer<float>& b, double hz, int from)
    {
        constexpr int n = 2048;
        const int k0 = (int) std::floor (hz / std::pow (2.0, 1.0 / 6.0) * n / sr);
        const int k1 = (int) std::ceil (hz * std::pow (2.0, 1.0 / 6.0) * n / sr);
        double e = 0.0;
        for (int start = from; start + n <= b.getNumSamples(); start += n / 2)
            for (int k = k0; k <= k1; ++k)
            {
                std::complex<double> a;
                for (int i = 0; i < n; ++i)
                {
                    const double w = 0.5 - 0.5 * std::cos (MathConstants<double>::twoPi * i / n);
                    a += (double) b.getSample (0, start + i) * std::polar (w, -MathConstants<double>::twoPi * k * i / n);
                }
                e += std::norm (a);
            }
        return e;
    }


    /** Welch-Spektrum (Kanal 0+1 gemittelt) in Terzbändern: Energie je Band. */
    std::vector<double> bandSpectrum (const AudioBuffer<float>& b, double rate, const std::vector<double>& hzList)
    {
        constexpr int order = 13, n = 1 << order;
        dsp::FFT fft (order);
        std::vector<float> work ((size_t) n * 2);
        std::vector<double> power ((size_t) n / 2 + 1, 0.0);
        for (int ch = 0; ch < jmin (2, b.getNumChannels()); ++ch)
            for (int start = 0; start + n <= b.getNumSamples(); start += n / 2)
            {
                std::fill (work.begin(), work.end(), 0.0f);
                for (int i = 0; i < n; ++i)
                    work[(size_t) i] = b.getSample (ch, start + i) * (float) (0.5 - 0.5 * std::cos (MathConstants<double>::twoPi * i / n));
                fft.performFrequencyOnlyForwardTransform (work.data());
                for (int k = 0; k <= n / 2; ++k)
                    power[(size_t) k] += (double) work[(size_t) k] * work[(size_t) k];
            }
        std::vector<double> out;
        for (auto hz : hzList)
        {
            const int k0 = (int) std::floor (hz / std::pow (2.0, 1.0 / 6.0) * n / rate);
            const int k1 = (int) std::ceil (hz * std::pow (2.0, 1.0 / 6.0) * n / rate);
            double e = 0.0;
            for (int k = jmax (1, k0); k <= jmin (n / 2, k1); ++k) e += power[(size_t) k];
            out.push_back (e);
        }
        return out;
    }

    bool readWav (const File& f, AudioBuffer<float>& b, double& rate)
    {
        WavAudioFormat wav;
        std::unique_ptr<AudioFormatReader> r (wav.createReaderFor (f.createInputStream().release(), true));
        if (r == nullptr) return false;
        rate = r->sampleRate;
        b.setSize (2, (int) r->lengthInSamples);
        r->read (&b, 0, (int) r->lengthInSamples, 0, true, true);
        return true;
    }

    int cutMode (char** argv)
    {
        // cut <in.wav> <out.wav> <start s> <länge s>
        AudioBuffer<float> b; double rate;
        if (! readWav (File (String::fromUTF8 (argv[2])), b, rate)) return 1;
        const int s0 = (int) (String (argv[4]).getDoubleValue() * rate), len = jmin (b.getNumSamples() - s0, (int) (String (argv[5]).getDoubleValue() * rate));
        AudioBuffer<float> part (2, len);
        for (int ch = 0; ch < 2; ++ch) part.copyFrom (ch, 0, b, ch, s0, len);
        File of (String::fromUTF8 (argv[3])); of.deleteFile();
        WavAudioFormat wav;
        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (of), rate, 2, 24, {}, 0));
        return w != nullptr && w->writeFromAudioSampleBuffer (part, 0, len) ? 0 : 1;
    }
    int cmpMode (int argc, char** argv)
    {
        // cmp <ohne.wav> <a.wav> <b.wav>: zeigt a-ohne, b-ohne, a-b
        AudioBuffer<float> dry, a, b; double r1, r2, r3;
        if (argc < 5 || ! readWav (File (String::fromUTF8 (argv[2])), dry, r1) || ! readWav (File (String::fromUTF8 (argv[3])), a, r2)
            || ! readWav (File (String::fromUTF8 (argv[4])), b, r3)) { std::printf ("WAV nicht lesbar\n"); return 1; }
        const std::vector<double> hz { 100, 200, 400, 800, 1000, 1500, 2000, 2500, 3000, 3500, 4000, 5000, 6000, 7000, 8000, 10000, 12000, 14000, 16000, 18000 };
        const auto sd = bandSpectrum (dry, r1, hz), sa = bandSpectrum (a, r1, hz), sb = bandSpectrum (b, r1, hz);
        std::printf ("  %-10s", "Hz"); for (auto h : hz) std::printf ("%6g", h >= 1000 ? h / 1000 : h);
        std::printf ("\n  %-10s", "A-Ohne"); for (size_t i = 0; i < hz.size(); ++i) std::printf ("%+6.1f", 10 * std::log10 (sa[i] / sd[i]));
        std::printf ("\n  %-10s", "B-Ohne"); for (size_t i = 0; i < hz.size(); ++i) std::printf ("%+6.1f", 10 * std::log10 (sb[i] / sd[i]));
        std::printf ("\n  %-10s", "A-B"); for (size_t i = 0; i < hz.size(); ++i) std::printf ("%+6.1f", 10 * std::log10 (sa[i] / sb[i]));
        double rms = 0; for (int i = 0; i < dry.getNumSamples(); ++i) rms += (double) dry.getSample (0, i) * dry.getSample (0, i);
        std::printf ("\n  Ohne: %d Samples, %.0f Hz, RMS %.1f dBFS\n", dry.getNumSamples(), r1, 10 * std::log10 (rms / dry.getNumSamples()));
        return 0;
    }
    int fileMode (AudioPluginInstance& p, int argc, char** argv)
    {
        // file <ohne.wav> <referenz.wav> <ausgabe.wav> [Param=Wert ...]
        AudioBuffer<float> dry, ref; double rate = 44100.0, rate2 = 44100.0;
        if (! readWav (File (String::fromUTF8 (argv[3])), dry, rate) || ! readWav (File (String::fromUTF8 (argv[4])), ref, rate2))
        { std::printf ("WAV nicht lesbar\n"); return 1; }
        for (int i = 6; i < argc; ++i)
        {
            const auto arg = String::fromUTF8 (argv[i]);
            const auto name = arg.upToFirstOccurrenceOf ("=", false, false), val = arg.fromFirstOccurrenceOf ("=", false, false);
            for (auto* prm : p.getParameters())
                if (prm->getName (64).equalsIgnoreCase (name))
                { prm->beginChangeGesture(); prm->setValueNotifyingHost (val.getFloatValue()); prm->endChangeGesture(); }
        }
        constexpr int block = 4096;   // wie FL beim Rendern
        p.setNonRealtime (true);
        p.setPlayConfigDetails (2, 2, rate, block);
        p.prepareToPlay (rate, block);
        AudioBuffer<float> out (dry);
        MidiBuffer midi;
        for (int s = 0; s < out.getNumSamples(); s += block)
        {
            const int len = jmin (block, out.getNumSamples() - s);
            AudioBuffer<float> view (out.getArrayOfWritePointers(), 2, s, len);
            p.processBlock (view, midi);
        }
        p.releaseResources();
        {
            File of (String::fromUTF8 (argv[5]));
            of.deleteFile();
            WavAudioFormat wav;
            std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (of), rate, 2, 24, {}, 0));
            if (w != nullptr) w->writeFromAudioSampleBuffer (out, 0, out.getNumSamples());
        }
        const std::vector<double> hz { 100, 200, 400, 800, 1000, 1500, 2000, 2500, 3000, 3500, 4000, 5000, 6000, 7000, 8000, 10000, 12000, 14000, 16000, 18000 };
        const auto sDry = bandSpectrum (dry, rate, hz), sRef = bandSpectrum (ref, rate, hz), sOut = bandSpectrum (out, rate, hz);
        std::printf ("  %-12s", "Hz");
        for (auto h : hz) std::printf ("%6g", h >= 1000 ? h / 1000 : h);
        std::printf ("\n  %-12s", "Vorbild");
        for (size_t i = 0; i < hz.size(); ++i) std::printf ("%+6.1f", 10 * std::log10 (sRef[i] / sDry[i]));
        std::printf ("\n  %-12s", "FH Air");
        for (size_t i = 0; i < hz.size(); ++i) std::printf ("%+6.1f", 10 * std::log10 (sOut[i] / sDry[i]));
        std::printf ("\n  %-12s", "FH - Vorbild");
        double worst = 0.0;
        for (size_t i = 0; i < hz.size(); ++i)
        {
            const double d = 10 * std::log10 (sOut[i] / sRef[i]);
            worst = jmax (worst, std::abs (d));
            std::printf ("%+6.1f", d);
        }
        std::printf ("\n  größte Abweichung %.1f dB\n", worst);
        return 0;
    }
    /** Verzögerung (Samples) über Kreuzkorrelation, damit Latenz die Messung nicht stört. */
    int findDelay (const AudioBuffer<float>& a, const AudioBuffer<float>& b)
    {
        int best = 0; double bestV = -1e30;
        for (int d = 0; d < 4096; ++d)
        {
            double s = 0.0;
            for (int i = 44100; i < 44100 + 8192; ++i)
                s += (double) a.getSample (0, i) * b.getSample (0, i + d);
            if (s > bestV) { bestV = s; best = d; }
        }
        return best;
    }
}

int main (int argc, char** argv)
{
    if (argc < 3)
        return 2;
    if (String (argv[1]) == "cut" && argc >= 6)
    {
        ScopedJuceInitialiser_GUI g1;
        return cutMode (argv);
    }
    if (String (argv[1]) == "cmp")
    {
        ScopedJuceInitialiser_GUI g0;
        return cmpMode (argc, argv);
    }
    ScopedJuceInitialiser_GUI gui;
    AudioPluginFormatManager formats;
    addDefaultFormatsToManager (formats);
    VST3PluginFormat vst3;
    OwnedArray<PluginDescription> found;
    vst3.findAllTypesForFile (found, String::fromUTF8 (argv[1]));
    if (found.isEmpty()) { std::printf ("nicht gefunden\n"); return 1; }
    String error;
    auto p = formats.createPluginInstance (*found[0], sr, 512, error);
    if (p == nullptr) { std::printf ("Fehler: %s\n", error.toRawUTF8()); return 1; }

    if (String (argv[2]) == "file")
        return fileMode (*p, argc, argv);

    if (String (argv[2]) == "list")
    {
        for (auto* prm : p->getParameters())
            std::printf ("  %-28s Wert %.3f  Standard %.3f  (%s)\n", prm->getName (64).toRawUTF8(), prm->getValue(),
                         prm->getDefaultValue(), prm->getCurrentValueAsText().toRawUTF8());
        std::printf ("  Latenz %d Samples\n", p->getLatencySamples());
        return 0;
    }

    for (int i = 3; i < argc; ++i)
    {
        const auto arg = String::fromUTF8 (argv[i]);
        const auto name = arg.upToFirstOccurrenceOf ("=", false, false), val = arg.fromFirstOccurrenceOf ("=", false, false);
        if (name == "floor") floorAmt = val.getFloatValue();
        if (name == "rms") rmsDb = val.getFloatValue();
        for (auto* prm : p->getParameters())
            if (prm->getName (64).equalsIgnoreCase (name))
            {
                prm->beginChangeGesture(); prm->setValueNotifyingHost (val.getFloatValue()); prm->endChangeGesture();
            }
    }

    const auto src = track (8.0);
    AudioBuffer<float> out (src);
    p->setPlayConfigDetails (2, 2, sr, 512);
    p->prepareToPlay (sr, 512);
    MidiBuffer midi;
    for (int s = 0; s < out.getNumSamples(); s += 512)
    {
        const int len = jmin (512, out.getNumSamples() - s);
        AudioBuffer<float> view (out.getArrayOfWritePointers(), 2, s, len);
        p->processBlock (view, midi);
    }
    p->releaseResources();
    const int d = findDelay (src, out);
    AudioBuffer<float> aligned (2, out.getNumSamples() - d);
    for (int ch = 0; ch < 2; ++ch)
        aligned.copyFrom (ch, 0, out, ch, d, aligned.getNumSamples());
    const int from = (int) (2 * sr);
    std::printf ("  Latenz gemessen %d |", d);
    for (auto hz : bands)
        std::printf (" %g:%+.1f", hz, 10.0 * std::log10 ((bandEnergy (aligned, hz, from) + 1e-30) / (bandEnergy (src, hz, from) + 1e-30)));
    std::printf ("\n");
    return 0;
}
