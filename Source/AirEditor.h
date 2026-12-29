#pragma once

// FH Air im eigenen Look (unabhängig von der Profi-Linie). Entwurf: Zeichenfläche "FH Air – Entwurf", Board
// "Version 3 · eigener Look" (800 x 500, frei skalierbar mit festem Seitenverhältnis 8:5, ein Look für hell und dunkel).
//
//   Frontplatte   hell wie ein Studiogerät, feine waagerechte Linien, vier Schrauben
//   Kopf          "AIR" (Syne), "BY FADERHAUS", Zahnrad (Input, Auto Gain, Delta, Sprache), Preset-Auswahl, Bypass
//   Mitte         zwei Rändelregler mit Skala 0..10: Presence (obere Mitten) und Air (Höhen); dazwischen die Luftsäule
//                 (12 Lamellen = 12 dB aktuelle Anhebung) und der LINK-Schalter (Presence und Air bewegen sich gemeinsam)
//   Leiste        P · Freq, Smooth, Silk, A · Freq, Mix, Output
//
// Alles wird in Entwurfskoordinaten (800 x 500) gezeichnet und mit der Fenstergröße skaliert. Rechtsklick auf die
// Platte öffnet dasselbe Menü wie das Zahnrad. Regler: senkrecht ziehen, Shift = fein, Doppelklick = Standard, Mausrad.

#include "PbPlugin.h"
#include "PbI18n.h"
#include "FhPro.h"   // nur das Zahlenformat (pb::pro::fmt), nicht der Look
#include "AirDsp.h"
#include "AirFonts.h"
#include "DesignFonts.h"
#include <array>

namespace airui
{
    /** Kennfarbe von FH Air (Kennstreifen im Host, Faderhaus-App): warmes Orange der Frontplatte. */
    inline juce::Colour airColour() { return juce::Colour (0xfff0a93a); }

    namespace col
    {
        inline const juce::Colour ink { 0xff2a2622 }, faint { 0xff8a7e6c }, valueText { 0xffb5701a },
                                  orange { 0xfff0a93a }, orangeDeep { 0xffe08e1e }, hot { 0xffffd27a },
                                  barLabel { 0xff9c927f }, barValue { 0xfff3eee4 }, pointer { 0xffede6d8 };
    }

    //==============================================================================
    /** Schriften: Syne (Titel, Reglernamen) und Source Sans 3 (Rest), beide variabel, eingebettet. */
    class Fonts : public juce::DeletedAtShutdown
    {
    public:
        ~Fonts() override { instance = nullptr; }

        static Fonts& get()
        {
            if (instance == nullptr)
                instance = new Fonts();
            return *instance;
        }

        juce::Font syne (float px, int weight, float tracking = 0.0f)  { return make (syneBase, syneW, px, weight, tracking); }
        juce::Font sans (float px, int weight, float tracking = 0.0f)  { return make (sansBase, sansW, px, weight, tracking); }

    private:
        Fonts()
        {
            syneBase = juce::Typeface::createSystemTypefaceFor (AirFonts::Syne_ttf, (size_t) AirFonts::Syne_ttfSize);
            sansBase = juce::Typeface::createSystemTypefaceFor (DesignFonts::SourceSans3VFUpright_ttf,
                                                                (size_t) DesignFonts::SourceSans3VFUpright_ttfSize);
        }

        using Cache = std::map<int, juce::Typeface::Ptr>;

        static juce::Font make (juce::Typeface::Ptr base, Cache& cache, float px, int weight, float tracking)
        {
            auto& t = cache[weight];
            if (t == nullptr && base != nullptr)
            {
                const juce::FontVariableSetting setting { "wght", (float) weight };
                t = base->cloneWithVariableSettings (juce::Span<const juce::FontVariableSetting> (&setting, 1));
                if (t == nullptr)
                    t = base;
            }
            auto options = t != nullptr ? juce::FontOptions (t) : juce::FontOptions();
            return juce::Font (options.withPointHeight (px).withKerningFactor (tracking));
        }

        static inline Fonts* instance = nullptr;
        juce::Typeface::Ptr syneBase, sansBase;
        Cache syneW, sansW;
    };

    /** Punkt auf dem Kreis: Winkel in Grad, 0 = oben, im Uhrzeigersinn (wie im Entwurf). */
    inline juce::Point<float> polar (juce::Point<float> c, float r, float deg)
    {
        const auto a = juce::degreesToRadians (deg);
        return { c.x + r * std::sin (a), c.y - r * std::cos (a) };
    }

