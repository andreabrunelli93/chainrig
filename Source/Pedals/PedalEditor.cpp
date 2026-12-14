#include "PedalArt.h"
#include "../Look.h"

using namespace juce;

namespace
{
    constexpr int faderMargin = 14;   // il cappuccio del cursore sporge oltre la corsa

    /** Manopola nera da pedale: gonna, faccia con riflesso, linea di riferimento chiara. */
    class PedalKnobLook final : public LookAndFeel_V4
    {
    public:
        explicit PedalKnobLook (const PedalProcessor::Look& l) : look (l) {}

        void drawLinearSlider (Graphics& g, int, int, int, int, float, float, float,
                               Slider::SliderStyle, Slider& slider) override
        {
            const auto travel = slider.getLocalBounds().toFloat().reduced (0.0f, (float) faderMargin);
            PedalArt::drawFader (g, travel, (float) slider.valueToProportionOfLength (slider.getValue()), look);
        }

        void drawRotarySlider (Graphics& g, int x, int y, int width, int height, float pos,
                               float start, float end, Slider& slider) override
        {
            const auto box = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
            const float size = jmin (box.getWidth(), box.getHeight());
            PedalArt::drawKnob (g, box.withSizeKeepingCentre (size, size), pos, look,
                                (int) slider.getProperties().getWithDefault ("knobIndex", -1));
            ignoreUnused (start, end);
        }

    private:
        PedalProcessor::Look look;
    };
}

//==============================================================================
/** Interruttore del pedale: pulsante inciso con la spia, colori del pedale. */
class PedalSwitch final : public Button
{
public:
    PedalSwitch (const String& text, const PedalProcessor::Look& l) : Button (text), look (l)
    {
        setClickingTogglesState (true);
    }

    void paintButton (Graphics& g, bool isMouseOver, bool isDown) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (look.enclosureBottom);   // pieno: l'usura del corpo non deve vedersi sotto la scritta
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (Colours::black.withAlpha (isDown ? 0.45f : 0.3f));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (look.ink.withAlpha (isMouseOver ? 0.9f : 0.6f));
        g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.2f);

        const bool on = getToggleState();
        const auto led = juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ r.getX() + 20.0f, r.getCentreY() });
        if (on)
        {
            g.setColour (look.led.withAlpha (0.35f));
            g.fillEllipse (led.expanded (4.0f));
        }
        g.setColour (on ? look.led : Colours::black.withAlpha (0.5f));
        g.fillEllipse (led);

        g.setColour (look.ink);
        g.setFont (Fonts::display (14.0f));
        g.drawText (getButtonText().toUpperCase(), r.withTrimmedLeft (34.0f).withTrimmedRight (12.0f), Justification::centred);
    }

private:
    PedalProcessor::Look look;
};

//==============================================================================
/** Selettore a più posizioni: stesso pulsante inciso, scritta "NOME VALORE"; un clic passa alla
    posizione dopo (dall'ultima torna alla prima). */
class PedalSelector final : public Button
{
public:
    PedalSelector (const PedalProcessor::Selector& s, const PedalProcessor::Look& l)
        : Button (s.parameter->getName (32)), selector (s), look (l) {}

