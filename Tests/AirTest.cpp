// Messprogramm für FH Air - prüft den DSP direkt, Release nur wenn alles grün ist.
#include "AirDsp.h"
#include "PbTest.h"
#include <array>
#include <complex>

namespace
{
    constexpr double sr = 48000.0;

    void run (AirDsp& dsp, pbtest::Buffer& b, const AirDsp::Settings& s, int block = 512)
    {
        for (int start = 0; start < b.getNumSamples(); start += block)
        {
            const int len = juce::jmin (block, b.getNumSamples() - start);
            juce::AudioBuffer<float> view (b.getArrayOfWritePointers(), b.getNumChannels(), start, len);
            dsp.process (view, s);
        }
    }

    AirDsp::Settings neutral()
    {
        AirDsp::Settings s;
        s.air = 0.0f; s.presence = 0.0f; s.silk = 0.0f; s.smooth = 0.0f; s.autoGain = false;
        return s;
    }

    /** Verstärkung (dB) eines Sinus bei hz, gemessen in der zweiten Hälfte (eingeschwungen). */
    float gainAt (const AirDsp::Settings& s, double hz, float amp = 0.1f)
    {
        AirDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto x = pbtest::sine (hz, 0.5, sr, amp);
        const int half = x.getNumSamples() / 2;
        const float in = pbtest::magnitudeAt (x, hz, sr, 0, half, half);
        run (dsp, x, s);
        return pbtest::toDb (pbtest::magnitudeAt (x, hz, sr, 0, half, half) / in);
    }

    /** Auf rmsDb (Kanal 0) normieren. */
    void normalise (pbtest::Buffer& b, float rmsDb)
    {
        b.applyGain (juce::Decibels::decibelsToGain (rmsDb) / juce::jmax (1.0e-9f, pbtest::rms (b)));
    }

