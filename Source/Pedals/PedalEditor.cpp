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
                               float start, float end, Slider&) override
        {
            const auto box = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
            const float size = jmin (box.getWidth(), box.getHeight());
            PedalArt::drawKnob (g, box.withSizeKeepingCentre (size, size), pos, look);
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
        g.setColour (look.ink.withAlpha (0.7f));
        g.setFont (Fonts::display (14.0f));
        g.drawText (getButtonText().toUpperCase(), text, Justification::centredLeft);
        g.setColour (look.ink);
        g.setFont (Fonts::mono (16.0f));
        shown = selector.getIndex();
        g.drawText (selector.choices[shown], text, Justification::centredRight);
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

        startTimerHz (10);   // parametri cambiati da fuori (preset, MIDI)
        setSize ((int) PedalArt::width, (int) PedalArt::height);
    }

    ~PedalEditor() override
    {
        for (auto* k : knobs)
            k->setLookAndFeel (nullptr);
        for (auto* f : faders)
            f->setLookAndFeel (nullptr);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (Palette::panel);
        g.drawImage (enclosure, getLocalBounds().toFloat());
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

        enclosure = PedalArt::renderEnclosure (pedal, cacheScale);
    }

private:
    static constexpr float cacheScale = 2.0f;   // il corpo è disegnato una volta, a doppia risoluzione

    void timerCallback() override
    {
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
};

AudioProcessorEditor* PedalProcessor::createEditor()
{
    return new PedalEditor (*this);
}
