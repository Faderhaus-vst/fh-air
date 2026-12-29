// FH Air: Wörterbuch Englisch/Deutsch (Schlüssel, Englisch, Deutsch). Anleitung: PB Kit\I18N.md.
#include "PbI18n.h"

const pb::i18n::Table& pb::i18n::pluginStrings()
{
    static const Table table {
        // Parameter (Host und Editor)
        { "param.air",        "Air",           "Air" },
        { "param.presence",   "Presence",      "Präsenz" },
        { "param.silk",       "Silk",          "Seide" },
        { "param.airHz",      "Air Freq",      "Air-Frequenz" },
        { "param.presenceHz", "Presence Freq", "Präsenz-Frequenz" },
        { "param.smooth",     "Smooth",        "Sanft" },
        { "param.mix",        "Mix",           "Mix" },
        { "param.input",      "Input",         "Input" },
        { "param.output",     "Output",        "Output" },
        { "param.autoGain",   "Auto Gain",     "Auto Gain" },
        { "param.delta",      "Delta",         "Delta" },
        { "param.link",       "Link",          "Link" },

        // Oberfläche
        { "big.presence",     "PRESENCE",      "PRÄSENZ" },
        { "big.air",          "AIR",           "AIR" },
        { "sub.presence",     "Upper mids",    "obere Mitten" },
        { "sub.air",          "Highs",         "Höhen" },
        { "label.lift",       "LIFT",          "LIFT" },
        { "label.link",       "LINK",          "LINK" },
        { "short.presenceHz", "P · FREQ",      "P · FREQ" },
        { "short.smooth",     "SMOOTH",        "SANFT" },
        { "short.silk",       "SILK",          "SEIDE" },
        { "short.airHz",      "A · FREQ",      "A · FREQ" },
        { "short.mix",        "MIX",           "MIX" },
        { "short.output",     "OUTPUT",        "AUSGANG" },
        { "menu.userPresets", "My presets",    "Eigene Presets" },
        { "menu.language",    "Language",      "Sprache" },

        // Tooltips
        { "tip.air",        "Sheen in the highs. Drag up/down, Shift = fine, double-click = default",
                            "Glanz in den Höhen. Hoch/runter ziehen, Shift = fein, Doppelklick = Standard" },
        { "tip.presence",   "Presence in the upper mids, around P · Freq",
                            "Präsenz in den oberen Mitten, um P · Freq" },
        { "tip.lift",       "How much is being lifted right now (one bar = 1 dB). Smooth holds back loud highs",
                            "Wie viel gerade angehoben wird (eine Lamelle = 1 dB). Sanft hält laute Höhen zurück" },
        { "tip.link",       "Presence and Air move together",
                            "Präsenz und Air bewegen sich gemeinsam" },
        { "tip.preset",     "Choose a preset",
                            "Preset wählen" },
        { "tip.gear",       "Input, Auto Gain, Delta and language (also right-click on the panel)",
                            "Input, Auto Gain, Delta und Sprache (auch Rechtsklick auf die Platte)" },
        { "tip.bypass",     "On / off",
                            "Ein / aus" },
        { "tip.presenceHz", "Centre of the presence band",
                            "Mitte des Präsenz-Bands" },
        { "tip.silk",       "0 % = clean EQ lift, 100 % = adds newly generated harmonics",
                            "0 % = saubere EQ-Anhebung, 100 % = fügt neu erzeugte Obertöne hinzu" },
        { "tip.airHz",      "Where the air band starts",
                            "Wo das Air-Band beginnt" },
        { "tip.smooth",     "Quiet highs get the full lift, loud ones (S sounds, cymbals) less. 0 % = static EQ",
                            "Leise Höhen bekommen die volle Anhebung, laute (S-Laute, Becken) weniger. 0 % = statischer EQ" },
        { "tip.mix",        "How much of the added sheen is mixed in",
                            "Wie viel vom Glanz dazugemischt wird" },
        { "tip.output",     "Output level",
                            "Ausgangspegel" },

        // Preset-Kategorien
        { "cat.vocal",  "Vocals",     "Gesang" },
        { "cat.mix",    "Mix",        "Mix" },
        { "cat.master", "Mastering",  "Mastering" },
        { "cat.repair", "Repair",     "Reparieren" },

        // Werks-Presets
        { "preset.vocalSheen", "Vocal Sheen",        "Gesang mit Glanz" },
        { "preset.vocalAir",   "Airy Vocal",         "Luftiger Gesang" },
        { "preset.vocalFront", "Vocal Upfront",      "Gesang nach vorn" },
        { "preset.rapVocal",   "Rap Vocal",          "Rap-Gesang" },
        { "preset.backing",    "Soft Backings",      "Sanfte Backings" },
        { "preset.acoustic",   "Acoustic Shine",     "Akustik mit Glanz" },
        { "preset.drumBus",    "Drum Bus Sparkle",   "Funkelnder Drum-Bus" },
        { "preset.masterAir",  "Master Air",         "Luft für den Master" },
        { "preset.dull",       "Revive Dull Track",  "Dumpfe Spur beleben" },
    };
    return table;
}