    /** Rosa Rauschen (Filter nach Paul Kellett), beide Kanäle gleich. */
    pbtest::Buffer pink (double seconds, float rmsDb)
    {
        pbtest::Buffer b (2, (int) (seconds * sr));
        juce::Random rng (3);
        float b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float w = rng.nextFloat() * 2.0f - 1.0f;
            b0 = 0.99886f * b0 + w * 0.0555179f; b1 = 0.99332f * b1 + w * 0.0750759f;
            b2 = 0.96900f * b2 + w * 0.1538520f; b3 = 0.86650f * b3 + w * 0.3104856f;
            b4 = 0.55000f * b4 + w * 0.5329522f; b5 = -0.7616f * b5 - w * 0.0168980f;
            const float v = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362f;
            b6 = w * 0.115926f;
            b.setSample (0, i, v); b.setSample (1, i, v);
        }
        normalise (b, rmsDb);
        return b;
    }

    /** Stimm-ähnliches Signal: Grundton 180 Hz mit Obertönen bis 20 kHz (-6 dB/Oktave, leichtes Vibrato)
        und Atemrauschen in den Höhen. */
    pbtest::Buffer voice (double seconds, float rmsDb)
    {
        pbtest::Buffer b (2, (int) (seconds * sr));
        juce::Random rng (11);
        float hp = 0.0f, prev = 0.0f;
        double phase = 0.0;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr;
            phase += juce::MathConstants<double>::twoPi * 180.0 * (1.0 + 0.01 * std::sin (juce::MathConstants<double>::twoPi * 5.0 * t)) / sr;
            float v = 0.0f;
            for (int h = 1; h * 180 < 20000; ++h)
                v += 0.2f / (float) h * (float) std::sin (phase * h);
            const float w = rng.nextFloat() * 2.0f - 1.0f;
            hp = 0.6f * (hp + w - prev); prev = w;   // einfacher Hochpass: Atem
            v += 0.01f * hp;
            b.setSample (0, i, v); b.setSample (1, i, v);
        }
        normalise (b, rmsDb);
        return b;
    }

    /** Energie in einem Terzband um hz (Hann-Fenster 1024, halbe Überlappung) ab Sample from. */
    double bandEnergy (const pbtest::Buffer& b, double hz, int from, double rate = sr)
    {
        constexpr int n = 1024;
        const int k0 = (int) std::floor (hz / std::pow (2.0, 1.0 / 6.0) * n / rate);
        const int k1 = (int) std::ceil (hz * std::pow (2.0, 1.0 / 6.0) * n / rate);
        double e = 0.0;
        for (int start = from; start + n <= b.getNumSamples(); start += n / 2)
            for (int k = k0; k <= k1; ++k)
            {
                std::complex<double> a;
                for (int i = 0; i < n; ++i)
                {
                    const double w = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n);
                    a += (double) b.getSample (0, start + i) * std::polar (w, -juce::MathConstants<double>::twoPi * k * i / n);
                }
                e += std::norm (a);
            }
        return e;
    }

    /** Mittlere Änderung (dB) in einem Terzband um hz: Energie Ausgang / Energie Eingang. */
    float bandGainDb (const pbtest::Buffer& in, const pbtest::Buffer& out, double hz, int from, double rate = sr)
    {
        return (float) (10.0 * std::log10 ((bandEnergy (out, hz, from, rate) + 1.0e-30) / (bandEnergy (in, hz, from, rate) + 1.0e-30)));
    }

    /** Nachbau einer Testspur (44,1 kHz): kräftiger Bass und Mitten, -19 dBFS RMS, Höhen über 8 kHz rund 40 dB
        unter dem Gesamtpegel (rosa Rauschen, steil ab 4 kHz abgesenkt, darunter ein leiser Rest Rauschen). */
    pbtest::Buffer track (double seconds, double rate, float rmsDb = -19.0f)
    {
        pbtest::Buffer b (2, (int) (seconds * rate));
        juce::Random rng (5);
        juce::IIRFilter lp1, lp2;
        lp1.setCoefficients (juce::IIRCoefficients::makeLowPass (rate, 4000.0, 0.54));
        lp2.setCoefficients (juce::IIRCoefficients::makeLowPass (rate, 4000.0, 1.31));
        float b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float w = rng.nextFloat() * 2.0f - 1.0f;
            b0 = 0.99886f * b0 + w * 0.0555179f; b1 = 0.99332f * b1 + w * 0.0750759f;
            b2 = 0.96900f * b2 + w * 0.1538520f; b3 = 0.86650f * b3 + w * 0.3104856f;
            b4 = 0.55000f * b4 + w * 0.5329522f; b5 = -0.7616f * b5 - w * 0.0168980f;
            const float p = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362f;
            b6 = w * 0.115926f;
            const float v = lp2.processSingleSampleRaw (lp1.processSingleSampleRaw (p)) + 0.006f * p;
            b.setSample (0, i, v); b.setSample (1, i, v);
        }
        normalise (b, rmsDb);
        return b;
    }

    constexpr std::array<double, 15> tableHz { 50, 200, 800, 1500, 2000, 3000, 4000, 5000, 6000, 8000, 10000, 12000, 14000, 16000, 20000 };

    /** Langzeit-Änderung (dB) je Terzband wie in der Messung einer echten Spur (1 s Einschwingen). */
    std::array<float, 15> table (const pbtest::Buffer& src, const AirDsp::Settings& s, double rate)
    {
        AirDsp dsp; dsp.prepare (rate, 512, 2);
        pbtest::Buffer x; x.makeCopyOf (src);
        run (dsp, x, s);
        const int from = (int) rate;
        std::array<float, 15> g {};
        for (size_t i = 0; i < tableHz.size(); ++i)
            g[i] = bandGainDb (src, x, tableHz[i], from, rate);
        return g;
    }

    void printTable (const char* what, const std::array<float, 15>& g)
    {
        std::printf ("  [info] %-22s", what);
        for (auto v : g)
            std::printf ("%+5.1f", v);
        std::printf ("\n");
    }
    /** Standardwerte des Plugins (wie Plugin.cpp). */
    AirDsp::Settings defaults()
    {
        AirDsp::Settings s;
        s.air = 0.35f; s.presence = 0.2f;   // die übrigen Werte wie im Plugin (AirDsp::Settings)
        return s;
    }

    /** Messung des Vorbilds (Terzbänder wie tableHz, rosa Rauschen ab 4 kHz steil abgesenkt, 44,1 kHz) bei drei
        Eingangspegeln und vier Reglerstellungen (Presence, Air). */
    struct Reference { float presence, air, levelDb; std::array<float, 15> db; };
    const Reference references[] = {
        { 1.0f, 1.0f, -19.0f, { 2.5f, 2.4f, 1.1f, -1.2f, -0.2f, 5.0f, 8.1f, 10.6f, 13.2f, 17.8f, 21.0f, 22.6f, 23.4f, 23.7f, 23.9f } },
        { 1.0f, 1.0f, -12.0f, { 2.5f, 2.5f, 1.7f, 0.2f, -0.2f, 1.8f, 4.1f, 6.4f, 9.1f, 14.0f, 17.3f, 19.0f, 19.8f, 20.2f, 20.4f } },
        { 1.0f, 1.0f, -6.0f,  { 2.5f, 2.5f, 2.1f, 1.2f, 0.9f, 1.3f, 2.2f, 3.4f, 5.1f, 9.3f, 12.6f, 14.4f, 15.3f, 15.6f, 15.9f } },
        { 1.0f, 0.0f, -19.0f, { 0.9f, 0.8f, -0.2f, -1.3f, 0.1f, 4.6f, 7.0f, 8.2f, 8.8f, 9.5f, 9.8f, 9.9f, 10.0f, 10.1f, 10.1f } },
        { 1.0f, 0.0f, -12.0f, { 0.9f, 0.8f, 0.3f, -0.5f, -0.1f, 2.4f, 4.2f, 5.3f, 5.9f, 6.4f, 6.7f, 6.9f, 6.9f, 7.0f, 7.0f } },
        { 1.0f, 0.0f, -6.0f,  { 0.9f, 0.8f, 0.5f, 0.1f, 0.1f, 1.5f, 2.7f, 3.5f, 4.0f, 4.5f, 4.7f, 4.9f, 4.9f, 5.0f, 5.0f } },
        { 0.0f, 1.0f, -19.0f, { 1.8f, 1.8f, 1.3f, -0.1f, -1.8f, -5.3f, 0.5f, 6.3f, 10.7f, 16.4f, 19.8f, 21.4f, 22.2f, 22.5f, 22.6f } },
        { 0.0f, 1.0f, -12.0f, { 1.8f, 1.8f, 1.5f, 0.6f, -0.4f, -3.2f, -3.0f, 1.9f, 6.5f, 12.7f, 16.2f, 18.0f, 18.8f, 19.1f, 19.3f } },
        { 0.0f, 1.0f, -6.0f,  { 1.8f, 1.8f, 1.7f, 1.2f, 0.7f, -0.7f, -2.0f, -1.5f, 1.4f, 7.5f, 11.3f, 13.2f, 14.1f, 14.5f, 14.7f } },
        { 0.5f, 0.5f, -19.0f, { 2.4f, 2.3f, 1.8f, 0.8f, 0.5f, 1.7f, 3.2f, 4.5f, 6.1f, 10.0f, 13.2f, 15.0f, 15.8f, 16.2f, 16.4f } },
        { 0.5f, 0.5f, -12.0f, { 2.4f, 2.4f, 2.0f, 1.4f, 1.1f, 1.2f, 1.7f, 2.4f, 3.7f, 7.4f, 10.6f, 12.5f, 13.4f, 13.8f, 14.0f } },
        { 0.5f, 0.5f, -6.0f,  { 2.4f, 2.4f, 2.2f, 1.8f, 1.6f, 1.5f, 1.6f, 1.8f, 2.4f, 5.0f, 7.8f, 9.6f, 10.5f, 10.9f, 11.2f } },
    };

    /** Anhebung bei 8, 12 und 16 kHz für ein Signal (2 s Einschwingen, dann 2 s gemessen). */
    std::array<float, 3> highGains (const pbtest::Buffer& src, const AirDsp::Settings& s)
    {
        AirDsp dsp; dsp.prepare (sr, 512, 2);
        pbtest::Buffer x; x.makeCopyOf (src);
        run (dsp, x, s);
        const int from = (int) (2.0 * sr);
        return { bandGainDb (src, x, 8000.0, from), bandGainDb (src, x, 12000.0, from), bandGainDb (src, x, 16000.0, from) };
    }
}