    void paintButton (Graphics& g, bool isMouseOver, bool isDown) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (look.enclosureBottom);   // pieno: l'usura del corpo non deve vedersi sotto la scritta
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (Colours::black.withAlpha (isDown ? 0.45f : 0.3f));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (look.ink.withAlpha (isMouseOver ? 0.9f : 0.6f));
        g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.2f);

        auto text = r.reduced (14.0f, 0.0f);
        shown = selector.getIndex();

        // titolo e valore nella stessa riga: se non ci stanno (tre selettori in fila) si stringe e si rimpicciolisce
        const auto label = getButtonText().toUpperCase();
        auto labelFont = Fonts::display (14.0f), valueFont = Fonts::mono (16.0f);
        const auto needed = [&] { return GlyphArrangement::getStringWidth (labelFont, label)
                                         + GlyphArrangement::getStringWidth (valueFont, selector.choices[shown]) + 6.0f; };
        if (label.isNotEmpty() && needed() > text.getWidth())
        {
            text = r.reduced (10.0f, 0.0f);
            labelFont = Fonts::display (12.0f);
            valueFont = Fonts::mono (14.0f);
        }

        g.setColour (look.ink.withAlpha (0.7f));
        g.setFont (labelFont);
        g.drawText (label, text, Justification::centredLeft);
        g.setColour (look.ink);
        g.setFont (valueFont);
        // senza titolo (pannello laterale: lo dice la colonna) il valore sta al centro
        g.drawText (selector.choices[shown], text, getButtonText().isEmpty() ? Justification::centred : Justification::centredRight);
    }

    void clicked() override
    {
        auto* p = selector.parameter;
        p->beginChangeGesture();
        p->set ((float) ((selector.getIndex() + 1) % selector.choices.size()));
        p->endChangeGesture();
        repaint();
    }

    /** Dal timer della finestra: ridisegna solo se la posizione è cambiata da fuori (preset, MIDI). */
    void sync()
    {
        if (selector.getIndex() != shown)
            repaint();
    }

private:
    PedalProcessor::Selector selector;
    PedalProcessor::Look look;
    int shown = -1;
};

//==============================================================================
/** Elemento PRESET (pedali con preset di fabbrica), al posto dell'interruttore a pedale disegnato, che
    nella finestra non serve: nel posto si accende e si spegne dalla catena, nel DAW col bypass.
    Frecce ai lati = preset prima/dopo, centro = elenco. Mostra il preset che coincide con i comandi
    attuali, "Edited" se sono stati cambiati a mano. */
class PedalPresetBar final : public Component
{
public:
    PedalPresetBar (PedalProcessor& p, const PedalProcessor::Look& l) : pedal (p), look (l)
    {
        setTitle ("Preset");
        setRepaintsOnMouseActivity (true);
        sync();
    }

    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        const float radius = r.getHeight() * 0.5f;
        g.setColour (look.enclosureBottom);   // pieno: l'usura del corpo non deve vedersi sotto la scritta
        g.fillRoundedRectangle (r, radius);
        g.setColour (Colours::black.withAlpha (isMouseButtonDown() ? 0.45f : 0.3f));
        g.fillRoundedRectangle (r, radius);
        g.setColour (look.ink.withAlpha (isMouseOver() ? 0.9f : 0.6f));
        g.drawRoundedRectangle (r, radius, 1.2f);

        // frecce
        for (const bool right : { false, true })
        {
            const auto a = arrowArea (right).toFloat();
            const float w = 9.0f, h = 14.0f, cx = a.getCentreX(), cy = a.getCentreY();
            Path p;
            if (right) p.addTriangle (cx - w * 0.5f, cy - h * 0.5f, cx - w * 0.5f, cy + h * 0.5f, cx + w * 0.5f, cy);
            else       p.addTriangle (cx + w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f, cx - w * 0.5f, cy);
            g.setColour (look.ink.withAlpha (0.8f));
            g.fillPath (p);
        }
        g.setColour (look.ink.withAlpha (0.25f));
        g.drawVerticalLine (arrowArea (false).getRight(), r.getY() + 10.0f, r.getBottom() - 10.0f);
        g.drawVerticalLine (arrowArea (true).getX(), r.getY() + 10.0f, r.getBottom() - 10.0f);

        const auto text = getLocalBounds().toFloat().withTrimmedLeft ((float) arrowWidth).withTrimmedRight ((float) arrowWidth).reduced (6.0f, 6.0f);
        g.setColour (look.ink.withAlpha (0.6f));
        g.setFont (Fonts::display (12.0f));
        g.drawText ("PRESET", text.withHeight (text.getHeight() * 0.42f), Justification::centred);
        const auto& presets = pedal.getFactoryPresets();
        g.setColour (look.ink.withAlpha (shown >= 0 ? 1.0f : 0.6f));
        g.setFont (Fonts::mono (17.0f));
        g.drawFittedText (shown >= 0 ? presets[(size_t) shown].name : String ("Edited"),
                          text.withTrimmedTop (text.getHeight() * 0.42f).toNearestInt(), Justification::centred, 1);
    }

    void mouseUp (const MouseEvent& e) override
    {
        if (! getLocalBounds().contains (e.getPosition()))
            return;
        if (arrowArea (false).contains (e.getPosition()))
            step (-1);
        else if (arrowArea (true).contains (e.getPosition()))
            step (+1);
        else
            showList();
    }

    /** Dal timer della finestra: comandi cambiati da fuori o a mano. */
    void sync()
    {
        const int now = pedal.findFactoryPreset();
        if (now >= 0)
            last = now;
        if (now != shown)
        {
            shown = now;
            repaint();
        }
    }