    /** Text mit Sperrung (letter-spacing wie im Entwurf); align: -1 links, 0 Mitte, 1 rechts an x. */
    inline float drawTracked (juce::Graphics& g, const juce::String& text, const juce::Font& f, float x, float baseline, int align = -1)
    {
        juce::GlyphArrangement ga;
        ga.addLineOfText (f, text, 0.0f, 0.0f);
        // Sperrung steht wie im Browser auch hinter dem letzten Zeichen; beim Zentrieren wird sie nicht mitgezählt
        const float w = ga.getBoundingBox (0, -1, true).getWidth();
        const float x0 = align < 0 ? x : (align == 0 ? x - w * 0.5f : x - w);
        ga.moveRangeOfGlyphs (0, -1, x0, baseline);
        ga.draw (g);
        return w;
    }

    //==============================================================================
    class Editor : public juce::AudioProcessorEditor,
                   public juce::TooltipClient,
                   private juce::Timer
    {
    public:
        static constexpr float designW = 800.0f, designH = 500.0f;

        Editor (pb::Processor& p, AirDsp::Meter& m)
            : juce::AudioProcessorEditor (p), proc (p), meter (m)
        {
            const auto param = [&p] (const char* id) { return p.params.getParameter (id); };
            presence = param ("presence");  air = param ("air");  link = param ("link");
            smalls = { { { "presenceHz", "short.presenceHz", "tip.presenceHz" }, { "smooth", "short.smooth", "tip.smooth" },
                         { "silk", "short.silk", "tip.silk" }, { "airHz", "short.airHz", "tip.airHz" },
                         { "mix", "short.mix", "tip.mix" }, { "output", "short.output", "tip.output" } } };
            for (auto& s : smalls)
                s.param = param (s.id);
            input = param ("input");  autoGain = param ("autoGain");  delta = param ("delta");
            bypass = p.getBypassParameter();

            setResizable (true, false);   // ohne Ecke (läge auf der Schraube); der Host zieht am Fensterrand
            if (auto* c = getConstrainer())
                c->setFixedAspectRatio (designW / designH);
            setResizeLimits (480, 300, 1600, 1000);
            setSize ((int) designW, (int) designH);
            setOpaque (false);
            lift = juce::jlimit (0.0f, 12.0f, juce::jmax (meter.airLiftDb.load(), meter.presenceLiftDb.load()));
            startTimerHz (30);
        }

        //==============================================================================
        void paint (juce::Graphics& g) override
        {
            g.addTransform (juce::AffineTransform::scale (getWidth() / designW, getHeight() / designH));
            paintPlate (g);
            paintHeader (g);
            paintBigKnob (g, presenceCentre, *presence, pb::tr ("big.presence"), pb::tr ("sub.presence"));
            paintBigKnob (g, airCentre, *air, pb::tr ("big.air"), pb::tr ("sub.air"));
            paintColumn (g);
            paintLink (g);
            paintBar (g);
        }

        //==============================================================================
        juce::String getTooltip() override
        {
            switch (hover.kind)
            {
                case Hit::big:     return pb::tr (hover.index == 0 ? "tip.presence" : "tip.air");
                case Hit::small:   return pb::tr (smalls[(size_t) hover.index].tip);
                case Hit::column:  return pb::tr ("tip.lift");
                case Hit::link:    return pb::tr ("tip.link");
                case Hit::preset:  return pb::tr ("tip.preset");
                case Hit::gear:    return pb::tr ("tip.gear");
                case Hit::bypass:  return pb::tr ("tip.bypass");
                case Hit::none:    break;
            }
            return {};
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            const auto h = hit (toDesign (e.position));
            if (h.kind != hover.kind || h.index != hover.index)
            {
                hover = h;
                setMouseCursor (isDraggable (h) ? juce::MouseCursor::UpDownResizeCursor
                                                : (h.kind == Hit::none ? juce::MouseCursor::NormalCursor
                                                                       : juce::MouseCursor::PointingHandCursor));
            }
        }

        void mouseExit (const juce::MouseEvent&) override { hover = {}; }

        void mouseDown (const juce::MouseEvent& e) override
        {
            const auto pos = toDesign (e.position);
            const auto h = hit (pos);

            if (e.mods.isPopupMenu())
            {
                showSettingsMenu();
                return;
            }

            drag = {};
            switch (h.kind)
            {
                case Hit::big:
                case Hit::small:
                {
                    drag = h;
                    dragStartY = pos.y;
                    if (h.kind == Hit::big)
                        beginBig (h.index);
                    else
                    {
                        auto* prm = smalls[(size_t) h.index].param;
                        dragStartValue = prm->getValue();
                        prm->beginChangeGesture();
                    }
                    break;
                }
                case Hit::link:    toggle (*link); break;
                case Hit::bypass:  toggle (*bypass); break;
                case Hit::preset:  showPresetMenu(); break;
                case Hit::gear:    showSettingsMenu(); break;
                case Hit::column:
                case Hit::none:    break;
            }
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (drag.kind != Hit::big && drag.kind != Hit::small)
                return;
            const auto pos = toDesign (e.position);
            const float range = e.mods.isShiftDown() ? 1000.0f : 200.0f;   // Entwurfspixel für den ganzen Weg
            const float v = juce::jlimit (0.0f, 1.0f, dragStartValue + (dragStartY - pos.y) / range);
            if (drag.kind == Hit::big)
                setBig (drag.index, v);
            else
                smalls[(size_t) drag.index].param->setValueNotifyingHost (v);
            repaint();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (drag.kind == Hit::big)
                endBig();
            else if (drag.kind == Hit::small)
                smalls[(size_t) drag.index].param->endChangeGesture();
            drag = {};
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            const auto h = hit (toDesign (e.position));
            if (h.kind == Hit::big)
            {
                beginBig (h.index);
                setBig (h.index, bigParam (h.index).getDefaultValue());
                endBig();
            }
            else if (h.kind == Hit::small)
            {
                auto* prm = smalls[(size_t) h.index].param;
                prm->beginChangeGesture();
                prm->setValueNotifyingHost (prm->getDefaultValue());
                prm->endChangeGesture();
            }
            repaint();
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            const auto h = hit (toDesign (e.position));
            const float step = (w.isReversed ? -w.deltaY : w.deltaY) * (e.mods.isShiftDown() ? 0.02f : 0.1f);
            if (h.kind == Hit::big)
            {
                beginBig (h.index);
                setBig (h.index, juce::jlimit (0.0f, 1.0f, bigParam (h.index).getValue() + step));
                endBig();
            }
            else if (h.kind == Hit::small)
            {
                auto* prm = smalls[(size_t) h.index].param;
                prm->beginChangeGesture();
                prm->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, prm->getValue() + step));
                prm->endChangeGesture();
            }
            repaint();
        }

    private:
        //==============================================================================
        struct Small
        {
            const char* id;
            const char* label;
            const char* tip;
            juce::RangedAudioParameter* param = nullptr;
        };

        struct Hit
        {
            enum Kind { none, big, small, column, link, preset, gear, bypass };
            Kind kind = none;
            int index = 0;
        };

        static bool isDraggable (Hit h) { return h.kind == Hit::big || h.kind == Hit::small; }

        // Maße aus dem Entwurf
        const juce::Point<float> presenceCentre { 190.0f, 202.0f }, airCentre { 610.0f, 202.0f };
        const juce::Rectangle<float> columnBox { 364.0f, 110.0f, 72.0f, 176.0f }, linkBox { 358.0f, 322.0f, 84.0f, 30.0f },
                                     barBox { 24.0f, 382.0f, 752.0f, 96.0f }, bypassBox { 736.0f, 32.0f, 28.0f, 28.0f },
                                     presetBox { 548.0f, 32.0f, 178.0f, 28.0f }, gearBox { 510.0f, 32.0f, 28.0f, 28.0f };

        juce::Point<float> toDesign (juce::Point<float> p) const
        {
            return { p.x * designW / (float) juce::jmax (1, getWidth()), p.y * designH / (float) juce::jmax (1, getHeight()) };
        }

        juce::Rectangle<float> smallItem (int i) const
        {
            // space-around wie im Entwurf: Innenbreite 728, sechs Felder je 118
            const float inner = barBox.getWidth() - 24.0f, gap = (inner - 6.0f * 118.0f) / 6.0f;
            const float x = barBox.getX() + 12.0f + gap * 0.5f + (float) i * (118.0f + gap);
            return { x, barBox.getCentreY() - 22.0f, 118.0f, 44.0f };
        }

        Hit hit (juce::Point<float> p) const
        {
            if (p.getDistanceFrom (presenceCentre) < 72.0f) return { Hit::big, 0 };
            if (p.getDistanceFrom (airCentre) < 72.0f)      return { Hit::big, 1 };
            for (int i = 0; i < 6; ++i)
                if (smallItem (i).contains (p))              return { Hit::small, i };
            if (linkBox.contains (p))                        return { Hit::link, 0 };
            if (columnBox.contains (p))                      return { Hit::column, 0 };
            if (bypassBox.contains (p))                      return { Hit::bypass, 0 };
            if (presetBox.contains (p))                      return { Hit::preset, 0 };
            if (gearBox.contains (p))                        return { Hit::gear, 0 };
            return {};
        }

        //==============================================================================
        juce::RangedAudioParameter& bigParam (int i) const { return i == 0 ? *presence : *air; }
        bool linked() const { return link->getValue() > 0.5f; }

        void beginBig (int i)
        {
            dragStartValue = bigParam (i).getValue();
            otherStartValue = bigParam (1 - i).getValue();
            bigIndex = i;
            bigParam (i).beginChangeGesture();
            if (linked())
                bigParam (1 - i).beginChangeGesture();
            gestureLinked = linked();
        }

        /** Setzt einen Hauptregler; bei Link wandert der andere um dieselbe Differenz mit (ohne Rückkopplung: die
            Oberfläche setzt beide direkt, es gibt keinen Listener, der wieder zurückschreibt). */
        void setBig (int i, float v)
        {
            bigParam (i).setValueNotifyingHost (v);
            if (gestureLinked)
                bigParam (1 - i).setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, otherStartValue + (v - dragStartValue)));
        }

        void endBig()
        {
            bigParam (bigIndex).endChangeGesture();
            if (gestureLinked)
                bigParam (1 - bigIndex).endChangeGesture();
            gestureLinked = false;
        }

        static void toggle (juce::AudioProcessorParameter& prm)
        {
            prm.beginChangeGesture();
            prm.setValueNotifyingHost (prm.getValue() > 0.5f ? 0.0f : 1.0f);
            prm.endChangeGesture();
        }

        //==============================================================================
        void showPresetMenu()
        {
            auto& pm = proc.presets();
            const auto entries = pm.getEntries();
            const auto current = pm.getCurrentDisplayName();

            juce::PopupMenu menu;
            std::map<juce::String, juce::PopupMenu> byCategory;
            juce::StringArray order;
            juce::PopupMenu user;
            for (size_t i = 0; i < entries.size(); ++i)
            {
                const auto& e = entries[i];
                const auto name = pb::PresetManager::displayName (e);
                const int id = (int) i + 1;
                if (e.isDefault())
                    menu.addItem (id, name, true, name == current);
                else if (e.isUser())
                    user.addItem (id, name, true, name == current);
                else
                {
                    if (! order.contains (e.category))
                        order.add (e.category);
                    byCategory[e.category].addItem (id, name, true, name == current);
                }
            }
            for (auto& c : order)
                menu.addSubMenu (pb::tr (c), byCategory[c]);
            if (user.getNumItems() > 0)
            {
                menu.addSeparator();
                menu.addSubMenu (pb::tr ("menu.userPresets"), user);
            }

            juce::Component::SafePointer<Editor> safe (this);
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                                    .withTargetScreenArea (localAreaToGlobal (toLocal (presetBox)).toNearestInt()),
                                [safe, entries] (int r)
                                {
                                    if (safe != nullptr && r > 0 && r <= (int) entries.size())
                                    {
                                        safe->proc.presets().load (entries[(size_t) r - 1]);
                                        safe->repaint();
                                    }
                                });
        }

        void showSettingsMenu()
        {
            juce::PopupMenu menu, inputMenu, language;
            menu.addItem (1, pb::tr ("param.autoGain"), true, autoGain->getValue() > 0.5f);
            menu.addItem (2, pb::tr ("param.delta"), true, delta->getValue() > 0.5f);

            const float currentIn = input->convertFrom0to1 (input->getValue());
            for (int db = -12; db <= 12; db += 3)
                inputMenu.addItem (100 + db, pb::pro::fmt::db ((float) db), true, std::abs (currentIn - (float) db) < 0.05f);
            menu.addSubMenu (pb::tr ("param.input") + "  (" + pb::pro::fmt::db (currentIn) + ")", inputMenu);

            const bool german = pb::i18n::current() == pb::Language::german;
            language.addItem (201, "English", true, ! german);
            language.addItem (202, "Deutsch", true, german);
            menu.addSeparator();
            menu.addSubMenu (pb::tr ("menu.language"), language);

            juce::Component::SafePointer<Editor> safe (this);
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                                    .withTargetScreenArea (localAreaToGlobal (toLocal (gearBox)).toNearestInt()),
                                [safe] (int r)
                                {
                                    if (safe == nullptr || r == 0)
                                        return;
                                    auto& ed = *safe;
                                    if (r == 1) toggle (*ed.autoGain);
                                    else if (r == 2) toggle (*ed.delta);
                                    else if (r >= 88 && r <= 112)
                                    {
                                        ed.input->beginChangeGesture();
                                        ed.input->setValueNotifyingHost (ed.input->convertTo0to1 ((float) (r - 100)));
                                        ed.input->endChangeGesture();
                                    }
                                    else if (r == 201) pb::i18n::setLanguage (pb::Language::english);
                                    else if (r == 202) pb::i18n::setLanguage (pb::Language::german);
                                    ed.repaint();
                                });
        }

        /** Wert eines kleinen Reglers im Faderhaus-Zahlenformat (Deutsch mit Komma). */
        juce::String valueText (int i) const
        {
            auto& prm = *smalls[(size_t) i].param;
            const float v = prm.convertFrom0to1 (prm.getValue());
            const juce::String id (smalls[(size_t) i].id);
            if (id.endsWith ("Hz"))  return pb::pro::fmt::hz (v);
            if (id == "output")      return pb::pro::fmt::db (v);
            return pb::pro::fmt::percent (v * 100.0f);
        }

        juce::Rectangle<float> toLocal (juce::Rectangle<float> r) const
        {
            const float sx = getWidth() / designW, sy = getHeight() / designH;
            return { r.getX() * sx, r.getY() * sy, r.getWidth() * sx, r.getHeight() * sy };
        }

        //==============================================================================
        void timerCallback() override
        {
            const float target = juce::jlimit (0.0f, 12.0f, juce::jmax (meter.airLiftDb.load(), meter.presenceLiftDb.load()));
            lift += (target - lift) * (target > lift ? 0.5f : 0.15f);
            repaint();
        }

        //==============================================================================
        void paintPlate (juce::Graphics& g)
        {
            const juce::Rectangle<float> plate (0.0f, 0.0f, designW, designH);
            juce::Path shape;
            shape.addRoundedRectangle (plate, 14.0f);

            // Verlauf 170°: fast senkrecht nach unten, leicht nach links
            const auto dir = polar ({}, 1.0f, 170.0f);
            const float half = 0.5f * (std::abs (dir.x) * designW + std::abs (dir.y) * designH);
            const auto c = plate.getCentre();
            juce::ColourGradient grad (juce::Colour (0xfff3eee4), c - dir * half, juce::Colour (0xffddd3c1), c + dir * half, false);
            grad.addColour (0.55, juce::Colour (0xffe9e1d2));
            g.setGradientFill (grad);
            g.fillPath (shape);

            {
                juce::Graphics::ScopedSaveState s (g);
                g.reduceClipRegion (shape);
                g.setColour (juce::Colour (80, 60, 30).withAlpha (0.025f));
                for (float y = designH - 1.0f; y >= 0.0f; y -= 3.0f)
                    g.fillRect (0.0f, y, designW, 1.0f);
                g.setColour (juce::Colours::white.withAlpha (0.8f));
                g.fillRect (14.0f, 0.0f, designW - 28.0f, 1.0f);
                g.setColour (juce::Colours::black.withAlpha (0.08f));
                g.fillRect (14.0f, designH - 1.0f, designW - 28.0f, 1.0f);
            }

            const std::array<std::array<float, 3>, 4> screws { { { 12, 12, 30 }, { 778, 12, -20 }, { 12, 478, 70 }, { 778, 478, 10 } } };
            for (auto& s : screws)
            {
                const juce::Rectangle<float> r (s[0], s[1], 10.0f, 10.0f);
                juce::ColourGradient sg (juce::Colour (0xfffbf8f2), r.getRelativePoint (0.35f, 0.3f), juce::Colour (0xffa89c86),
                                         r.getRelativePoint (0.35f, 0.3f) + juce::Point<float> (7.0f, 0.0f), true);
                g.setGradientFill (sg);
                g.fillEllipse (r);
                g.setColour (juce::Colours::black.withAlpha (0.18f));
                g.drawEllipse (r.reduced (0.5f), 1.0f);
                g.setColour (juce::Colours::black.withAlpha (0.35f));
                const auto c2 = r.getCentre();
                const auto a = polar (c2, 3.0f, 90.0f + s[2]), b = polar (c2, 3.0f, 270.0f + s[2]);
                g.drawLine ({ a, b }, 1.0f);
            }
        }

        void paintHeader (juce::Graphics& g)
        {
            auto& F = Fonts::get();
            g.setColour (col::ink);
            const float airW = drawTracked (g, "AIR", F.syne (40.0f, 800, 0.32f), 36.0f, 60.0f);
            g.setColour (col::faint);
            drawTracked (g, "BY FADERHAUS", F.sans (10.0f, 600, 0.3f), 36.0f + airW + 12.0f, 60.0f);

            // Zahnrad
            const bool hg = hover.kind == Hit::gear;
            g.setColour (juce::Colours::white.withAlpha (hg ? 0.7f : 0.45f));
            g.fillRoundedRectangle (gearBox, 6.0f);
            g.setColour (col::ink.withAlpha (0.18f));
            g.drawRoundedRectangle (gearBox.reduced (0.5f), 6.0f, 1.0f);
            {
                const auto c = gearBox.getCentre();
                juce::Path gear;
                for (int i = 0; i < 8; ++i)
                {
                    juce::Path tooth;
                    tooth.addRectangle (-1.6f, -7.0f, 3.2f, 3.0f);
                    gear.addPath (tooth, juce::AffineTransform::rotation (juce::degreesToRadians (45.0f * (float) i)));
                }
                gear.addEllipse (-5.0f, -5.0f, 10.0f, 10.0f);
                gear.applyTransform (juce::AffineTransform::translation (c));
                g.setColour (col::faint);
                g.fillPath (gear);
                g.setColour (juce::Colour (0xffefe8dc));
                g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre (c));
            }

            // Preset-Auswahl
            const bool hp = hover.kind == Hit::preset;
            g.setColour (juce::Colours::white.withAlpha (hp ? 0.7f : 0.45f));
            g.fillRoundedRectangle (presetBox, 6.0f);
            g.setColour (col::ink.withAlpha (0.18f));
            g.drawRoundedRectangle (presetBox.reduced (0.5f), 6.0f, 1.0f);
            auto& pm = proc.presets();
            auto name = pm.getCurrentDisplayName();
            if (pm.isModified())
                name << " *";
            g.setColour (col::ink);
            g.setFont (F.sans (12.0f, 600));
            g.drawFittedText (name, presetBox.reduced (12.0f, 0.0f).withTrimmedRight (16.0f).toNearestInt(),
                              juce::Justification::centredLeft, 1, 0.8f);
            {
                juce::Path tri;
                const auto c = juce::Point<float> (presetBox.getRight() - 14.0f, presetBox.getCentreY());
                tri.addTriangle (c.x - 4.0f, c.y - 2.0f, c.x + 4.0f, c.y - 2.0f, c.x, c.y + 3.0f);
                g.setColour (col::faint);
                g.fillPath (tri);
            }

            // Bypass (an = Effekt läuft)
            const bool on = bypass == nullptr || bypass->getValue() < 0.5f;
            const auto bc = bypassBox.getCentre();
            if (on)
            {
                g.setColour (col::orange.withAlpha (0.25f));
                g.fillEllipse (bypassBox.expanded (5.0f));
                g.setColour (col::orange.withAlpha (0.2f));
                g.fillEllipse (bypassBox.expanded (2.5f));
            }
            g.setColour (on ? col::ink : juce::Colours::white.withAlpha (0.45f));
            g.fillEllipse (bypassBox);
            g.setColour (col::ink.withAlpha (0.25f));
            g.drawEllipse (bypassBox.reduced (0.5f), 1.0f);
            g.setColour (on ? col::orange : juce::Colour (0xffb9ae9a));
            g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (bc));
        }

        void paintBigKnob (juce::Graphics& g, juce::Point<float> c, juce::RangedAudioParameter& prm,
                           const juce::String& name, const juce::String& sub)
        {
            auto& F = Fonts::get();
            const float v = prm.getValue();
            const float va = -135.0f + 270.0f * v;

            // Skala: 41 Striche, jeder 4. lang mit Zahl
            for (int i = 0; i <= 40; ++i)
            {
                const float a = -135.0f + (float) i * 6.75f;
                const bool major = i % 4 == 0;
                g.setColour (a <= va + 0.01f ? col::orangeDeep : col::ink.withAlpha (0.35f));
                juce::Path tick;
                tick.startNewSubPath (polar (c, 78.0f, a));
                tick.lineTo (polar (c, major ? 88.0f : 84.0f, a));
                g.strokePath (tick, juce::PathStrokeType (major ? 2.0f : 1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                if (major)
                {
                    const auto t = polar (c, 99.0f, a);
                    g.setColour (col::faint);
                    g.setFont (F.sans (10.0f, 600));
                    g.drawText (juce::String (i / 4), juce::Rectangle<float> (20.0f, 14.0f).withCentre (t), juce::Justification::centred);
                }
            }

            // warmer Schatten
            {
                const auto sc = c + juce::Point<float> (0.0f, 4.0f);
                juce::ColourGradient sh (juce::Colour (60, 40, 10).withAlpha (0.28f), sc, juce::Colour (60, 40, 10).withAlpha (0.0f),
                                         sc + juce::Point<float> (74.0f, 0.0f), true);
                sh.clearColours();
                sh.addColour (0.0, juce::Colour (60, 40, 10).withAlpha (0.28f));
                sh.addColour (0.7, juce::Colour (60, 40, 10).withAlpha (0.28f));
                sh.addColour (1.0, juce::Colour (60, 40, 10).withAlpha (0.0f));
                g.setGradientFill (sh);
                g.fillEllipse (juce::Rectangle<float> (148.0f, 148.0f).withCentre (sc));
            }

            // Rand mit Rändelung
            g.setColour (juce::Colour (0xff151413));
            g.fillEllipse (juce::Rectangle<float> (136.0f, 136.0f).withCentre (c));
            g.setColour (juce::Colour (0xff3b3834));
            for (int i = 0; i < 72; ++i)
            {
                const float a = (float) i * 5.0f;
                g.drawLine ({ polar (c, 58.0f, a), polar (c, 67.0f, a) }, 1.4f);
            }

            // Kappe
            const juce::Rectangle<float> cap = juce::Rectangle<float> (112.0f, 112.0f).withCentre (c);
            const auto hl = cap.getRelativePoint (0.4f, 0.32f);
            juce::ColourGradient cg (juce::Colour (0xff4a4642), hl, juce::Colour (0xff121110), hl + juce::Point<float> (0.75f * 112.0f, 0.0f), true);
            cg.addColour (0.55, juce::Colour (0xff22201e));
            g.setGradientFill (cg);
            g.fillEllipse (cap);
            g.setColour (juce::Colour (0xff0c0b0a));
            g.drawEllipse (cap.reduced (0.5f), 1.0f);
            g.setColour (juce::Colours::white.withAlpha (0.06f));
            g.drawEllipse (juce::Rectangle<float> (96.0f, 96.0f).withCentre (c), 1.0f);

            // Wertpunkt mit Schein
            const auto d = polar (c, 42.0f, va);
            g.setColour (col::orange.withAlpha (0.25f));
            g.fillEllipse (juce::Rectangle<float> (20.0f, 20.0f).withCentre (d));
            g.setColour (col::orange);
            g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (d));

            // Name und Zeile darunter
            g.setColour (col::ink);
            drawTracked (g, name, F.syne (15.0f, 700, 0.28f), c.x, c.y + 124.0f, 0);

            const auto valueText = pb::pro::fmt::percent (prm.convertFrom0to1 (v) * 100.0f);
            const auto subFont = F.sans (12.0f, 600);
            const auto left = sub + juce::String::fromUTF8 (" \xc2\xb7 ");
            juce::GlyphArrangement a1, a2;
            a1.addLineOfText (subFont, left, 0.0f, 0.0f);
            a2.addLineOfText (subFont, valueText, 0.0f, 0.0f);
            const float w1 = a1.getBoundingBox (0, -1, true).getWidth(), w2 = a2.getBoundingBox (0, -1, true).getWidth();
            const float x0 = c.x - 0.5f * (w1 + w2), base = c.y + 142.0f;
            g.setColour (col::faint);
            a1.moveRangeOfGlyphs (0, -1, x0, base);
            a1.draw (g);
            g.setColour (col::valueText);
            a2.moveRangeOfGlyphs (0, -1, x0 + w1, base);
            a2.draw (g);
        }

        void paintColumn (juce::Graphics& g)
        {
            auto& F = Fonts::get();
            // Säule mit Innenschatten und hellem Rand unten
            g.setColour (juce::Colours::white.withAlpha (0.7f));
            g.fillRoundedRectangle (columnBox.translated (0.0f, 1.0f), 10.0f);
            g.setColour (juce::Colour (0xff1b1917));
            g.fillRoundedRectangle (columnBox, 10.0f);
            {
                juce::Graphics::ScopedSaveState s (g);
                juce::Path clip;
                clip.addRoundedRectangle (columnBox, 10.0f);
                g.reduceClipRegion (clip);
                juce::ColourGradient in (juce::Colours::black.withAlpha (0.6f), columnBox.getX(), columnBox.getY(),
                                         juce::Colours::transparentBlack, columnBox.getX(), columnBox.getY() + 8.0f, false);
                g.setGradientFill (in);
                g.fillRect (columnBox.withHeight (8.0f));
            }

            // 12 Lamellen, von unten nach der Anhebung (1 Lamelle = 1 dB)
            const auto inner = columnBox.reduced (10.0f, 12.0f);
            const float step = (inner.getHeight() - 5.0f) / 11.0f;
            const int litCount = juce::roundToInt (lift);
            for (int i = 0; i < 12; ++i)
            {
                const int level = 11 - i;
                const bool lit = level < litCount, top = level == litCount - 1;
                const juce::Rectangle<float> r (inner.getX(), inner.getY() + (float) i * step, inner.getWidth(), 5.0f);
                if (lit)
                {
                    g.setColour (col::orange.withAlpha (0.18f));
                    g.fillRoundedRectangle (r.expanded (4.0f, 3.0f), 5.0f);
                    g.setColour (col::orange.withAlpha (0.3f));
                    g.fillRoundedRectangle (r.expanded (2.0f, 1.5f), 4.0f);
                }
                g.setColour (lit ? (top ? col::hot : col::orange) : juce::Colours::white.withAlpha (0.07f));
                g.fillRoundedRectangle (r, 2.5f);
            }

            g.setColour (col::faint);
            drawTracked (g, pb::tr ("label.lift"), F.sans (9.5f, 700, 0.26f), 400.0f, 302.0f, 0);
        }

        void paintLink (juce::Graphics& g)
        {
            auto& F = Fonts::get();
            const bool on = linked();
            g.setColour (juce::Colours::white.withAlpha (hover.kind == Hit::link ? 0.6f : 0.4f));
            g.fillRoundedRectangle (linkBox, 15.0f);
            g.setColour (col::ink.withAlpha (0.22f));
            g.drawRoundedRectangle (linkBox.reduced (0.5f), 15.0f, 1.0f);

            g.setColour (on ? col::valueText : col::faint);
            drawTracked (g, pb::tr ("label.link"), F.sans (9.5f, 700, 0.2f), linkBox.getX() + 10.0f, linkBox.getCentreY() + 3.5f);

            const juce::Rectangle<float> track (linkBox.getRight() - 6.0f - 26.0f, linkBox.getCentreY() - 8.0f, 26.0f, 16.0f);
            g.setColour (on ? col::orangeDeep : col::ink.withAlpha (0.25f));
            g.fillRoundedRectangle (track, 8.0f);
            const juce::Rectangle<float> knob (track.getX() + (on ? 12.0f : 2.0f), track.getY() + 2.0f, 12.0f, 12.0f);
            g.setColour (juce::Colours::black.withAlpha (0.3f));
            g.fillEllipse (knob.translated (0.0f, 1.0f));
            g.setColour (juce::Colour (0xfffbf8f2));
            g.fillEllipse (knob);
        }

        void paintBar (juce::Graphics& g)
        {
            auto& F = Fonts::get();
            g.setColour (juce::Colours::white.withAlpha (0.6f));
            g.fillRoundedRectangle (barBox.translated (0.0f, 2.0f), 12.0f);
            juce::ColourGradient bg (juce::Colour (0xff2a2724), 0.0f, barBox.getY(), juce::Colour (0xff1d1b19), 0.0f, barBox.getBottom(), false);
            g.setGradientFill (bg);
            g.fillRoundedRectangle (barBox, 12.0f);
            g.setColour (juce::Colours::white.withAlpha (0.06f));
            g.fillRect (barBox.getX() + 12.0f, barBox.getY(), barBox.getWidth() - 24.0f, 1.0f);

            for (int i = 0; i < 6; ++i)
            {
                const auto item = smallItem (i);
                const auto c = juce::Point<float> (item.getX() + 22.0f, item.getCentreY());
                auto& prm = *smalls[(size_t) i].param;
                const float v = prm.getValue();
                const float a = -135.0f + 270.0f * v;

                juce::Path trackArc, valueArc;
                trackArc.addCentredArc (c.x, c.y, 19.0f, 19.0f, 0.0f, 0.0f, juce::MathConstants<float>::twoPi, true);
                g.setColour (juce::Colours::white.withAlpha (0.08f));
                g.strokePath (trackArc, juce::PathStrokeType (3.0f));
                valueArc.addCentredArc (c.x, c.y, 19.0f, 19.0f, 0.0f, juce::degreesToRadians (-135.0f),
                                        juce::degreesToRadians (juce::jmax (-134.5f, a)), true);
                g.setColour (col::orange);
                g.strokePath (valueArc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

                g.setColour (juce::Colour (0xff3a3632));
                g.fillEllipse (juce::Rectangle<float> (28.0f, 28.0f).withCentre (c));
                g.setColour (juce::Colour (0xff0e0d0c));
                g.drawEllipse (juce::Rectangle<float> (27.0f, 27.0f).withCentre (c), 1.0f);
                g.setColour (col::pointer);
                juce::Path ptr;
                ptr.startNewSubPath (c);
                ptr.lineTo (polar (c, 11.0f, a));
                g.strokePath (ptr, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

                const float tx = item.getX() + 54.0f;
                g.setColour (col::barLabel);
                drawTracked (g, pb::tr (smalls[(size_t) i].label), F.sans (9.0f, 700, 0.18f), tx, c.y - 4.0f);
                g.setColour (col::barValue);
                g.setFont (F.sans (13.0f, 600));
                g.drawText (valueText (i), juce::Rectangle<float> (tx, c.y - 1.0f, item.getRight() - tx + 6.0f, 17.0f),
                            juce::Justification::centredLeft, false);
            }
        }

        //==============================================================================
        pb::Processor& proc;
        AirDsp::Meter& meter;
        juce::RangedAudioParameter* presence = nullptr, *air = nullptr, *link = nullptr, *input = nullptr,
                                  *autoGain = nullptr, *delta = nullptr;
        juce::AudioProcessorParameter* bypass = nullptr;
        std::array<Small, 6> smalls;
        Hit hover, drag;
        float dragStartY = 0.0f, dragStartValue = 0.0f, otherStartValue = 0.0f, lift = 0.0f;
        bool gestureLinked = false;
        int bigIndex = 0;
        juce::TooltipWindow tooltips { this, 600 };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Editor)
    };
}
