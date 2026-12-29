#include "AirDsp.h"
#include <complex>

namespace
{
    constexpr int subBlock = 32;          // Filter-Frequenzen werden alle 32 Samples nachgeführt

    // Klangmodell nach Messungen des Vorbilds (rosa Rauschen, steil abfallende Höhen, -19 / -12 / -6 dBFS RMS):
    //   Ausgang = Lift * (x + gP * HP_presence(x) + gA * HP_air(x))
    //   - zwei Hochpass-Bänder parallel zum trockenen Signal (Presence ab 2,9 kHz, Q 0,6; Air ab 9 kHz, Q 0,707). Unter der
    //     Eckfrequenz senken sie leicht ab, so wie beim Vorbild (bei Air allein etwa -2 dB um 4 kHz).
    //   - die Stärke hängt vom Gesamtpegel ab: leise Spuren bekommen viel mehr Glanz als laute (Aufwärtskompression,
    //     Pegel = RMS des Eingangs über 300 ms). Werte je Band unten in der Tabelle.
    //   - Regelweg: Stärke ~ Regler^1,3; der breite Pegel-Lift kommt schon bei kleinen Reglerwerten.
    constexpr float presQ = 0.6f, airQ = 0.7071f;
    constexpr float knobPower = 1.3f, liftPower = 0.25f;
    constexpr float presLift = 0.096f, airLift = 0.23f;   // breiter Pegel-Lift bei 100 % (+0,8 / +1,8 dB, zusammen +2,4)
    constexpr float interaction = 0.02f;                  // beide Regler zusammen: etwas weniger als die Summe

    // Stärke (linear) je Band über dem Eingangspegel (dBFS RMS); dazwischen in dB interpoliert, außen gehalten bzw.
    // mit der letzten Steigung weitergeführt (lauter als 0 dBFS)
    struct LevelPoint { float levelDb, presGain, airGain; };
    constexpr LevelPoint levelTable[] = { { -29.0f, 2.1f, 10.3f }, { -19.0f, 1.9f, 9.1f }, { -12.0f, 1.0f, 5.9f },
                                          { -6.0f, 0.6f, 3.15f }, { 0.0f, 0.36f, 1.68f } };

    void gainsForLevel (float levelDb, float& presG, float& airG)
    {
        constexpr int n = (int) (sizeof (levelTable) / sizeof (levelTable[0]));
        if (levelDb <= levelTable[0].levelDb) { presG = levelTable[0].presGain; airG = levelTable[0].airGain; return; }
        int i = 0;
        while (i < n - 2 && levelDb > levelTable[i + 1].levelDb)
            ++i;
        const auto& a = levelTable[i];
        const auto& b = levelTable[i + 1];
        const float t = (levelDb - a.levelDb) / (b.levelDb - a.levelDb);   // > 1 über 0 dBFS: weiterführen
        presG = a.presGain * std::pow (b.presGain / a.presGain, t);
        airG = a.airGain * std::pow (b.airGain / a.airGain, t);
    }

    constexpr float loudnessHz = 4000.0f;     // Auto Gain vergleicht nur den Pegel unterhalb davon (Lautheit, nicht die Höhen)
    constexpr float relThresholdDb = -12.0f;   // Smooth greift erst, wenn ein Band bis auf 12 dB an den Gesamtpegel herankommt
                                               // (S-Laute, Becken); normale Höhen liegen 30 dB und mehr darunter
    constexpr float maxRatio = 4.0f;           // Smooth 100 %: 4 : 1 oberhalb der Schwelle
    constexpr float maxHoldDb = 9.0f;          // Smooth hält höchstens 9 dB zurück, laute Höhen bekommen noch etwas

    float coef (double sr, double ms) { return (float) std::exp (-1.0 / (sr * ms * 0.001)); }

    /** Obertonerzeuger: gerade (x|x|) und ungerade (tanh) Anteile ohne die Grundwelle. */
    inline float harmonics (float x)
    {
        constexpr float d = 6.0f;
        const float odd = std::tanh (d * x) / d - x;      // negativ phasige ungerade Obertöne
        // gerade Obertöne (+ Gleichanteil, den der Hochpass entfernt); begrenzt, damit laute Spuren nicht übersteuern:
        // klein wie x|x|, groß nur noch linear wachsend
        const float even = 0.5f * d * x * std::abs (x) / (1.0f + d * std::abs (x));
        return 1.6f * (even - odd);
    }

    inline float knob (float v, float power) { return v <= 0.0f ? 0.0f : std::pow (juce::jmin (1.0f, v), power); }
}