private:
    static constexpr int arrowWidth = 50;

    juce::Rectangle<int> arrowArea (bool right) const
    {
        auto b = getLocalBounds();
        return right ? b.removeFromRight (arrowWidth) : b.removeFromLeft (arrowWidth);
    }

    void apply (int index)
    {
        pedal.applyFactoryPreset (index);
        last = index;
        sync();
        if (auto* editor = getParentComponent())
            editor->repaint();
    }

    void step (int delta)
    {
        const int count = (int) pedal.getFactoryPresets().size();
        if (count == 0)
            return;
        // da "Edited": il primo passo torna sull'ultimo preset scelto
        const int from = shown >= 0 ? shown : (last >= 0 ? last - delta : (delta > 0 ? -1 : 0));
        apply (((from + delta) % count + count) % count);
    }

    void showList()
    {
        PopupMenu menu;
        const auto& presets = pedal.getFactoryPresets();
        for (int i = 0; i < (int) presets.size(); ++i)
            menu.addItem (i + 1, presets[(size_t) i].name, true, i == shown);
        SafePointer<PedalPresetBar> safe (this);
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMinimumWidth (getWidth()),
                            [safe] (int result)
                            {
                                if (safe != nullptr && result > 0)
                                    safe->apply (result - 1);
                            });
    }

    PedalProcessor& pedal;
    PedalProcessor::Look look;
    int shown = -2, last = -1;
};

//==============================================================================
/** Finestra di un pedale integrato, disegnata come un pedale verticale (PedalArt): il corpo con
    scritte, disegno e usura è un'immagine fatta una volta; sopra ci sono manopole, pulsanti e valori. */