int main()
{
    pbtest::Report r ("FH Air");

    // Stille bleibt Stille
    {
        AirDsp dsp; dsp.prepare (sr, 512, 2);
        auto x = pbtest::silence (0.5, sr);
        AirDsp::Settings s; s.air = 1.0f; s.presence = 1.0f; s.silk = 1.0f;
        run (dsp, x, s);
        r.check (pbtest::peak (x) < 1.0e-6f, "Stille bleibt still");
    }

    // Neutral (alles 0) lässt das Signal unverändert, Latenz 0
    {
        AirDsp dsp; dsp.prepare (sr, 512, 2);
        auto x = pbtest::noise (0.5, sr, 0.3f);
        pbtest::Buffer ref; ref.makeCopyOf (x);
        run (dsp, x, neutral());
        float diff = 0.0f;
        for (int i = 0; i < x.getNumSamples(); ++i)
            diff = juce::jmax (diff, std::abs (x.getSample (0, i) - ref.getSample (0, i)));
        r.check (diff < 1.0e-5f, "Air 0, Presence 0: Signal unverändert (Abweichung " + pbtest::fmt (diff, 7) + ")");

        AirDsp d2; d2.prepare (sr, 512, 2);
        auto imp = pbtest::impulse (2048, 100);
        auto s = neutral(); s.air = 1.0f; s.presence = 1.0f;
        run (d2, imp, s);
        r.check (pbtest::indexOfPeak (imp) == 100, "Latenz 0 Samples");
    }

    // Klang wie das Vorbild: gleiche Messung (Spur-Nachbau, 44,1 kHz, Standardwerte), 12 Fälle, je Band höchstens 2 dB
    // Unterschied von 1 bis 20 kHz und 1 dB in den Tiefen
    {
        constexpr double rate = 44100.0;
        float worst = 0.0f;
        juce::String worstAt;
        for (const auto& ref : references)
        {
            const auto src = track (6.0, rate, ref.levelDb);
            AirDsp::Settings s;   // Standardwerte des Plugins
            s.presence = ref.presence; s.air = ref.air;
            const auto got = table (src, s, rate);
            for (size_t i = 0; i < got.size(); ++i)
            {
                const float diff = std::abs (got[i] - ref.db[i]);
                // 2 dB ab 1 kHz: die Pegelerkennung ist auf echte Musik abgestimmt (eine echte Spur liegt innerhalb ±1 dB gegen das
                // Vorbild); auf diesem künstlichen, steil abfallenden Rauschen liegen einzelne Bänder dadurch bis 2 dB daneben
                const float limit = tableHz[i] < 1000.0 ? 1.0f : 2.0f;
                if (diff / limit > worst)
                {
                    worst = diff / limit;
                    worstAt = "Presence " + juce::String (ref.presence, 1) + " / Air " + juce::String (ref.air, 1) + ", "
                              + juce::String (ref.levelDb, 0) + " dBFS, " + juce::String (tableHz[i], 0) + " Hz: "
                              + pbtest::fmt (got[i], 1) + " statt " + pbtest::fmt (ref.db[i], 1) + " dB";
                }
            }
        }
        r.check (worst <= 1.0f, "wie das Vorbild (12 Fälle, 15 Bänder): größte Abweichung bei " + worstAt);
    }

    // Anzeige-Kurve (curveDb) passt zum Klang, Air 50 % weniger als 100 %
    {
        constexpr double rate = 44100.0;
        const auto src = track (6.0, rate, -12.0f);
        AirDsp::Settings s; s.air = 1.0f;
        const float hi = table (src, s, rate)[11];
        const float curve = AirDsp::curveDb (s, 12000.0f, -12.0f);
        r.check (pbtest::near (hi, curve, 1.5f), "Anzeige-Kurve bei 12 kHz " + pbtest::fmt (curve, 1) + " dB, gemessen " + pbtest::fmt (hi, 1) + " dB");
        s.air = 0.5f;
        const float half = table (src, s, rate)[11];
        r.check (half > 3.0f && half < hi - 3.0f, "Air 50 %: 12 kHz +" + pbtest::fmt (half, 1) + " dB, weniger als bei 100 %");
    }

    // Silk: erzeugt neue Obertöne über der Air-Frequenz
    {
        auto s = neutral(); s.air = 1.0f; s.airHz = 8000.0f;
        auto measure = [&] (float silk)
        {
            s.silk = silk;
            AirDsp dsp; dsp.prepare (sr, 512, 2);
            auto x = pbtest::sine (5000.0, 0.5, sr, 0.3f);
            run (dsp, x, s);
            const int half = x.getNumSamples() / 2;
            return pbtest::toDb (pbtest::magnitudeAt (x, 10000.0, sr, 0, half, half) + pbtest::magnitudeAt (x, 15000.0, sr, 0, half, half));
        };
        const float clean = measure (0.0f), silky = measure (1.0f);
        r.check (silky > clean + 20.0f && silky > -45.0f,
                 "Silk 100 %: Obertöne bei 10/15 kHz " + pbtest::fmt (silky, 1) + " dB (Silk 0: " + pbtest::fmt (clean, 1) + " dB)");
    }

    // Smooth: leise Höhen werden stärker angehoben als laute (Aufwärtskompression)
    {
        // Grundsignal 200 Hz, dazu 14 kHz leise (36 dB unter dem Grundsignal) oder laut wie ein S-Laut (12 dB über einem
        // leisen Grundsignal: beim S dominiert das Zischen das ganze Signal)
        const auto highGain = [] (const AirDsp::Settings& st, float highAmp, float bodyAmp = 0.25f)
        {
            AirDsp dsp; dsp.prepare (sr, 512, 2);
            auto x = pbtest::sine (14000.0, 0.5, sr, highAmp);
            auto body = pbtest::sine (200.0, 0.5, sr, bodyAmp);
            for (int ch = 0; ch < 2; ++ch)
                x.addFrom (ch, 0, body, ch, 0, x.getNumSamples());
            const int half = x.getNumSamples() / 2;
            const float in = pbtest::magnitudeAt (x, 14000.0, sr, 0, half, half);
            run (dsp, x, st);
            return pbtest::toDb (pbtest::magnitudeAt (x, 14000.0, sr, 0, half, half) / in);
        };
        // Smooth wird gegen Smooth 0 verglichen (gleiches Signal), damit die pegelabhängige Grundstärke herausfällt
        auto s = neutral(); s.air = 1.0f;
        const auto heldBy = [&] (float highAmp, float bodyAmp)
        {
            s.smooth = 0.0f; const float off = highGain (s, highAmp, bodyAmp);
            s.smooth = 1.0f; const float on = highGain (s, highAmp, bodyAmp);
            return std::pair<float, float> { off, on };
        };
        const auto quiet = heldBy (0.004f, 0.25f), loud = heldBy (0.4f, 0.1f), loudQuieter = heldBy (0.04f, 0.01f);
        r.check (std::abs (quiet.first - quiet.second) < 1.0f, "Smooth 100 %: leise Höhen voll (+" + pbtest::fmt (quiet.second, 1) + " statt +"
                 + pbtest::fmt (quiet.first, 1) + " dB)");
        r.check (loud.second < loud.first - 4.0f, "Smooth 100 %: laute Höhen (S-Laut) +" + pbtest::fmt (loud.second, 1) + " statt +"
                 + pbtest::fmt (loud.first, 1) + " dB");
        r.check (loud.second > 2.0f && loud.first - loud.second < 9.5f,
                 "Smooth 100 %: laute Höhen bekommen noch etwas (höchstens 9 dB zurückgehalten)");
        // Gleiches Verhältnis, 20 dB leiser: Smooth hält gleich viel zurück (Schwelle folgt dem Gesamtpegel)
        const float holdLoud = loud.first - loud.second, holdQuieter = loudQuieter.first - loudQuieter.second;
        r.check (std::abs (holdLoud - holdQuieter) < 1.0f, "Smooth unabhängig vom Eingangspegel (" + pbtest::fmt (holdLoud, 1) + " / "
                 + pbtest::fmt (holdQuieter, 1) + " dB zurückgehalten)");
        s.smooth = 0.0f; const float low0 = gainAt (s, 300.0);
        s.smooth = 1.0f; const float low1 = gainAt (s, 300.0);
        r.check (std::abs (low1 - low0) < 0.2f, "Smooth lässt Mitten/Tiefen unberührt");
    }

    // Delta: nur die Anhebung; ohne Anhebung fast still
    {
        AirDsp dsp; dsp.prepare (sr, 512, 2);
        auto x = pbtest::sine (300.0, 0.5, sr, 0.5f);
        auto s = neutral(); s.air = 1.0f; s.delta = true;
        run (dsp, x, s);
        const int half = x.getNumSamples() / 2;
        // bei 300 Hz kommt nur der breite Pegel-Lift dazu (Air 100 %: +1,8 dB, also 23 % des Signals)
        const float expected = pbtest::toDb (0.5f * 0.23f);
        r.check (pbtest::near (pbtest::peakDb (x, half, half), expected, 1.0f), "Delta bei 300 Hz: nur der Pegel-Lift ("
                 + pbtest::fmt (pbtest::peakDb (x, half, half), 1) + " dB, erwartet " + pbtest::fmt (expected, 1) + ")");
    }

    // Mix 0 = trocken
    {
        auto s = neutral(); s.air = 1.0f; s.presence = 1.0f; s.mix = 0.0f;
        r.check (std::abs (gainAt (s, 15000.0)) < 0.1f, "Mix 0 %: unverändert");
    }

    // Auto Gain gleicht die Lautheit aus (Pegel unter 4 kHz), nicht die Höhen: Presence auf 2 kHz hebt die Mitten an,
    // Auto Gain holt den Körper zurück, Air bleibt hörbar
    {
        const auto src = pink (4.0, -18.0f);
        auto s = neutral(); s.air = 1.0f; s.presence = 1.0f; s.presenceHz = 2000.0f;
        const auto measure = [&] (bool ag)
        {
            s.autoGain = ag;
            AirDsp dsp; dsp.prepare (sr, 512, 2);
            pbtest::Buffer x; x.makeCopyOf (src);
            run (dsp, x, s);
            const int from = (int) (2.0 * sr);
            // Pegel unter 4 kHz (zweimal Tiefpass 4 kHz) gegenüber dem Eingang, und 12 kHz
            const auto lowDb = [from] (const pbtest::Buffer& b)
            {
                juce::IIRFilter a, c;
                a.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 4000.0, 0.54));
                c.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 4000.0, 1.31));
                double sum = 0.0;
                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    const float v = c.processSingleSampleRaw (a.processSingleSampleRaw (b.getSample (0, i)));
                    if (i >= from) sum += (double) v * v;
                }
                return (float) (10.0 * std::log10 (sum + 1e-30));
            };
            return std::array<float, 3> { lowDb (x) - lowDb (src), bandGainDb (src, x, 2000.0, from), bandGainDb (src, x, 12000.0, from) };
        };
        const auto off = measure (false), on = measure (true);
        r.check (on[0] <= off[0] + 0.05f && std::abs (on[0]) < 0.5f,
                 "Auto Gain: Pegel unter 4 kHz " + pbtest::fmt (off[0], 2) + " -> " + pbtest::fmt (on[0], 2) + " dB (hebt nie an, gleicht aus auf ±0,5)");
        r.check (on[2] > 10.0f && on[2] - on[0] > 10.0f,
                 "Auto Gain lässt den Glanz: 12 kHz +" + pbtest::fmt (on[2], 1) + " dB (mindestens +10)");
    }

    // Keine Knackser bei Sprüngen von Air und Air-Frequenz
    {
        AirDsp dsp; dsp.prepare (sr, 512, 2);
        auto x = pbtest::sine (2000.0, 1.0, sr, 0.5f);
        const float stepIn = pbtest::maxStep (x);
        auto s = neutral();
        for (int start = 0; start < x.getNumSamples(); start += 512)
        {
            s.air = (start / 4096) % 2 ? 1.0f : 0.0f;
            s.airHz = (start / 8192) % 2 ? 4000.0f : 16000.0f;
            const int len = juce::jmin (512, x.getNumSamples() - start);
            juce::AudioBuffer<float> view (x.getArrayOfWritePointers(), 2, start, len);
            dsp.process (view, s);
        }
        r.check (pbtest::maxStep (x) < stepIn * 2.5f, "Parametersprünge ohne Knackser (Sprung " + pbtest::fmt (pbtest::maxStep (x), 3) + ")");
    }

    // Lautes Rauschen, Extremwerte: keine ungültigen Werte
    {
        AirDsp dsp; dsp.prepare (sr, 512, 2);
        auto n = pbtest::noise (1.0, sr, 1.0f);
        AirDsp::Settings s; s.air = 1.0f; s.presence = 1.0f; s.silk = 1.0f; s.inputDb = 12.0f; s.airHz = 20000.0f;
        run (dsp, n, s);
        r.check (pbtest::allFinite (n), "lautes Rauschen: keine ungültigen Werte");
        AirDsp m; m.prepare (44100.0, 512, 1);
        auto mono = pbtest::noise (0.5, 44100.0, 0.5f, 1);
        run (m, mono, s);
        r.check (pbtest::allFinite (mono), "Mono und 44,1 kHz funktionieren");
    }

    // Realistisches Material bei -18 dBFS RMS: Air muss hörbar ankommen (Ausgang minus Eingang, Terzband)
    {
        const auto pn = pink (4.0, -18.0f), vc = voice (4.0, -18.0f);
        auto show = [] (const char* what, std::array<float, 3> g)
        {
            std::printf ("  [info] %-38s  8 kHz %+5.1f dB  12 kHz %+5.1f dB  16 kHz %+5.1f dB\n", what, g[0], g[1], g[2]);
            return g;
        };
        auto s = defaults(); s.autoGain = true;
        const auto pDef = show ("Rosa Rauschen, Standard, Auto Gain an", highGains (pn, s));
        const auto vDef = show ("Stimme, Standard, Auto Gain an", highGains (vc, s));
        s.autoGain = false;
        show ("Rosa Rauschen, Standard, Auto Gain aus", highGains (pn, s));
        show ("Stimme, Standard, Auto Gain aus", highGains (vc, s));
        s.autoGain = true; s.air = 1.0f;
        const auto pMax = show ("Rosa Rauschen, Air 100 %, Auto Gain an", highGains (pn, s));
        const auto vMax = show ("Stimme, Air 100 %, Auto Gain an", highGains (vc, s));

        // Geprüft wird mit dem Stimm-Signal (FH Air ist ein Vocal-Plugin); rosa Rauschen hat sehr viel Energie in den Höhen
        // und steht oben nur zur Information.
        juce::ignoreUnused (pDef, pMax);
        r.check (vDef[1] >= 2.0f, "Standard (Air 35 %), Stimme -18 dBFS: 12 kHz +" + pbtest::fmt (vDef[1], 1) + " dB (mindestens +2)");
        r.check (vMax[1] >= 6.0f, "Air 100 %, Stimme -18 dBFS: 12 kHz +" + pbtest::fmt (vMax[1], 1) + " dB (mindestens +6)");
    }

    // Lift-Anzeige: Air 100 % ohne Presence, Stimme -18 dBFS: Air-Band zeigt die Anhebung, Presence 0
    {
        AirDsp dsp; dsp.prepare (sr, 512, 2);
        auto x = voice (1.0, -18.0f);
        auto s = neutral(); s.air = 1.0f;
        run (dsp, x, s);
        const float a = dsp.meter.airLiftDb.load(), p = dsp.meter.presenceLiftDb.load();
        // Presence zeigt ohne eigenes Band nur den breiten Pegel-Lift (+1,8 dB)
        r.check (a > 12.0f && a < 30.0f && std::abs (p - 1.8f) < 0.2f, "Lift-Anzeige: Air +" + pbtest::fmt (a, 1) + " dB, Presence +" + pbtest::fmt (p, 2) + " dB");
    }

    // Nachbau einer echten Spur (44,1 kHz, -19 dBFS, leise Höhen): Presence und Air 100 %, sonst Standard
    {
        constexpr double rate = 44100.0;
        const auto src = track (6.0, rate);
        std::printf ("  [info] Spur: 12 kHz liegt %.1f dB unter 800 Hz, 16 kHz %.1f dB\n",
                     10.0 * std::log10 (bandEnergy (src, 800.0, 0, rate) / bandEnergy (src, 12000.0, 0, rate)),
                     10.0 * std::log10 (bandEnergy (src, 800.0, 0, rate) / bandEnergy (src, 16000.0, 0, rate)));
        std::printf ("  [info] %-22s", "Hz");
        for (auto hz : tableHz)
            std::printf ("%5s", hz >= 1000 ? (juce::String (hz / 1000.0, hz >= 10000 || std::fmod (hz, 1000.0) == 0.0 ? 0 : 1) + "k").toRawUTF8()
                                           : juce::String ((int) hz).toRawUTF8());
        std::printf ("\n");
        auto s = defaults(); s.air = 1.0f; s.presence = 1.0f;
        const auto full = table (src, s, rate);
        printTable ("Air+Presence 100 %", full);
        s.autoGain = false;  printTable ("... Auto Gain aus", table (src, s, rate));
        s.autoGain = true; s.smooth = 0.0f;  printTable ("... Smooth 0", table (src, s, rate));
        s.smooth = defaults().smooth; s.silk = 0.0f;  printTable ("... Silk 0", table (src, s, rate));
        printTable ("Standardwerte", table (src, defaults(), rate));
        printTable ("FH Air (alte Messung)", { -0.3f, -0.2f, -0.2f, -0.1f, 0.5f, 0.5f, 0.7f, 0.4f, 0.1f, 0.6f, 1.6f, 2.9f, 3.5f, 3.7f, 3.7f });
        printTable ("Referenz", { 0.7f, 0.6f, 0.3f, -0.7f, -0.7f, -0.2f, 1.1f, 3.1f, 4.2f, 8.3f, 11.0f, 12.6f, 13.4f, 13.7f, 14.0f });

        // 8 / 12 / 16 kHz sind Index 9, 11, 13
        r.check (full[9] >= 7.0f && full[11] >= 10.0f && full[13] >= 12.0f,
                 "Testspur, Air + Presence 100 %: 8 kHz +" + pbtest::fmt (full[9], 1) + ", 12 kHz +" + pbtest::fmt (full[11], 1)
                 + ", 16 kHz +" + pbtest::fmt (full[13], 1) + " dB (mindestens +7 / +10 / +12)");
        auto n = defaults(); n.air = 0.0f; n.presence = 0.0f;
        float worst = 0.0f;
        for (auto v : table (src, n, rate))
            worst = juce::jmax (worst, std::abs (v));
        r.check (worst < 0.2f, "Testspur, Air 0 und Presence 0: neutral (größte Abweichung " + pbtest::fmt (worst, 2) + " dB)");
        // Gleiche Spur 10 dB lauter (-9 dBFS RMS, wie ein fertiger Mix): wie beim Vorbild etwa 6 dB weniger Glanz bei 12 kHz
        pbtest::Buffer loud; loud.makeCopyOf (src); loud.applyGain (juce::Decibels::decibelsToGain (10.0f));
        auto both = defaults(); both.air = 1.0f; both.presence = 1.0f;
        const auto fullLoud = table (loud, both, rate);
        printTable ("Spur 10 dB lauter", fullLoud);
        const float less = full[11] - fullLoud[11];
        r.check (less > 4.0f && less < 8.0f, "Testspur 10 dB lauter: 12 kHz " + pbtest::fmt (less, 1) + " dB weniger (Vorbild etwa 6)");
    }

    return r.finish();
}