void AirDsp::Svf::set (double sr, float hz, float q)
{
    const float f = juce::jlimit (10.0f, (float) (sr * 0.49), hz);
    g = (float) std::tan (juce::MathConstants<double>::pi * f / sr);
    k = 1.0f / q;
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
}

void AirDsp::Channel::reset()
{
    for (auto* f : { &presBand, &airHp1, &airHp2, &presPost, &airPost, &loudIn, &loudOut, &loudIn2, &loudOut2 })
        f->reset();
    envAir = envAll = envWide = envSrcA = envSrcP = 0.0f;
}

void AirDsp::prepare (double sr, int, int numChannels)
{
    sampleRate = sr;
    channels.assign ((size_t) juce::jmax (1, numChannels), {});
    for (auto* v : { &air, &presence, &silk, &smooth, &mix, &inGain, &outGain, &deltaAmt })
        v->reset (sr, 0.03);
    autoGain.reset (sr, 0.25);
    airHz.reset (sr, 0.05);
    presHz.reset (sr, 0.05);
    atkA = coef (sr, 1.0);  relA = coef (sr, 40.0);
    atkF = coef (sr, 5.0);  relF = coef (sr, 120.0);
    for (auto& c : channels)
    {
        c.loudIn.set (sr, loudnessHz, 0.7071f);
        c.loudOut.set (sr, loudnessHz, 0.7071f);
        c.loudIn2.set (sr, loudnessHz, 0.7071f);
        c.loudOut2.set (sr, loudnessHz, 0.7071f);
    }
    powCoef = coef (sr, 400.0);
    // Pegelerkennung: Leistung mit schneller Ansprache und langsamer Rückkehr (bei Musik mit Transienten höher als der
    // reine RMS-Wert, so wie das Vorbild auf Musik weniger anhebt als auf gleich lautem Rauschen)
    levelAtk = coef (sr, 5.0);       // 5 ms Ansprache
    levelCoef = coef (sr, 300.0);    // 300 ms Rückkehr
    levelOffsetDb = -5.0f;           // so dass rosa Rauschen wieder seinem RMS-Pegel entspricht (abgestimmt auf Messungen)
    lastAirHz = lastPresHz = -1.0f;
    reset();
}

void AirDsp::reset()
{
    for (auto& c : channels)
        c.reset();
    powIn = powOut = powFull = 1.0e-9f;
    levelPow = 1.0e-4f;   // Start wie -40 dBFS, wird in wenigen hundert ms eingeschwungen
    autoGain.setCurrentAndTargetValue (1.0f);
    meter.smoothDb = 0.0f;
    meter.autoGainDb = 0.0f;
    meter.addedDb = -120.0f;
    meter.airLiftDb = 0.0f;
    meter.presenceLiftDb = 0.0f;
}

void AirDsp::updateFilters (float aHz, float pHz)
{
    if (aHz == lastAirHz && pHz == lastPresHz)
        return;
    lastAirHz = aHz;
    lastPresHz = pHz;
    for (auto& c : channels)
    {
        c.presBand.set (sampleRate, pHz, presQ);              // Presence-Band: Hochpass ab der Presence-Frequenz
        c.presPost.set (sampleRate, pHz, 0.7071f);
        c.airHp1.set (sampleRate, aHz, airQ);                 // Air-Band: Hochpass ab der Air-Frequenz
        c.airHp2.set (sampleRate, aHz * 0.5f, 0.7071f);       // Quelle der Air-Obertöne: eine Oktave darunter
        c.airPost.set (sampleRate, aHz, 0.7071f);
    }
}