class PedalEditor final : public AudioProcessorEditor,
                          private Timer
{
public:
    explicit PedalEditor (PedalProcessor& p)
        : AudioProcessorEditor (p), pedal (p), look (p.getInfo().look), knobLook (look)
    {
        for (auto* param : pedal.getKnobs())
        {
            auto* knob = knobs.add (new Slider());
            knob->getProperties().set ("knobIndex", knobs.size() - 1);   // colore della manopola (Look::knobColours)
            knob->setLookAndFeel (&knobLook);
            knob->setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
            knob->setRotaryParameters (PedalArt::startAngle, PedalArt::endAngle, true);
            knob->setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
            knob->setRange (param->range.start, param->range.end, 0.1);
            knob->setDoubleClickReturnValue (true, param->getDefaultRealValue());
            knob->setMouseDragSensitivity (300);
            knob->setTitle (param->getName (32));
            knob->setValue (param->get(), dontSendNotification);
            knob->onDragStart  = [param] { param->beginChangeGesture(); };
            knob->onDragEnd    = [param] { param->endChangeGesture(); };
            knob->onValueChange = [this, knob, param]
            {
                param->set ((float) knob->getValue());
                repaint();
            };
            addAndMakeVisible (knob);
        }

        for (auto* param : pedal.getFaders())
        {
            auto* fader = faders.add (new Slider());
            fader->setLookAndFeel (&knobLook);
            fader->setSliderStyle (Slider::LinearVertical);
            fader->setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
            fader->setRange (param->range.start, param->range.end, 0.1);
            fader->setSliderSnapsToMousePosition (false);   // si trascina il cappuccio, un tocco non lo fa saltare
            fader->setDoubleClickReturnValue (true, param->getDefaultRealValue());
            fader->setTitle (param->getName (32));
            fader->setValue (param->get(), dontSendNotification);
            fader->onDragStart  = [param] { param->beginChangeGesture(); };
            fader->onDragEnd    = [param] { param->endChangeGesture(); };
            fader->onValueChange = [this, fader, param]
            {
                param->set ((float) fader->getValue());
                repaint();
            };
            addAndMakeVisible (fader);
        }

        for (auto& s : pedal.getSelectors())
            addAndMakeVisible (selectors.add (new PedalSelector (s, look)));

        for (auto* param : pedal.getSwitches())
        {
            auto* sw = switches.add (new PedalSwitch (param->getName (32), look));
            sw->setToggleState (param->isOn(), dontSendNotification);
            sw->onClick = [param, sw]
            {
                param->beginChangeGesture();
                param->set (sw->getToggleState() ? 1.0f : 0.0f);
                param->endChangeGesture();
            };
            addAndMakeVisible (sw);
        }

        // pannello laterale (es. le voci del Vocal Harmonizer): stessi comandi, fuori dal corpo del pedale
        for (auto& c : pedal.getPanelControls())
        {
            numGroups = jmax (numGroups, c.group + 1);
            if (c.isSelector())
            {
                auto* sel = panelSelectors.add (new PedalSelector ({ c.parameter, c.choices }, look));
                sel->setButtonText (String());   // il valore dice già cosa è (o il titolo della colonna)
                addAndMakeVisible (sel);
                continue;
            }

            auto* param = c.parameter;
            auto* knob = panelKnobs.add (new Slider());
            knob->setLookAndFeel (&knobLook);
            knob->setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
            knob->setRotaryParameters (PedalArt::startAngle, PedalArt::endAngle, true);
            knob->setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
            knob->setRange (param->range.start, param->range.end, 0.1);
            knob->setDoubleClickReturnValue (true, param->getDefaultRealValue());
            knob->setMouseDragSensitivity (300);
            knob->setTitle (param->getName (32));
            knob->setValue (param->get(), dontSendNotification);
            knob->onDragStart  = [param] { param->beginChangeGesture(); };
            knob->onDragEnd    = [param] { param->endChangeGesture(); };
            knob->onValueChange = [this, knob, param]
            {
                param->set ((float) knob->getValue());
                repaint (panelArea.toNearestInt());
            };
            addAndMakeVisible (knob);
        }

        if (! pedal.getFactoryPresets().empty())
        {
            presetBar = std::make_unique<PedalPresetBar> (pedal, look);
            addAndMakeVisible (*presetBar);
        }

        startTimerHz (10);   // parametri cambiati da fuori (preset, MIDI)
        setSize ((int) PedalArt::width + (numGroups > 0 ? panelColumn * numGroups + 2 * panelMargin : 0), (int) PedalArt::height);
    }

    ~PedalEditor() override
    {
        pedal.editorClosed();
        for (auto* k : knobs)
            k->setLookAndFeel (nullptr);
        for (auto* f : faders)
            f->setLookAndFeel (nullptr);
        for (auto* k : panelKnobs)
            k->setLookAndFeel (nullptr);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (Palette::panel);
        g.drawImage (enclosure, juce::Rectangle<float> (PedalArt::width, PedalArt::height));
        PedalArt::drawLed (g, layout.led, true, look);   // la finestra è aperta solo sui posti caricati

        // valori delle manopole (l'unica scritta che cambia)
        for (int i = 0; i < knobs.size(); ++i)
        {
            g.setColour (look.ink.withAlpha (0.65f));
            g.setFont (Fonts::mono (15.0f));
            g.drawText (String (knobs[i]->getValue(), 1), PedalArt::valueArea (knobs[i]->getBounds().toFloat()),
                        Justification::centred);
        }
        for (auto* f : faders)
        {
            const double v = f->getValue();
            g.setColour (look.ink.withAlpha (0.65f));
            g.setFont (Fonts::mono (13.0f));
            g.drawText ((v > 0.05 ? "+" : "") + String (v, 1), PedalArt::faderValueArea (f->getBounds().toFloat().reduced (0.0f, (float) faderMargin)),
                        Justification::centred);
        }

        if (numGroups > 0)
            paintPanel (g);
    }

    void paintPanel (Graphics& g)
    {
        // pannello come il fondo del pedale, più scuro; righe di stato, colonne con il titolo
        g.setColour (look.enclosureBottom.darker (0.55f));
        g.fillRect (panelArea);
        g.setColour (look.ink.withAlpha (0.15f));
        g.drawVerticalLine ((int) panelArea.getX(), panelArea.getY(), panelArea.getBottom());

        shownStatus = pedal.getPanelStatus();
        g.setColour (look.ink.withAlpha (0.85f));
        g.setFont (Fonts::mono (14.0f));
        g.drawFittedText (shownStatus, statusArea().toNearestInt(), Justification::centredLeft, 2);

        for (int group = 0; group < numGroups; ++group)
        {
            const auto column = columnArea (group);
            g.setColour (look.ink.withAlpha (0.08f));
            g.fillRoundedRectangle (column.reduced (4.0f, 0.0f), 8.0f);
            g.setColour (look.ink);
            g.setFont (Fonts::display (16.0f));
            g.drawText (pedal.getPanelGroupName (group), column.withHeight (34.0f), Justification::centred);
        }

        const auto& controls = pedal.getPanelControls();
        int k = 0;
        for (auto& c : controls)
        {
            if (c.isSelector())
                continue;
            auto* knob = panelKnobs[k++];
            const auto b = knob->getBounds().toFloat();
            g.setColour (look.ink.withAlpha (0.7f));
            g.setFont (Fonts::display (13.0f));
            // "V1 Level" -> "LEVEL": la colonna ha già il nome del gruppo
            auto name = c.parameter->getName (32);
            if (c.group >= 0 && name.startsWithChar ('V') && CharacterFunctions::isDigit (name[1]))
                name = name.fromFirstOccurrenceOf (" ", false, false);
            g.drawText (name.toUpperCase(), b.withY (b.getY() - 20.0f).withHeight (18.0f).expanded (20.0f, 0.0f),
                        Justification::centred);
            g.setColour (look.ink.withAlpha (0.65f));
            g.setFont (Fonts::mono (13.0f));
            g.drawText (pedal.getPanelValueText (c), b.withY (b.getBottom() + 1.0f).withHeight (17.0f).expanded (20.0f, 0.0f),
                        Justification::centred);
        }
    }

    void resized() override
    {
        layout = PedalArt::layout (pedal);

        for (int i = 0; i < knobs.size(); ++i)
            knobs[i]->setBounds (layout.knobs[(size_t) i].getSmallestIntegerContainer());

        for (int i = 0; i < faders.size(); ++i)
            faders[i]->setBounds (layout.faders[(size_t) i].expanded (0.0f, (float) faderMargin).getSmallestIntegerContainer());

        Array<Component*> row;
        for (auto* s : selectors) row.add (s);
        for (auto* s : switches)  row.add (s);
        for (int i = 0; i < row.size(); ++i)
            row[i]->setBounds (layout.buttons[(size_t) i].toNearestInt());

        enclosure = PedalArt::renderEnclosure (pedal, cacheScale, presetBar == nullptr);
        if (presetBar != nullptr)
            presetBar->setBounds (juce::Rectangle<float> (presetWidth, presetHeight).withCentre (layout.footswitch.getCentre()).toNearestInt());

        if (numGroups > 0)
        {
            panelArea = juce::Rectangle<float> (PedalArt::width, 0.0f, (float) getWidth() - PedalArt::width, (float) getHeight());
            const auto& controls = pedal.getPanelControls();
            std::vector<int> knobsInGroup ((size_t) numGroups, 0), placed ((size_t) numGroups, 0);
            for (auto& c : controls)
                if (! c.isSelector())
                    ++knobsInGroup[(size_t) c.group];

            int k = 0, sIndex = 0, headerIndex = 0;
            for (auto& c : controls)
            {
                if (c.group < 0)
                {
                    // in cima, sotto la riga di stato, da sinistra
                    const auto header = panelArea.reduced ((float) panelMargin, 0.0f).withTrimmedTop (headerTop).withHeight (40.0f);
                    panelSelectors[sIndex++]->setBounds (header.withX (header.getX() + 6.0f + (float) headerIndex++ * 300.0f).withWidth (288.0f).toNearestInt());
                    continue;
                }
                const auto column = columnArea (c.group);
                if (c.isSelector())
                {
                    panelSelectors[sIndex++]->setBounds (column.withTrimmedTop (38.0f).withHeight (40.0f).reduced (10.0f, 0.0f).toNearestInt());
                    continue;
                }
                // manopole in colonna sotto il selettore: nome sopra, valore sotto
                const auto area = column.withTrimmedTop (96.0f).withTrimmedBottom (8.0f);
                const float cell = area.getHeight() / (float) jmax (1, knobsInGroup[(size_t) c.group]);
                const float size = jmin (72.0f, cell - 44.0f);
                const auto centre = juce::Point<float> (area.getCentreX(), area.getY() + cell * ((float) placed[(size_t) c.group]++ + 0.5f) + 2.0f);
                panelKnobs[k++]->setBounds (juce::Rectangle<float> (size, size).withCentre (centre).toNearestInt());
            }
        }
    }

    juce::Rectangle<float> statusArea() const
    {
        return panelArea.reduced ((float) panelMargin + 6.0f, 0.0f).withTrimmedTop (8.0f).withHeight (40.0f);
    }

    juce::Rectangle<float> columnArea (int group) const
    {
        return { panelArea.getX() + (float) panelMargin + (float) (group * panelColumn), panelArea.getY() + columnsTop,
                 (float) panelColumn, panelArea.getHeight() - columnsTop - (float) panelMargin };
    }

private:
    static constexpr float cacheScale = 2.0f;   // il corpo è disegnato una volta, a doppia risoluzione

    void timerCallback() override
    {
        pedal.editorTick();
        bool changed = false;
        for (int i = 0; i < knobs.size(); ++i)
        {
            const double v = pedal.getKnobDisplayValue (i);
            if (! knobs[i]->isMouseButtonDown() && ! approximatelyEqual (knobs[i]->getValue(), v))
            {
                knobs[i]->setValue (v, dontSendNotification);
                changed = true;
            }
        }

        for (int i = 0; i < faders.size(); ++i)
        {
            const double v = pedal.getFaders()[i]->get();
            if (! faders[i]->isMouseButtonDown() && ! approximatelyEqual (faders[i]->getValue(), v))
            {
                faders[i]->setValue (v, dontSendNotification);
                changed = true;
            }
        }

        for (int i = 0; i < switches.size(); ++i)
            switches[i]->setToggleState (pedal.getSwitches()[i]->isOn(), dontSendNotification);
        for (auto* s : selectors)
            s->sync();

        // pannello laterale: comandi cambiati da fuori e riga di stato (tonalità, accordo, LEARN)
        int k = 0;
        for (auto& c : pedal.getPanelControls())
        {
            if (c.isSelector())
                continue;
            auto* knob = panelKnobs[k++];
            if (! knob->isMouseButtonDown() && ! approximatelyEqual (knob->getValue(), (double) c.parameter->get()))
            {
                knob->setValue (c.parameter->get(), dontSendNotification);
                changed = true;
            }
        }
        for (auto* s : panelSelectors)
            s->sync();
        if (presetBar != nullptr)
            presetBar->sync();
        if (numGroups > 0 && pedal.getPanelStatus() != shownStatus)
            repaint (statusArea().toNearestInt());

        if (changed)
            repaint();
    }

    PedalProcessor& pedal;
    PedalProcessor::Look look;
    PedalKnobLook knobLook;
    OwnedArray<Slider> knobs, faders;
    OwnedArray<PedalSwitch> switches;
    OwnedArray<PedalSelector> selectors;
    PedalArt::Layout layout;
    Image enclosure;
    std::unique_ptr<PedalPresetBar> presetBar;
    static constexpr float presetWidth = 320.0f, presetHeight = 60.0f;

    static constexpr int panelColumn = 150, panelMargin = 14;
    static constexpr float headerTop = 50.0f, columnsTop = 104.0f;
    OwnedArray<Slider> panelKnobs;
    OwnedArray<PedalSelector> panelSelectors;
    int numGroups = 0;
    juce::Rectangle<float> panelArea;
    String shownStatus;
};

AudioProcessorEditor* PedalProcessor::createEditor()
{
    return new PedalEditor (*this);
}
