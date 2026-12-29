#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <vector>

/** DSP von FH Air: Exciter für Glanz in oberen Mitten (Presence) und Höhen (Air), ohne JUCE-Processor, damit der
    Test ihn direkt messen kann. Latenz 0.

    Signalweg je Kanal:
      Input-Trim -> Bänder abgreifen (Presence: Hochpass ab presenceHz, Air: Hochpass ab airHz), parallel zum Signal;
         Stärke je nach Eingangspegel (leise Spuren bekommen mehr) und breiter Pegel-Lift wie beim Vorbild
      -> pro Band: sauberer Anteil (Band selbst) und harmonischer Anteil (weich gesättigtes Band, danach wieder
         hochpassgefiltert, damit nur Obertöne oberhalb des Bands bleiben). Silk legt die Obertöne dazu.
      -> Smooth: Aufwärtskompression je Band (Prinzip des bekannten "Dolby-A-Tricks"): leise Höhen werden voll
         angehoben, laute immer weniger. Dadurch klingt es offen, ohne bei S-Lauten und Becken scharf zu werden
      -> Ergebnis = trocken + Mix * Anhebung (Delta: nur die Anhebung) -> Auto Gain (gleicht nur den Pegel unter 4 kHz aus)
         -> Output. */
class AirDsp
{
public:
    struct Settings
    {
        float air = 0.0f;            // 0..1 (Regelweg ^1,4), Stärke hängt vom Eingangspegel ab
        float presence = 0.0f;       // 0..1 (Regelweg ^1,4), Band ab presenceHz
        float silk = 0.0f;           // 0 = sauber, 1 = zusätzlich erzeugte Obertöne
        float airHz = 9000.0f;       // 4 kHz .. 20 kHz: Eckfrequenz des Air-Bands
        float presenceHz = 2900.0f;  // 1 kHz .. 8 kHz: Eckfrequenz des Presence-Bands
        float smooth = 0.3f;         // 0 = statischer EQ, 1 = bis 4 : 1 über (Gesamtpegel - 12 dB), höchstens 9 dB
        float mix = 1.0f;            // 0..1
        float inputDb = 0.0f;
        float outputDb = 0.0f;
        bool autoGain = false;       // wie das Vorbild: kein automatischer Ausgleich (der Pegel-Lift gehört zum Klang)
        bool delta = false;
    };

    /** Werte für die Oberfläche (Audio-Thread schreibt, Message-Thread liest). */
    struct Meter
    {
        std::atomic<float> smoothDb { 0.0f };       // wie viel Smooth von der Air-Anhebung gerade zurückhält (dB, <= 0)
        std::atomic<float> autoGainDb { 0.0f };     // Ausgleich durch Auto Gain (dB)
        std::atomic<float> addedDb { -120.0f };     // Pegel der Anhebung (dB)
        std::atomic<float> presenceLiftDb { 0.0f }; // aktuelle Anhebung im Presence-Band nach Smooth (dB, >= 0)
        std::atomic<float> airLiftDb { 0.0f };      // aktuelle Anhebung im Air-Band nach Smooth (dB, >= 0)
        /** Spektrum: Eingangsblöcke in einen Ring (Mono-Summe) für die Anzeige. */
        static constexpr int fifoSize = 4096;
        std::array<float, fifoSize> inFifo {}, outFifo {};
        std::atomic<int> writePos { 0 };
    };

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    /** Verarbeitet den Block an Ort und Stelle. Einstellungen werden pro Block übernommen und geglättet. */
    void process (juce::AudioBuffer<float>&, const Settings&);

    /** Statische Anhebung (dB) bei Frequenz hz für einen Eingangspegel (dBFS RMS), ohne Smooth und Sättigung. */
    static float curveDb (const Settings&, float hz, float levelDb = -12.0f);

    Meter meter;

private:
    /** Zustandsvariablen-Filter (TPT, Zavalishin), liefert Tief-, Band- und Hochpass. */
    struct Svf
    {
        float g = 0.0f, k = 1.4142f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, ic1 = 0.0f, ic2 = 0.0f;
        void set (double sr, float hz, float q);
        void reset() { ic1 = ic2 = 0.0f; }
        /** Gibt { lp, bp, hp } zurück. */
        inline void tick (float x, float& lp, float& bp, float& hp)
        {
            const float v3 = x - ic2;
            const float v1 = a1 * ic1 + a2 * v3;
            const float v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            lp = v2; bp = v1; hp = x - k * v1 - v2;
        }
    };

    struct Channel
    {
        Svf presBand, airHp1, airHp2, presPost, airPost, loudIn, loudOut, loudIn2, loudOut2;   // loud*: Tiefpass für Auto Gain
        float envAir = 0.0f, envAll = 0.0f, envWide = 0.0f;   // Hüllkurven Air-Band, Presence-Band, Gesamtsignal
        float envSrcA = 0.0f, envSrcP = 0.0f;                 // Hüllkurven der Oberton-Quellen (Silk pegelunabhängig)
        void reset();
    };

    void updateFilters (float airHz, float presenceHz);

    double sampleRate = 44100.0;
    std::vector<Channel> channels;
    float lastAirHz = -1.0f, lastPresHz = -1.0f;
    float atkA = 0.0f, relA = 0.0f, atkF = 0.0f, relF = 0.0f;
    float powIn = 1.0e-9f, powOut = 1.0e-9f, powFull = 1.0e-9f, powCoef = 0.0f;
    float levelPow = 1.0e-4f, levelCoef = 0.0f, levelAtk = 0.0f, levelOffsetDb = 0.0f;   // Eingangspegel (mittlere Leistung, 300 ms) für die pegelabhängige Stärke
    juce::SmoothedValue<float> air, presence, silk, smooth, mix, inGain { 1.0f }, outGain { 1.0f }, deltaAmt, autoGain { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> airHz { 9000.0f }, presHz { 2900.0f };
};