void AirDsp::process (juce::AudioBuffer<float>& buffer, const Settings& s)
{
    const int numCh = juce::jmin (buffer.getNumChannels(), (int) channels.size());
    const int n = buffer.getNumSamples();
    if (numCh == 0 || n == 0)
        return;

    air.setTargetValue (juce::jlimit (0.0f, 1.0f, s.air));
    presence.setTargetValue (juce::jlimit (0.0f, 1.0f, s.presence));
    silk.setTargetValue (juce::jlimit (0.0f, 1.0f, s.silk));
    smooth.setTargetValue (juce::jlimit (0.0f, 1.0f, s.smooth));
    mix.setTargetValue (juce::jlimit (0.0f, 1.0f, s.mix));
    inGain.setTargetValue (juce::Decibels::decibelsToGain (s.inputDb));
    outGain.setTargetValue (juce::Decibels::decibelsToGain (s.outputDb));
    deltaAmt.setTargetValue (s.delta ? 1.0f : 0.0f);
    airHz.setTargetValue (juce::jlimit (1000.0f, 20000.0f, s.airHz));
    presHz.setTargetValue (juce::jlimit (500.0f, 10000.0f, s.presenceHz));

    float minRed = 1.0f, addedPeak = 0.0f;
    double airLiftSum = 0.0, presLiftSum = 0.0;   // Anhebung ganz oben im Band (linear) über den Block, Kanal 0
    auto& fifoPos = meter.writePos;
    int pos = fifoPos.load (std::memory_order_relaxed);
    const float chNorm = 1.0f / (float) numCh;

    for (int start = 0; start < n; start += subBlock)
    {
        const int len = juce::jmin (subBlock, n - start);
        updateFilters (airHz.skip (len), presHz.skip (len));

        // Auto Gain: Ziel aus den Leistungen (nur absenken, höchstens 6 dB)
        if (s.autoGain && ! s.delta)
        {
            // Boden: 2 % der gesamten Eingangsleistung, damit ein fast leerer Bereich unter 4 kHz (reine Höhen) nicht
            // mit winzigen Resten den ganzen Ausgleich bestimmt
            const float floorPow = 0.02f * powFull + 1.0e-12f;
            autoGain.setTargetValue (juce::jlimit (0.5f, 1.0f, std::sqrt ((powIn + floorPow) / (powOut + floorPow))));
        }
        else
            autoGain.setTargetValue (1.0f);

        // Stärke der Bänder nach dem Eingangspegel (alle 32 Samples)
        float presLevelGain, airLevelGain;
        gainsForLevel (juce::Decibels::gainToDecibels (std::sqrt (levelPow), -150.0f) + levelOffsetDb, presLevelGain, airLevelGain);

        for (int i = start; i < start + len; ++i)
        {
            const float aVal = air.getNextValue(), pVal = presence.getNextValue();
            const float shared = 1.0f - interaction * aVal * pVal;
            const float aLin = airLevelGain * knob (aVal, knobPower) * shared;
            const float pLin = presLevelGain * knob (pVal, knobPower) * shared;
            const float lift = 1.0f + presLift * knob (pVal, liftPower) + airLift * knob (aVal, liftPower);
            const float sk = silk.getNextValue();
            const float sm = smooth.getNextValue();
            const float mx = mix.getNextValue();
            const float gi = inGain.getNextValue();
            const float go = outGain.getNextValue();
            const float dl = deltaAmt.getNextValue();
            const float ag = autoGain.getNextValue();

            float inSum = 0.0f, outSum = 0.0f, pIn = 0.0f, pOut = 0.0f, pFull = 0.0f;
            for (int ch = 0; ch < numCh; ++ch)
            {
                auto& c = channels[(size_t) ch];
                float* d = buffer.getWritePointer (ch);
                const float x = d[i] * gi;

                float lp, bp, hp;
                c.presBand.tick (x, lp, bp, hp);
                const float xp = hp;                                  // Presence-Band
                c.airHp1.tick (x, lp, bp, hp);
                const float xa = hp;                                  // Air-Band
                c.airHp2.tick (x, lp, bp, hp);
                const float src = hp;                                 // Quelle der Air-Obertöne

                float hA, hP;
                // Obertöne pegelunabhängig: das Band wird auf seine Hüllkurve normiert, gesättigt und wieder auf den Pegel
                // gebracht. So klingt Silk bei leisen und lauten Spuren gleich stark (nur die Form des Signals zählt).
                const auto shaped = [] (float v, float& env, float atk, float rel)
                {
                    const float a = std::abs (v);
                    env = a > env ? atk * env + (1.0f - atk) * a : rel * env + (1.0f - rel) * a;
                    const float e = env + 1.0e-9f;
                    return 0.3f * e * harmonics (0.5f * v / e);
                };
                c.airPost.tick (shaped (src, c.envSrcA, atkA, relA), lp, bp, hA);
                c.presPost.tick (shaped (xp, c.envSrcP, atkA, relA), lp, bp, hP);

                // Smooth (Prinzip des "Dolby-A-Tricks"): Aufwärtskompression je Band. Leise Höhen bekommen die volle
                // Anhebung, laute (S-Laute, Becken, schon helle Spuren) immer weniger. Smooth 0 = nur der Pegel zählt.
                const auto follow = [] (float env, float v, float atk, float rel)
                {
                    return v > env ? atk * env + (1.0f - atk) * v : rel * env + (1.0f - rel) * v;
                };
                c.envAir = follow (c.envAir, std::abs (xa), atkA, relA);
                c.envAll = follow (c.envAll, std::abs (xp), atkA, relA);
                // Schwelle relativ zum Gesamtpegel: es zählt, wie laut das Band im Verhältnis zum ganzen Signal ist
                c.envWide = follow (c.envWide, std::abs (x), atkA, relA);
                const float thresholdDb = juce::Decibels::gainToDecibels (c.envWide, -150.0f) + relThresholdDb;
                const float depth = sm * (1.0f - 1.0f / maxRatio);
                const auto hold = [&] (float env)
                {
                    const float overDb = juce::jmax (0.0f, juce::Decibels::gainToDecibels (env, -150.0f) - thresholdDb);
                    return juce::Decibels::decibelsToGain (-juce::jmin (maxHoldDb, overDb * depth));
                };
                const float gA = hold (c.envAir), gP = hold (c.envAll);
                minRed = juce::jmin (minRed, gA);
                if (ch == 0)
                {
                    airLiftSum += lift * (1.0f + aLin * gA * mx);
                    presLiftSum += lift * (1.0f + pLin * gP * mx);
                }

                // Hinzugefügt: breiter Pegel-Lift + beide Bänder (Silk legt erzeugte Obertöne dazu)
                const float bands = aLin * gA * (xa + sk * hA) + pLin * gP * (xp + sk * hP);
                const float added = (lift - 1.0f) * x + lift * bands;
                const float wet = x * (1.0f - dl) + mx * added;
                const float y = wet * ag * go;
                d[i] = y;

                addedPeak = juce::jmax (addedPeak, std::abs (mx * added));
                inSum += x; outSum += y;
                // Auto Gain: Lautheit unterhalb von loudnessHz vergleichen, damit der Glanz nicht wieder weggeregelt wird
                float b2, h2, lo, lOut;
                c.loudIn.tick (x, lo, b2, h2);
                c.loudIn2.tick (lo, lo, b2, h2);                       // zweimal: 24 dB/Oktave, Höhen zählen nicht mit
                c.loudOut.tick (x + mx * added, lOut, b2, h2);
                c.loudOut2.tick (lOut, lOut, b2, h2);
                pIn += lo * lo;
                pFull += x * x;
                pOut += lOut * lOut;
            }

            powIn = powCoef * powIn + (1.0f - powCoef) * pIn;
            powOut = powCoef * powOut + (1.0f - powCoef) * pOut;
            powFull = powCoef * powFull + (1.0f - powCoef) * pFull;
            {
                const float pNow = pFull * chNorm;
                const float c = pNow > levelPow ? levelAtk : levelCoef;
                levelPow = c * levelPow + (1.0f - c) * pNow;
            }

            meter.inFifo[(size_t) pos] = inSum * chNorm;
            meter.outFifo[(size_t) pos] = outSum * chNorm;
            pos = (pos + 1) % Meter::fifoSize;
        }
    }

    fifoPos.store (pos, std::memory_order_release);
    meter.smoothDb = juce::Decibels::gainToDecibels (minRed, -60.0f);
    meter.autoGainDb = juce::Decibels::gainToDecibels (autoGain.getCurrentValue(), -60.0f);
    meter.addedDb = juce::Decibels::gainToDecibels (addedPeak, -120.0f);
    meter.airLiftDb = juce::Decibels::gainToDecibels ((float) (airLiftSum / n));
    meter.presenceLiftDb = juce::Decibels::gainToDecibels ((float) (presLiftSum / n));
}

float AirDsp::curveDb (const Settings& s, float hz, float levelDb)
{
    using C = std::complex<double>;
    float presLevelGain, airLevelGain;
    gainsForLevel (levelDb, presLevelGain, airLevelGain);
    const double shared = 1.0 - interaction * s.air * s.presence;
    const double aLin = airLevelGain * knob (s.air, knobPower) * shared;
    const double pLin = presLevelGain * knob (s.presence, knobPower) * shared;
    const double lift = 1.0 + presLift * knob (s.presence, liftPower) + airLift * knob (s.air, liftPower);
    const auto hpAt = [hz] (double corner, double q)
    {
        const C sv (0.0, hz / juce::jmax (1.0, corner));
        return sv * sv / (sv * sv + sv / q + 1.0);
    };
    const C h = lift * (1.0 + aLin * hpAt (s.airHz, airQ) + pLin * hpAt (s.presenceHz, presQ));
    return (float) (20.0 * std::log10 (juce::jmax (1.0e-6, std::abs (h))));
}
