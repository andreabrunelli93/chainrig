#include "MainComponent.h"
#include "NamProcessor.h"
#include "BuiltIns.h"
#include "PluginChooser.h"
#include "SetlistEditor.h"
#include "BinaryData.h"
#include "SlotArt.h"
#include "Pedals/PedalArt.h"

using namespace juce;

//==============================================================================
namespace
{
    String twoDigits (int n)   { return String (n).paddedLeft ('0', 2); }

    /** "slots 01 · 02", "slot 03" oppure "no slots". */
    String describeSlots (Array<int> slots)
    {
        if (slots.isEmpty())
            return "no slots";

        slots.sort();
        StringArray parts;
        for (auto s : slots)
            parts.add (twoDigits (s + 1));

        return (slots.size() == 1 ? "slot " : "slots ") + parts.joinIntoString (String::fromUTF8 (" · "));
    }

    void drawLed (Graphics& g, Rectangle<float> led, bool on, Colour colour)
    {
        if (on)
        {
            g.setColour (colour.withAlpha (0.3f));
            g.fillEllipse (led.expanded (led.getWidth() * 0.45f));
            g.setColour (colour);
            g.fillEllipse (led);
        }
        else
        {
            g.setColour (Palette::off);
            g.drawEllipse (led.reduced (1.0f), jmax (1.5f, led.getWidth() * 0.11f));
        }
    }
}

//==============================================================================
int SlotView::slot() const   { return owner.getViewSlot (index); }

Rectangle<float> SlotView::getPedalArea() const
{
    // sotto il pedale resta una riga sottile: il cartellino dei pedali grandi ci si appoggia a cavallo
    return PedalArt::fit (getLocalBounds().toFloat().reduced (2.0f, 0.0f).withTrimmedBottom (14.0f));
}

void SlotView::paint (Graphics& g)
{
    auto& engine = owner.getEngine();
    const auto pedalArea = getPedalArea();

    if (engine.isSlotEmpty (slot()))
    {
        paintedKnobs.clear();   // niente da seguire: altrimenti il timer ridisegnerebbe di continuo
        art = {};
        artKey.clear();

        // posto libero: una sagoma scura sulla pedaliera (il cavo ci passa sotto), con il +
        const auto r = pedalArea.reduced (2.0f);
        g.setColour (Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (r, 14.0f);
        Path outline;
        outline.addRoundedRectangle (r, 14.0f);
        const float dashes[] = { 7.0f, 6.0f };
        PathStrokeType (1.5f).createDashedStroke (outline, outline, dashes, 2);
        g.setColour (Colours::white.withAlpha (0.22f));
        g.fillPath (outline);

        Icons::draw (g, Icons::Ui::plus, Rectangle<float> (26.0f, 26.0f).withCentre (r.getCentre()),
                     Colours::white.withAlpha (0.55f), 2.2f);
        g.setColour (Colours::white.withAlpha (0.35f));
        g.setFont (Fonts::mono (12.0f));
        g.drawText (twoDigits (index + 1), r.reduced (10.0f, 8.0f), Justification::topLeft);
        return;
    }

    const bool active = engine.isSlotActive (slot());
    paintArt (g, pedalArea, active);

    // nome proprio del posto: un pezzo di nastro di carta sul pedale, come sulle pedaliere vere
    // (sulle scatole neutre e sulle testate è l'unico modo di distinguerle)
    const auto custom = engine.getSlotCustomName (slot());
    const bool needsLabel = custom.isNotEmpty() || dynamic_cast<PedalProcessor*> (engine.getSlotProcessor (slot())) == nullptr;
    if (needsLabel)
    {
        const auto text = engine.getSlotName (slot()).toUpperCase();
        const auto font = Fonts::display (jlimit (10.0f, 13.0f, pedalArea.getWidth() * 0.11f));
        const float w = jmin (pedalArea.getWidth() + 16.0f, GlyphArrangement::getStringWidth (font, text) + 16.0f);
        const auto tape = Rectangle<float> (w, 20.0f).withCentre ({ pedalArea.getCentreX(), pedalArea.getBottom() - pedalArea.getHeight() * 0.3f });

        Graphics::ScopedSaveState state (g);
        g.addTransform (AffineTransform::rotation (-0.03f, tape.getCentreX(), tape.getCentreY()));
        g.setColour (Colours::black.withAlpha (0.3f));
        g.fillRect (tape.translated (0.0f, 2.0f));
        g.setColour (Colour (0xffe9dfc4).withAlpha (active ? 1.0f : 0.55f));
        g.fillRect (tape);
        g.setColour (Colour (0xff1c1a17));
        g.setFont (font);
        g.drawFittedText (text, tape.reduced (6.0f, 0.0f).toNearestInt(), Justification::centred, 1, 0.6f);
    }

    // pedali grandi (della stessa catena) che comandano questo posto
    StringArray controllers;
    for (int b = 0; b < Engine::numButtons; ++b)
        if (engine.getButton (owner.getViewButton (b)).slots.contains (slot()))
            controllers.add (String (b + 1));

    if (! controllers.isEmpty())
    {
        const String text = "SW " + controllers.joinIntoString (" + ");
        const auto font = Fonts::display (11.0f);
        const float w = GlyphArrangement::getStringWidth (font, text) + 18.0f;
        const auto chip = Rectangle<float> (w, 18.0f).withCentre ({ pedalArea.getCentreX(), pedalArea.getBottom() + 5.0f });
        g.setColour (active ? owner.getColours().accent : Palette::off);
        g.fillRoundedRectangle (chip, 9.0f);
        g.setColour (active ? Palette::background : Palette::textDim);
        g.setFont (font);
        g.drawText (text, chip, Justification::centred);
    }
}

void SlotView::paintArt (Graphics& g, Rectangle<float> area, bool active)
{
    auto& engine = owner.getEngine();
    auto* processor = engine.getSlotProcessor (slot());
    const auto kind = engine.getSlotKind (slot());
    const float pixelScale = g.getInternalContext().getPhysicalPixelScaleFactor();
    const auto fitted = PedalArt::fit (area);
    const String size = String (roundToInt (fitted.getWidth() * pixelScale)) + "x" + String (roundToInt (fitted.getHeight() * pixelScale));

    // spento o in bypass: il disegno resta, ingrigito; sotto una sagoma piena, così il cavo
    // della pedaliera non si vede attraverso il pedale
    if (! active)
    {
        const float k = fitted.getWidth() / PedalArt::width;
        g.setColour (Colour (0xff26272a));
        g.fillRoundedRectangle (fitted.reduced (12.0f * k, 6.0f * k), 20.0f * k);
        g.beginTransparencyLayer (0.42f);
    }

    if (auto* pedal = dynamic_cast<PedalProcessor*> (processor))
    {
        const auto key = "pedal:" + pedal->getInfo().identifier + ":" + size;
        if (key != artKey || ! art.isValid())
        {
            art = PedalArt::renderEnclosure (*pedal, fitted.getHeight() * pixelScale / PedalArt::height);
            artKey = key;
        }
        PedalArt::drawThumbnail (g, *pedal, art, fitted, active);
        paintedKnobs = getKnobState();
    }
    else
    {
        // nell'ordine: il produttore (es. le catture TONE3000), NAM integrato o tipo amp/IR, gli altri
        auto choice = SlotArt::forManufacturer (engine.getSlotManufacturer (slot()), engine.getSlotPluginName (slot()));
        if (! choice.has_value())
            choice = (dynamic_cast<NamProcessor*> (processor) != nullptr || kind == Engine::SlotKind::amp
                      || kind == Engine::SlotKind::ir) ? SlotArt::Art::ampCab : SlotArt::Art::generic;

        const auto key = "art:" + String ((int) *choice) + ":" + String ((int) kind) + ":" + size;
        if (key != artKey || ! art.isValid())
        {
            art = SlotArt::render (*choice, kind, roundToInt (fitted.getWidth() * pixelScale),
                                   roundToInt (fitted.getHeight() * pixelScale));
            artKey = key;
        }
        g.drawImage (art, fitted, RectanglePlacement::stretchToFit);
        paintedKnobs.clear();
    }

    if (! active)
        g.endTransparencyLayer();
}

String SlotView::getKnobState() const
{
    String state;
    if (auto* pedal = dynamic_cast<PedalProcessor*> (owner.getEngine().getSlotProcessor (slot())))
    {
        for (int i = 0; i < pedal->getKnobs().size(); ++i)
            state << String (pedal->getKnobDisplayValue (i), 2) << ";";
        for (auto* f : pedal->getFaders())
            state << String (f->get(), 2) << ";";
    }
    return state;
}

void SlotView::repaintIfKnobsChanged()
{
    if (getKnobState() != paintedKnobs)
        repaint();
}

void SlotView::mouseDown (const MouseEvent&)
{
    dragging = false;
    stopTimer();   // secondo clic: il doppio clic arriva dopo il rilascio
}

void SlotView::mouseDrag (const MouseEvent& e)
{
    if (owner.getEngine().isSlotEmpty (slot()))
        return;

    if (! dragging && e.getDistanceFromDragStart() > 12)
    {
        dragging = true;
        stopTimer();
        owner.slotDragStarted (index, e.getMouseDownPosition());
    }

    if (dragging)
        owner.slotDragged (e.getEventRelativeTo (&owner).getPosition());
}

void SlotView::mouseUp (const MouseEvent& e)
{
    if (dragging)
    {
        dragging = false;
        owner.slotDropped();
        return;
    }

    if (! e.mouseWasClicked())
        return;

    // Col dito (Surface) e sui posti vuoti il menu arriva subito. Col mouse su un posto occupato aspetta
    // il tempo del doppio clic: se arriva il secondo clic si apre l'editor e il menu non compare.
    if (e.source.isTouch() || e.mods.isPopupMenu() || owner.getEngine().isSlotEmpty (slot()))
    {
        stopTimer();
        owner.showSlotMenu (slot());
    }
    else if (e.getNumberOfClicks() < 2)
    {
        startTimer (MouseEvent::getDoubleClickTimeout());
    }
}

void SlotView::mouseDoubleClick (const MouseEvent& e)
{
    stopTimer();

    if (e.source.isTouch() || owner.getEngine().isSlotEmpty (slot()))
        return;

    owner.openSlotEditor (slot());
}

void SlotView::timerCallback()
{
    stopTimer();
    owner.showSlotMenu (slot());
}

String SlotView::getTooltip()
{
    // prima riga = titolo del suggerimento (StageLookAndFeel::drawTooltip)
    auto& engine = owner.getEngine();
    const auto title = (owner.getViewChain() == Engine::voiceChain ? "Voice slot " : "Slot ") + String (index + 1);

    if (engine.isSlotEmpty (slot()))
        return title + String::fromUTF8 (" · empty\nClick to add a built-in effect or one of your plugins.");

    String state;
    if (engine.getSlotUserBypass (slot()))
        state = " (bypassed)";
    else if (! engine.isSlotActive (slot()))
        state = " (switched off by a pedal)";

    return title + String::fromUTF8 (" · ") + engine.getSlotName (slot()) + state
         + "\nDouble-click: open the editor.\nClick: menu (bypass, rename, type, replace, remove).\nDrag: move it along the chain.";
}

//==============================================================================
void BigButton::paint (Graphics& g)
{
    auto& engine = owner.getEngine();
    const auto& button = engine.getButton (this->button());
    const auto colours = owner.getColours();
    auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    const bool on   = button.active;
    const bool edit = owner.isEditMode();

    if (on)
        g.setGradientFill (ColourGradient (colours.warm, 0.0f, bounds.getY(), owner.getViewChain() == Engine::voiceChain ? Colour (0xff0d121c) : Colour (0xff16140f),
                                           0.0f, bounds.getBottom(), false));
    else
        g.setColour (Palette::cardOff);

    g.fillRoundedRectangle (bounds, 18.0f);
    g.setColour (edit ? colours.accent : (on ? colours.warmBorder : Palette::border));
    g.drawRoundedRectangle (bounds, 18.0f, edit ? 2.0f : 1.0f);

    const float labelH = jlimit (22.0f, 36.0f, bounds.getHeight() * 0.18f);
    const float blockH = 18.0f + 14.0f + labelH + 14.0f + 14.0f;
    float y = bounds.getCentreY() - blockH * 0.5f;

    drawLed (g, Rectangle<float> (18.0f, 18.0f).withCentre ({ bounds.getCentreX(), y + 9.0f }), on, colours.accent);
    y += 18.0f + 14.0f;

    const bool unassigned = (button.mode == Engine::ButtonMode::toggle || button.mode == Engine::ButtonMode::hold)
                         && button.slots.isEmpty();
    g.setColour (on ? Colour (0xfff6efe2) : (unassigned && ! edit ? Palette::off : Palette::textDim));
    g.setFont (Fonts::display (labelH));
    g.drawFittedText (engine.getButtonDisplayName (this->button()).toUpperCase(),
                      Rectangle<float> (bounds.getX() + 12.0f, y, bounds.getWidth() - 24.0f, labelH + 4.0f).toNearestInt(),
                      Justification::centred, 1, 0.45f);
    y += labelH + 14.0f;

    const bool isScene = button.mode == Engine::ButtonMode::scene;
    const bool isKill  = button.mode == Engine::ButtonMode::kill;
    const bool isHold  = button.mode == Engine::ButtonMode::hold;

    // numeri dei posti come sullo schermo (1-10 in ogni catena)
    Array<int> localSlots;
    for (auto slot : button.slots)
        localSlots.add (slot - Engine::firstSlot (Engine::chainOfButton (this->button())));

    const String what = isScene ? "scene  " + String::fromUTF8 ("·  ") + String (button.sceneOn.size()) + " on"
                                : (isKill ? String ("hold to mute")
                                          : (isHold ? "hold: " + describeSlots (localSlots) : describeSlots (localSlots)));
    String sub;
    if (edit)
        sub = (! isScene && ! isKill && button.slots.isEmpty()) ? String ("tap to assign slots")
                                                    : what + String::fromUTF8 ("  ·  tap to edit");
    else if (const int cc = engine.getButtonCC (this->button()); cc >= 0)
        sub = what + String::fromUTF8 ("  ·  CC ") + String (cc);
    else
        sub = what;   // pedale senza CC (voce, finché non lo imposti)

    if (unassigned && ! edit)
        sub = "tap EDIT to assign";   // altrimenti l'etichetta (BOOST...) sembra un comando che non fa niente

    g.setColour (edit ? colours.accent : (on ? colours.warmText : Palette::textFaint));
    g.setFont (Fonts::mono (12.0f));
    g.drawText (sub, Rectangle<float> (bounds.getX() + 8.0f, y, bounds.getWidth() - 16.0f, 16.0f), Justification::centred, true);
}

int BigButton::button() const   { return owner.getViewButton (index); }

void BigButton::mouseDown (const MouseEvent&)
{
    owner.bigButtonPressed (button());
}

void BigButton::mouseUp (const MouseEvent&)
{
    owner.bigButtonReleased (button());
}

String BigButton::getTooltip()
{
    auto& engine = owner.getEngine();
    const auto& b = engine.getButton (button());
    const int first = Engine::firstSlot (Engine::chainOfButton (button()));
    const auto title = "Footswitch " + String (index + 1);
    const int cc = engine.getButtonCC (button());
    const auto midi = cc >= 0 ? " MIDI: CC " + String (cc) + "." : String();

    if (owner.isEditMode())
        return title + "\nTap to choose the slots it switches, rename it, or make it a scene, a kill switch or a hold switch.";

    if (b.mode == Engine::ButtonMode::kill)
        return title + String::fromUTF8 (" · kill switch\nMutes the input while you hold it; delays and reverbs keep ringing.") + midi;

    if (b.mode == Engine::ButtonMode::hold)
        return title + String::fromUTF8 (" · hold\nIts slots play only while you hold it (a glitch pedal glitches while held).") + midi;

    if (b.mode == Engine::ButtonMode::scene)
        return title + String::fromUTF8 (" · scene\nTurns its set of slots on and the others off in one go.") + midi
             + "\nUse EDIT to change it.";

    if (b.slots.isEmpty())
        return title + String::fromUTF8 (" · not assigned\nIt does nothing yet. Tap EDIT (top right), then this footswitch, "
                                         "to choose which slots it turns on and off.") + midi;

    Array<int> local;
    for (auto s : b.slots)
        local.add (s - first);

    return title + String::fromUTF8 (" · ") + engine.getButtonDisplayName (button())
         + "\nTurns " + describeSlots (local) + " on and off." + midi + "\nUse EDIT to change it.";
}

//==============================================================================
void PresetSelector::setPreset (const String& newName, const String& newPosition, bool newUnsaved)
{
    if (newName == name && newPosition == position && newUnsaved == unsaved)
        return;

    name = newName;
    position = newPosition;
    unsaved = newUnsaved;
    repaint();
}

void PresetSelector::setAccent (Colour newAccent)
{
    if (newAccent != accent)
    {
        accent = newAccent;
        repaint();
    }
}

int PresetSelector::zoneAt (Point<int> p) const
{
    if (p.x < 64)               return -1;
    if (p.x > getWidth() - 64)  return 1;
    return 0;
}

void PresetSelector::mouseDown (const MouseEvent& e)
{
    pressedZone = zoneAt (e.getPosition());
    repaint();
}

void PresetSelector::mouseUp (const MouseEvent& e)
{
    const int zone = pressedZone;
    pressedZone = -2;
    repaint();

    if (! getLocalBounds().contains (e.getPosition()) || zoneAt (e.getPosition()) != zone)
        return;

    if (zone == -1 && onPrev) onPrev();
    if (zone == 1  && onNext) onNext();
    if (zone == 0  && onMenu) onMenu();
}

void PresetSelector::paint (Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (0.5f);

    g.setColour (Palette::panel);
    g.fillRoundedRectangle (bounds, 14.0f);

    if (pressedZone >= -1)
    {
        auto zone = pressedZone == -1 ? bounds.withWidth (64.0f)
                  : pressedZone == 1  ? bounds.withLeft (bounds.getRight() - 64.0f)
                                      : bounds.reduced (64.0f, 0.0f);
        g.saveState();
        Path clip;
        clip.addRoundedRectangle (bounds, 14.0f);
        g.reduceClipRegion (clip);
        g.setColour (Palette::panelLight);
        g.fillRect (zone);
        g.restoreState();
    }

    g.setColour (Palette::border);
    g.drawRoundedRectangle (bounds, 14.0f, 1.0f);
    g.drawVerticalLine (64, bounds.getY(), bounds.getBottom());
    g.drawVerticalLine (getWidth() - 65, bounds.getY(), bounds.getBottom());

    Icons::draw (g, Icons::Ui::prev, Rectangle<float> (22.0f, 22.0f).withCentre ({ 32.0f, bounds.getCentreY() }), Palette::text);
    Icons::draw (g, Icons::Ui::next, Rectangle<float> (22.0f, 22.0f).withCentre ({ bounds.getRight() - 32.0f, bounds.getCentreY() }), Palette::text);

    auto text = bounds.reduced (84.0f, 10.0f);
    auto topLine = text.removeFromTop (16.0f);
    g.setColour (Palette::textDim);
    g.setFont (Fonts::mono (11.0f));
    const float positionW = jmin (topLine.getWidth() - (unsaved ? 90.0f : 0.0f),
                                  GlyphArrangement::getStringWidth (Fonts::mono (11.0f), position));
    g.drawText (position, topLine.withWidth (positionW + 2.0f), Justification::centredLeft, true);

    if (unsaved)
    {
        const float x = topLine.getX() + positionW + 10.0f;
        g.setColour (accent);
        g.drawText (String::fromUTF8 ("·  UNSAVED"), topLine.withLeft (x), Justification::centredLeft);
    }

    auto nameArea = text;
    if (unsaved)   // pallino ambra prima del nome
    {
        auto dot = nameArea.removeFromLeft (18.0f);
        g.setColour (accent);
        g.fillEllipse (Rectangle<float> (9.0f, 9.0f).withCentre ({ dot.getX() + 4.5f, dot.getCentreY() }));
    }

    g.setColour (Palette::text);
    g.setFont (Fonts::display (22.0f));
    g.drawFittedText (name.toUpperCase(), nameArea.toNearestInt(), Justification::centredLeft, 1, 0.7f);
}

//==============================================================================
void StatusDisplay::setLines (const String& first, const String& second, bool highlightFirst, bool highlightSecond)
{
    if (first == line1 && second == line2 && highlightFirst == highlighted && highlightSecond == secondHighlighted)
        return;

    line1 = first;
    line2 = second;
    highlighted = highlightFirst;
    secondHighlighted = highlightSecond;
    setMouseCursor (highlightSecond ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
    repaint();
}

void StatusDisplay::mouseUp (const MouseEvent& e)
{
    if (secondHighlighted && e.mouseWasClicked() && onClick != nullptr)
        onClick();
}

void StatusDisplay::paint (Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (8.0f, 0.0f);
    auto top = area.removeFromTop (area.getHeight() * 0.5f);

    g.setFont (Fonts::mono (12.0f));
    g.setColour (highlighted ? Palette::accent : Palette::text);
    g.drawText (line1, top.withTrimmedBottom (2.0f), Justification::bottomRight, true);
    g.setColour (secondHighlighted ? Palette::accent : Palette::textDim);
    g.drawText (line2, area.withTrimmedTop (2.0f), Justification::topRight, true);
}

//==============================================================================
void ChainSwitch::setState (int shownChain, bool voiceMuted, bool voiceConnected)
{
    if (shownChain == shown && voiceMuted == muted && voiceConnected == connected)
        return;

    shown = shownChain;
    muted = voiceMuted;
    connected = voiceConnected;
    repaint();
}

void ChainSwitch::mouseDown (const MouseEvent& e)
{
    const int chain = e.x < getWidth() / 2 ? Engine::guitarChain : Engine::voiceChain;
    if (onSelect != nullptr)
        onSelect (chain);
}

void ChainSwitch::paint (Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Palette::panel);
    g.fillRoundedRectangle (bounds, 14.0f);

    for (int chain = 0; chain < Engine::numChains; ++chain)
    {
        const bool isVoice = chain == Engine::voiceChain;
        auto half = isVoice ? bounds.withLeft (bounds.getCentreX()) : bounds.withRight (bounds.getCentreX());
        const bool on = chain == shown;
        const auto colours = Palette::forChain (chain);

        if (on)
        {
            g.setColour (colours.warm);
            g.fillRoundedRectangle (half.reduced (3.0f), 11.0f);
            g.setColour (colours.accent);
            g.drawRoundedRectangle (half.reduced (3.0f), 11.0f, 1.5f);
        }

        // icona e nome, più una riga piccola sulla voce (muta / senza ingresso)
        const String status = ! isVoice ? String() : (muted ? String ("MUTED") : (connected ? String() : String ("NO INPUT")));
        const auto font = Fonts::display (14.0f);
        const String label = isVoice ? "VOICE" : "GUITAR";
        const float contentW = 22.0f + 8.0f + GlyphArrangement::getStringWidth (font, label);
        auto content = half.withSizeKeepingCentre (contentW, status.isEmpty() ? 22.0f : 38.0f);
        auto top = content.removeFromTop (22.0f);

        const auto textColour = on ? colours.accent : Palette::textDim;
        Icons::draw (g, isVoice ? Icons::Ui::mic : Icons::Ui::guitar, top.removeFromLeft (22.0f), textColour, 1.8f);
        top.removeFromLeft (8.0f);
        g.setColour (textColour);
        g.setFont (font);
        g.drawText (label, top, Justification::centredLeft);

        if (status.isNotEmpty())
        {
            g.setColour (muted ? Palette::danger : Palette::textFaint);
            g.setFont (Fonts::display (10.0f));
            g.drawText (status, content.withTrimmedTop (2.0f), Justification::centred);
        }
    }

    g.setColour (Palette::border);
    g.drawRoundedRectangle (bounds, 14.0f, 1.0f);
}

//==============================================================================
void TunerOverlay::visibilityChanged()
{
    if (isVisible())
    {
        history.assign (engine.getTuner().getSampleRateForAnalysis() > 50000.0 ? 4096 : 2048, 0.0f);
        incoming.assign (16384, 0.0f);
        recent.clear();
        displayFreq = 0.0f;
        startTimerHz (20);
    }
    else
    {
        stopTimer();
    }
}

void TunerOverlay::timerCallback()
{
    auto& tuner = engine.getTuner();
    const int got = tuner.pull (incoming.data(), (int) incoming.size());

    if (got > 0)
    {
        const int n = (int) history.size();
        if (got >= n)
        {
            std::copy (incoming.begin() + (got - n), incoming.begin() + got, history.begin());
        }
        else
        {
            std::move (history.begin() + got, history.end(), history.begin());
            std::copy (incoming.begin(), incoming.begin() + got, history.end() - got);
        }
    }

    const float freq = detectPitchYin (history.data(), (int) history.size(), tuner.getSampleRateForAnalysis());

    if (freq > 0.0f)
    {
        framesWithoutSignal = 0;
        recent.add (freq);
        if (recent.size() > 5)
            recent.remove (0);

        auto sorted = recent;
        sorted.sort();
        displayFreq = sorted[sorted.size() / 2];
    }
    else if (++framesWithoutSignal > 10)   // mezzo secondo senza segnale: svuota
    {
        recent.clear();
        displayFreq = 0.0f;
    }

    repaint();
}

void TunerOverlay::paint (Graphics& g)
{
    const auto full = getLocalBounds().toFloat();
    g.setGradientFill (ColourGradient (Colour (0xff14161a), full.getCentreX(), full.getHeight() * 0.42f,
                                       Colour (0xff070809), full.getCentreX() + full.getWidth() * 0.6f, full.getHeight() * 0.42f, true));
    g.fillAll();

    auto area = full.reduced (24.0f, 28.0f);

    // intestazione: titolo a sinistra, "uscita muta" a destra
    auto header = area.removeFromTop (40.0f);
    Icons::draw (g, Icons::Ui::tuningFork, header.removeFromLeft (20.0f).withSizeKeepingCentre (20.0f, 20.0f), Palette::textDim, 1.8f);
    header.removeFromLeft (10.0f);
    g.setColour (Palette::textDim);
    g.setFont (Fonts::display (12.0f));
    g.drawText ("TUNER", header.withWidth (200.0f), Justification::centredLeft);

    {
        const String muted ("GUITAR MUTED");   // la voce continua
        const auto font = Fonts::display (12.0f);
        const float w = GlyphArrangement::getStringWidth (font, muted) + 16.0f + 10.0f + 32.0f;
        auto pill = header.removeFromRight (w).withSizeKeepingCentre (w, 36.0f);
        g.setColour (Colour (0xff2a1412));
        g.fillRoundedRectangle (pill, 18.0f);
        g.setColour (Colour (0xff5a2620));
        g.drawRoundedRectangle (pill, 18.0f, 1.0f);
        auto inner = pill.reduced (16.0f, 0.0f);
        Icons::draw (g, Icons::Ui::mute, inner.removeFromLeft (16.0f).withSizeKeepingCentre (16.0f, 16.0f), Colour (0xffffb4a9), 2.0f);
        inner.removeFromLeft (10.0f);
        g.setColour (Colour (0xffffb4a9));
        g.setFont (font);
        g.drawText (muted, inner, Justification::centredLeft);
    }

    // pulsante in basso (tutto lo schermo chiude, ma così si vede)
    auto closeRow = area.removeFromBottom (64.0f);
    auto closeBox = closeRow.withSizeKeepingCentre (jmin (440.0f, closeRow.getWidth()), 64.0f);
    g.setColour (Palette::panel);
    g.fillRoundedRectangle (closeBox, 14.0f);
    g.setColour (Palette::borderLight);
    g.drawRoundedRectangle (closeBox, 14.0f, 1.0f);
    g.setColour (Palette::text);
    g.setFont (Fonts::display (15.0f));
    g.drawText (String::fromUTF8 ("TAP TO CLOSE  ·  CC ") + String (engine.getTunerCC()), closeBox, Justification::centred);
    area.removeFromBottom (24.0f);

    if (displayFreq <= 0.0f)
    {
        g.setColour (Palette::textDim);
        g.setFont (Fonts::display (40.0f));
        g.drawText ("PLAY A STRING", area, Justification::centred);
        return;
    }

    static const char* names[]   = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

    const double midi = 69.0 + 12.0 * std::log2 (displayFreq / 440.0);
    const int nearest = roundToInt (midi);
    const float cents = (float) ((midi - nearest) * 100.0);
    const int noteIndex = ((nearest % 12) + 12) % 12;
    const int octave = nearest / 12 - 1;
    const float absCents = std::abs (cents);
    const auto colour = absCents < 3.0f ? Palette::on : (absCents < 15.0f ? Palette::accent : Palette::danger);

    // blocco centrale: nota, valori, scala, corde
    const float noteSize = jmin (300.0f, area.getHeight() * 0.45f);
    const float blockH = noteSize * 0.86f + 18.0f + 28.0f + 40.0f + 64.0f + 26.0f + 36.0f + 44.0f;
    auto block = area.withSizeKeepingCentre (area.getWidth(), jmin (area.getHeight(), blockH));

    auto noteRow = block.removeFromTop (noteSize * 0.86f);
    {
        const String note (names[noteIndex]);
        const auto noteFont = Fonts::display (noteSize);
        const auto octFont = Fonts::display (noteSize * 0.24f, false);
        const float noteW = GlyphArrangement::getStringWidth (noteFont, note);
        const float octW = GlyphArrangement::getStringWidth (octFont, String (octave));
        const float x = noteRow.getCentreX() - (noteW + 6.0f + octW) * 0.5f;

        g.setColour (colour);
        g.setFont (noteFont);
        g.drawText (note, Rectangle<float> (noteW + 4.0f, noteRow.getHeight()).withPosition (x, noteRow.getY()),
                    Justification::centredLeft, false);
        g.setColour (Palette::textDim);
        g.setFont (octFont);
        g.drawText (String (octave), Rectangle<float> (octW + 4.0f, noteSize * 0.3f).withPosition (x + noteW + 6.0f, noteRow.getY() + noteSize * 0.08f),
                    Justification::centredLeft, false);
    }

    block.removeFromTop (18.0f);
    auto info = block.removeFromTop (28.0f);
    {
        const String left = String (displayFreq, 2) + " Hz";
        const String right = (cents >= 0.0f ? String ("+") : String (CharPointer_UTF8 ("\xe2\x88\x92")))
                                + String (std::abs (cents), 1) + " cent";
        g.setFont (Fonts::mono (20.0f));
        g.setColour (Palette::textDim);
        g.drawText (left, info.withRight (info.getCentreX() - 16.0f), Justification::centredRight);
        g.setColour (colour);
        g.drawText (right, info.withLeft (info.getCentreX() + 16.0f), Justification::centredLeft);
    }

    // scala a segmenti da -50 a +50 cent (41 segmenti da 2,5 cent)
    block.removeFromTop (40.0f);
    auto scale = block.removeFromTop (64.0f).withSizeKeepingCentre (jmin (960.0f, area.getWidth() * 0.8f), 64.0f);
    {
        constexpr int numSegments = 41;
        const float gap = 5.0f;
        const float segW = (scale.getWidth() - gap * (numSegments - 1)) / numSegments;
        const int lit = jlimit (0, numSegments - 1, roundToInt (cents / 2.5f) + numSegments / 2);

        for (int i = 0; i < numSegments; ++i)
        {
            float h = 34.0f;
            Colour c (0xff2a2d33);

            if (i == 10 || i == 30)           { h = 46.0f; c = Palette::off; }
            if (std::abs (i - lit) == 1)      { h = 40.0f; c = colour.withAlpha (0.4f); }
            if (i == numSegments / 2)         { h = 64.0f; c = Palette::text; }
            if (i == lit && i != numSegments / 2) { h = 52.0f; c = colour; }

            auto seg = Rectangle<float> (scale.getX() + (float) i * (segW + gap), scale.getCentreY() - h * 0.5f, segW, h);

            if (i == lit)
            {
                g.setColour (colour.withAlpha (0.3f));
                g.fillRoundedRectangle (seg.expanded (3.0f), 4.0f);
                if (i == numSegments / 2)
                    c = colour;   // intonato: la tacca centrale si colora
            }

            g.setColour (c);
            g.fillRoundedRectangle (seg, 2.0f);
        }

        block.removeFromTop (10.0f);
        auto labels = block.removeFromTop (16.0f).withX (scale.getX()).withWidth (scale.getWidth());
        g.setFont (Fonts::mono (13.0f));
        const char* texts[] = { "-50", "-25", "0", "+25", "+50" };
        for (int i = 0; i < 5; ++i)
        {
            const float x = labels.getX() + labels.getWidth() * (float) i / 4.0f;
            g.setColour (i == 2 ? Palette::text : Palette::textFaint);
            g.drawText (texts[i], Rectangle<float> (60.0f, labels.getHeight()).withCentre ({ x, labels.getCentreY() }), Justification::centred);
        }
    }

    // corde dell'accordatura standard: si accende quella più vicina
    block.removeFromTop (36.0f);
    {
        const int strings[] = { 40, 45, 50, 55, 59, 64 };   // E2 A2 D3 G3 B3 E4
        const float chipW = 64.0f, chipGap = 10.0f;
        auto row = block.removeFromTop (44.0f).withSizeKeepingCentre (6.0f * chipW + 5.0f * chipGap, 44.0f);

        for (int i = 0; i < 6; ++i)
        {
            auto chip = Rectangle<float> (row.getX() + (float) i * (chipW + chipGap), row.getY(), chipW, 44.0f);
            const bool match = strings[i] == nearest;

            if (match)
            {
                g.setColour (colour);
                g.fillRoundedRectangle (chip, 10.0f);
                g.setColour (Palette::background);
            }
            else
            {
                g.setColour (Palette::borderLight);
                g.drawRoundedRectangle (chip.reduced (0.5f), 10.0f, 1.0f);
                g.setColour (Palette::textDim);
            }

            g.setFont (Fonts::display (18.0f));
            g.drawText (names[strings[i] % 12], chip, Justification::centred);
        }
    }
}

void TunerOverlay::mouseUp (const MouseEvent&)
{
    engine.setTunerActive (false);
}

//==============================================================================
PluginWindow::PluginWindow (AudioProcessor& processor, std::function<void()> closeCallback)
    : DocumentWindow (processor.getName(), Palette::panel, DocumentWindow::closeButton),
      onClose (std::move (closeCallback))
{
    setUsingNativeTitleBar (true);

    AudioProcessorEditor* editor = processor.hasEditor() ? processor.createEditorAndMakeActive() : nullptr;
    if (editor == nullptr)
        editor = new GenericAudioProcessorEditor (processor);

    setContentOwned (editor, true);
    setResizable (editor->isResizable(), false);
    setAlwaysOnTop (true);   // sopra la finestra a schermo intero
    centreWithSize (getWidth(), getHeight());
    setVisible (true);
}

PluginWindow::~PluginWindow()
{
    // JUCE vuole che chi ospita l'editor lo stacchi dal processore prima di cancellarlo: senza,
    // il processore crede di averne ancora uno attivo e alla riapertura createEditorAndMakeActive()
    // restituisce nullptr (si vedeva l'editor generico)
    if (auto* editor = dynamic_cast<AudioProcessorEditor*> (getContentComponent()))
        editor->processor.editorBeingDeleted (editor);

    clearContentComponent();
}

void PluginWindow::closeButtonPressed()
{
    if (onClose != nullptr)
        onClose();   // il proprietario elimina questa finestra
}

//==============================================================================
namespace
{
    constexpr float meterFloorDb = -48.0f;
    constexpr float meterTopDb   = 0.0f;

    float dbToMeter (float db)
    {
        return jlimit (0.0f, 1.0f, (db - meterFloorDb) / (meterTopDb - meterFloorDb));
    }

    float gainToMeter (float gain)
    {
        return dbToMeter (Decibels::gainToDecibels (gain, meterFloorDb - 1.0f));
    }
}

OutputMeter::OutputMeter (Engine& e) : engine (e)
{
    volumeKnob.setRange (Engine::minOutputGainDb, Engine::maxOutputGainDb, 0.5);
    volumeKnob.setSkewFactorFromMidPoint (-12.0);   // più risoluzione vicino a 0 dB
    volumeKnob.setDoubleClickReturnValue (true, 0.0);
    volumeKnob.setMouseDragSensitivity (300);
    volumeKnob.setTitle ("Output volume");
    volumeKnob.setTooltip ("Master volume\nAfter both boards; the meter and REC follow it. Double-click: 0 dB.");
    volumeKnob.setValue (engine.getOutputGainDb(), dontSendNotification);
    volumeKnob.onValueChange = [this]
    {
        engine.setOutputGainDb ((float) volumeKnob.getValue());
        repaint (volumeTextArea.getSmallestIntegerContainer());
    };
    addAndMakeVisible (volumeKnob);

    startTimerHz (30);
}

void OutputMeter::resized()
{
    auto area = getLocalBounds().toFloat().reduced (10.0f, 12.0f);

    volumeTextArea = area.removeFromBottom (18.0f);
    volumeKnob.setBounds (area.removeFromBottom (64.0f).toNearestInt());
    area.removeFromBottom (10.0f);
    meterArea = area;
}

void OutputMeter::timerCallback()
{
    auto& recorder = engine.getRecorder();
    const auto now = Time::getMillisecondCounter();

    // barre: chitarra e voce, dopo il volume generale; picco massimo: l'uscita vera (1-2, la somma)
    const float volume = engine.getOutputGainDb() <= Engine::minOutputGainDb ? 0.0f
                                                                           : Decibels::decibelsToGain (engine.getOutputGainDb());

    for (int ch = 0; ch < 2; ++ch)
    {
        const float peak = engine.takeChainPeak (ch) * volume;

        // salita immediata, discesa graduale (circa 20 dB al secondo)
        level[ch] = jmax (peak, level[ch] * 0.86f);

        if (peak >= hold[ch] || now > holdTime[ch])
        {
            hold[ch] = peak >= hold[ch] ? peak : hold[ch] * 0.9f;
            if (peak >= hold[ch])
                holdTime[ch] = now + 1500;
        }

        maxPeak = jmax (maxPeak, recorder.takePeak (ch));
    }

    if (recorder.takeClipped())
        clipLatched = true;

    repaint();
}

void OutputMeter::mouseDown (const MouseEvent&)
{
    clipLatched = false;
    maxPeak = 0.0f;
    repaint();
}

void OutputMeter::paint (Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Palette::cardOff);
    g.fillRoundedRectangle (bounds, 16.0f);
    g.setColour (Palette::border);
    g.drawRoundedRectangle (bounds, 16.0f, 1.0f);

    // volume generale sotto la manopola
    const float volumeDb = engine.getOutputGainDb();
    g.setColour (exactlyEqual (volumeDb, 0.0f) ? Palette::textDim : Palette::accent);
    g.setFont (Fonts::mono (12.0f));
    g.drawText (volumeDb <= Engine::minOutputGainDb ? String ("muted")
                                                    : (volumeDb > 0.0f ? "+" : "") + String (volumeDb, 1) + " dB",
                volumeTextArea, Justification::centred);

    auto area = meterArea;

    // spia CLIP in alto: resta accesa finché non tocchi la barra
    auto clipBox = area.removeFromTop (36.0f);
    g.setColour (clipLatched ? Palette::danger : Colour (0xff1a1c20));
    g.fillRoundedRectangle (clipBox, 8.0f);
    if (! clipLatched)
    {
        g.setColour (Palette::off);
        g.drawRoundedRectangle (clipBox.reduced (0.5f), 8.0f, 1.0f);
    }
    g.setColour (clipLatched ? Colours::white : Palette::textDim);
    g.setFont (Fonts::display (11.0f));
    g.drawText ("CLIP", clipBox, Justification::centred);

    // picco massimo in basso
    auto valueBox = area.removeFromBottom (40.0f);
    const float maxDb = Decibels::gainToDecibels (maxPeak, -100.0f);
    g.setColour (maxDb >= 0.0f ? Palette::danger : (maxDb > -6.0f ? Palette::accent : Palette::text));
    g.setFont (Fonts::mono (15.0f));
    g.drawText (maxPeak > 0.0f ? String (maxDb, 1) : String ("-inf"),
                valueBox.removeFromTop (22.0f), Justification::centred);
    g.setColour (Palette::textFaint);
    g.setFont (Fonts::display (9.0f));
    g.drawText ("PEAK dB", valueBox, Justification::centred);

    area.removeFromTop (10.0f);
    area.removeFromBottom (10.0f);

    // due barre (G chitarra, V voce) a destra, scala a sinistra; sotto le lettere
    const float barW = 12.0f, gap = 6.0f;
    auto bars = area.removeFromRight (barW * 2.0f + gap);
    area.removeFromRight (6.0f);
    auto letters = bars.removeFromBottom (14.0f);
    area.removeFromBottom (14.0f);
    bars.removeFromBottom (2.0f);

    g.setFont (Fonts::display (9.0f));
    for (int ch = 0; ch < 2; ++ch)
    {
        g.setColour (Palette::forChain (ch).accent.withAlpha (0.8f));
        g.drawText (ch == 0 ? "G" : "V", letters.withX (letters.getX() + (float) ch * (barW + gap)).withWidth (barW),
                    Justification::centredBottom);
    }

    g.setFont (Fonts::mono (10.0f));
    for (float db : { 0.0f, -6.0f, -12.0f, -24.0f, -36.0f, -48.0f })
    {
        const float y = bars.getBottom() - dbToMeter (db) * bars.getHeight();
        g.setColour (Palette::textFaint);
        g.drawText (String ((int) db), Rectangle<float> (area.getWidth(), 12.0f).withPosition (area.getX(), y - 6.0f),
                    Justification::centredRight);
    }

    for (int ch = 0; ch < 2; ++ch)
    {
        auto bar = Rectangle<float> (bars.getX() + (float) ch * (barW + gap), bars.getY(), barW, bars.getHeight());
        g.setColour (Colour (0xff08090a));
        g.fillRoundedRectangle (bar, 3.0f);

        const float h = gainToMeter (level[ch]) * bar.getHeight();
        auto filled = bar.withTop (bar.getBottom() - h);

        // verde fino a -12, giallo fino a -3, rosso sopra
        ColourGradient gradient (Palette::danger, bar.getX(), bar.getY(), Palette::on, bar.getX(), bar.getBottom(), false);
        gradient.addColour (1.0 - dbToMeter (-3.0f),  Colour (0xfff2c14e));
        gradient.addColour (1.0 - dbToMeter (-12.0f), Palette::on);
        g.setGradientFill (gradient);
        g.fillRoundedRectangle (filled, 3.0f);

        if (hold[ch] > 0.0f)   // tenuta del picco
        {
            const float y = bar.getBottom() - gainToMeter (hold[ch]) * bar.getHeight();
            g.setColour (hold[ch] >= 1.0f ? Palette::danger : Palette::text);
            g.fillRect (bar.getX(), y - 1.0f, bar.getWidth(), 2.0f);
        }
    }
}

//==============================================================================
InputStrip::InputStrip (Engine& e) : engine (e)
{
    gainKnob.setRange (-24.0, 24.0, 0.5);
    gainKnob.setDoubleClickReturnValue (true, 0.0);
    gainKnob.setMouseDragSensitivity (300);
    gainKnob.setTitle ("Input gain");
    gainKnob.setTooltip ("Input gain\nBefore the first slot. Double-click: 0 dB.");
    gainKnob.onValueChange = [this]
    {
        engine.setInputGainDb (chain, (float) gainKnob.getValue());
        repaint();
    };
    addAndMakeVisible (gainKnob);

    muteButton.setTitle ("Input mute");
    muteButton.setTooltip ("Mute\nSilences this input; delay and reverb tails keep ringing.");
    muteButton.onClick = [this] { engine.setInputMuted (chain, ! engine.isInputMuted (chain)); };
    addAndMakeVisible (muteButton);

    refresh();
    startTimerHz (30);
}

void InputStrip::setChain (int newChain)
{
    if (newChain == chain)
        return;

    chain = newChain;
    level = hold = maxPeak = 0.0f;
    clipLatched = false;
    engine.getInputStage (chain).takeInputPeak();      // via il picco vecchio
    engine.getInputStage (chain).takeInputClipped();
    refresh();
}

void InputStrip::refresh()
{
    gainKnob.setValue (engine.getInputGainDb (chain), dontSendNotification);
    muteButton.setToggleState (engine.isInputMuted (chain), dontSendNotification);
    repaint();
}

void InputStrip::resized()
{
    auto area = getLocalBounds().toFloat().reduced (10.0f, 12.0f);

    muteButton.setBounds (area.removeFromBottom (48.0f).toNearestInt());
    area.removeFromBottom (8.0f);
    gainTextArea = area.removeFromBottom (18.0f);
    gainKnob.setBounds (area.removeFromBottom (64.0f).toNearestInt());
    area.removeFromBottom (10.0f);
    valueArea = area.removeFromBottom (40.0f);
    area.removeFromBottom (6.0f);
    meterArea = area;
}

void InputStrip::timerCallback()
{
    auto& tuner = engine.getInputStage (chain);
    const float peak = tuner.takeInputPeak();
    const auto now = Time::getMillisecondCounter();

    level = jmax (peak, level * 0.86f);

    if (peak >= hold)          { hold = peak; holdTime = now + 1500; }
    else if (now > holdTime)   { hold *= 0.9f; }

    maxPeak = jmax (maxPeak, peak);

    if (tuner.takeInputClipped())
        clipLatched = true;

    repaint (meterArea.getSmallestIntegerContainer().expanded (2));
    repaint (valueArea.getSmallestIntegerContainer());
}

void InputStrip::mouseDown (const MouseEvent&)
{
    clipLatched = false;
    maxPeak = 0.0f;
    repaint();
}

void InputStrip::paint (Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Palette::cardOff);
    g.fillRoundedRectangle (bounds, 16.0f);
    g.setColour (Palette::border);
    g.drawRoundedRectangle (bounds, 16.0f, 1.0f);

    auto area = meterArea;
    const bool muted = engine.isInputMuted (chain);
    const auto accent = Palette::forChain (chain).accent;

    // spia CLIP
    auto clipBox = area.removeFromTop (36.0f);
    g.setColour (clipLatched ? Palette::danger : Colour (0xff1a1c20));
    g.fillRoundedRectangle (clipBox, 8.0f);
    if (! clipLatched)
    {
        g.setColour (Palette::off);
        g.drawRoundedRectangle (clipBox.reduced (0.5f), 8.0f, 1.0f);
    }
    g.setColour (clipLatched ? Colours::white : Palette::textDim);
    g.setFont (Fonts::display (11.0f));
    g.drawText ("CLIP", clipBox, Justification::centred);
    area.removeFromTop (10.0f);

    // barra unica (l'ingresso è mono) a destra, scala a sinistra
    auto bar = area.removeFromRight (20.0f);
    area.removeFromRight (6.0f);

    g.setFont (Fonts::mono (10.0f));
    g.setColour (Palette::textFaint);
    for (float db : { 0.0f, -6.0f, -12.0f, -24.0f, -36.0f, -48.0f })
    {
        const float y = bar.getBottom() - dbToMeter (db) * bar.getHeight();
        g.drawText (String ((int) db), Rectangle<float> (area.getWidth(), 12.0f).withPosition (area.getX(), y - 6.0f),
                    Justification::centredRight);
    }

    g.setColour (Colour (0xff08090a));
    g.fillRoundedRectangle (bar, 3.0f);

    const float h = gainToMeter (level) * bar.getHeight();
    ColourGradient gradient (Palette::danger, bar.getX(), bar.getY(), Palette::on, bar.getX(), bar.getBottom(), false);
    gradient.addColour (1.0 - dbToMeter (-3.0f),  Colour (0xfff2c14e));
    gradient.addColour (1.0 - dbToMeter (-12.0f), Palette::on);
    g.setGradientFill (gradient);
    g.setOpacity (muted ? 0.35f : 1.0f);
    g.fillRoundedRectangle (bar.withTop (bar.getBottom() - h), 3.0f);
    g.setOpacity (1.0f);

    if (hold > 0.0f)
    {
        const float y = bar.getBottom() - gainToMeter (hold) * bar.getHeight();
        g.setColour (hold >= 1.0f ? Palette::danger : Palette::text);
        g.fillRect (bar.getX(), y - 1.0f, bar.getWidth(), 2.0f);
    }

    // picco massimo
    auto value = valueArea;
    const float maxDb = Decibels::gainToDecibels (maxPeak, -100.0f);
    g.setColour (maxDb >= 0.0f ? Palette::danger : (maxDb > -6.0f ? accent : Palette::text));
    g.setFont (Fonts::mono (15.0f));
    g.drawText (maxPeak > 0.0f ? String (maxDb, 1) : String ("-inf"),
                value.removeFromTop (22.0f), Justification::centred);
    g.setColour (Palette::textFaint);
    g.setFont (Fonts::display (9.0f));
    g.drawText (chain == Engine::voiceChain ? "MIC dB" : "INPUT dB", value, Justification::centred);

    // valore del gain sotto la manopola
    const float gainDb = engine.getInputGainDb (chain);
    g.setColour (exactlyEqual (gainDb, 0.0f) ? Palette::textDim : accent);
    g.setFont (Fonts::mono (12.0f));
    g.drawText ((gainDb > 0.0f ? "+" : "") + String (gainDb, 1) + " dB", gainTextArea, Justification::centred);
}

//==============================================================================
MainComponent::MainComponent (Engine& e) : engine (e)
{
    LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
    setLookAndFeel (&lookAndFeel);

    for (auto* c : std::initializer_list<Component*> { &presetSelector, &tunerButton, &recButton, &chainSwitch, &statusDisplay,
                                                       &editButton, &settingsButton })
        addAndMakeVisible (c);

    // < > della pedaliera mostrata (in scaletta, la chitarra segue le canzoni e può cambiare anche la voce)
    const auto adjacent = [this] (int delta)
    {
        const int chain = viewChain;
        Array<int> affected { chain };
        if (chain == Engine::guitarChain && engine.isSetlistActive())
            affected.add (Engine::voiceChain);
        confirmPresetSwitch (affected, [this, chain, delta] { engine.loadAdjacentPreset (chain, delta); });
    };
    presetSelector.onPrev  = [adjacent] { adjacent (-1); };
    presetSelector.onNext  = [adjacent] { adjacent (1); };
    chainSwitch.onSelect   = [this] (int chain) { setViewChain (chain); };
    presetSelector.onMenu  = [this] { showPresetMenu(); };
    tunerButton.onClick    = [this] { engine.setTunerActive (! engine.isTunerActive()); };
    editButton.onClick     = [this] { editMode = ! editMode; refresh(); };
    settingsButton.onClick = [this] { showSettingsMenu(); };
    settingsButton.setTitle ("Settings");
    recButton.onClick      = [this] { toggleRecording(); };
    tapButton.setTriggeredOnMouseDown (true);   // il tempo conta dal tocco, non dal rilascio
    tapButton.onClick      = [this] { engine.tapTempo(); };
    tapButton.setTitle ("Tap tempo");
    addAndMakeVisible (tapButton);

    for (int i = 0; i < Engine::numSlots; ++i)
        addAndMakeVisible (slotViews.add (new SlotView (*this, i)));

    for (int i = 0; i < Engine::numButtons; ++i)
        addAndMakeVisible (bigButtons.add (new BigButton (*this, i)));

    addAndMakeVisible (outputMeter);
    coffeeButton.setTitle ("Support ChainRig: buy me a coffee");
    coffeeButton.setTooltip ("Support ChainRig: buy me a coffee");
    coffeeButton.onClick = [] { openDonationPage(); };
    addAndMakeVisible (coffeeButton);
    addAndMakeVisible (inputStrip);
    addChildComponent (tunerOverlay);

    engine.onProcessorAboutToBeDeleted = [this] (AudioProcessor* p) { pluginWindows.erase (p); };
    engine.addChangeListener (this);

    // scheda audio da confermare (vedi Engine::isAudioDeviceChoicePending): finestra sopra tutto
    if (engine.isAudioDeviceChoicePending())
    {
        audioSetup = std::make_unique<AudioSetupOverlay> (engine, [safe = SafePointer<MainComponent> (this)]
        {
            // non cancellare la finestra mentre gestisce il suo clic
            MessageManager::callAsync ([safe]
            {
                if (safe != nullptr)
                {
                    safe->audioSetup.reset();
                    safe->refresh();
                }
            });
        });
        addAndMakeVisible (*audioSetup);
    }

    // animazione di avvio (si può spegnere nel menu; mai nelle foto di CHAINRIG_SNAPSHOT).
    // sviluppo: CHAINRIG_INTRO_FRAMES=cartella salva i fotogrammi a 30 al secondo e chiude ChainRig
    const auto introFrames = SystemStats::getEnvironmentVariable ("CHAINRIG_INTRO_FRAMES", {});
    if (introFrames.isNotEmpty()
         || (engine.props().getBoolValue ("showIntro", true) && SystemStats::getEnvironmentVariable ("CHAINRIG_SNAPSHOT", {}).isEmpty()))
    {
        intro = std::make_unique<IntroOverlay> (getCurrentVersion(), [safe = SafePointer<MainComponent> (this)]
        {
            MessageManager::callAsync ([safe]
            {
                if (safe != nullptr)
                    safe->intro.reset();
            });
        });
        addAndMakeVisible (*intro);

        if (introFrames.isNotEmpty())
            Timer::callAfterDelay (1500, [safe = SafePointer<MainComponent> (this), introFrames]
            {
                if (safe != nullptr)
                    safe->writeIntroFrames (File (introFrames));
            });
    }

    setSize (1368, 912);   // tablet 3:2 (2736x1824) al 200%
    refresh();
    updateStatus();
    startTimerHz (4);

    // sviluppo: CHAINRIG_OPEN_EDITOR=3 apre la finestra del posto 3 all'avvio (per provarla senza clic)
    if (const int editorSlot = SystemStats::getEnvironmentVariable ("CHAINRIG_OPEN_EDITOR", {}).getIntValue(); editorSlot > 0)
        Timer::callAfterDelay (2000, [safe = SafePointer<MainComponent> (this), editorSlot]
        {
            if (safe != nullptr)
                safe->openPluginWindow (safe->engine.getSlotProcessor (editorSlot - 1));
        });

    // sviluppo: CHAINRIG_VIEW=voice apre sulla pedaliera della voce (per fotografarla senza clic)
    if (SystemStats::getEnvironmentVariable ("CHAINRIG_VIEW", {}) == "voice")
        setViewChain (Engine::voiceChain);

    // sviluppo: CHAINRIG_SNAPSHOT=file.png salva la finestra in un PNG dopo l'avvio e chiude ChainRig
    // (CHAINRIG_SNAPSHOT_SCALE=2 per un'immagine a doppia risoluzione, per il sito)
    if (const auto snapshot = SystemStats::getEnvironmentVariable ("CHAINRIG_SNAPSHOT", {}); snapshot.isNotEmpty())
        Timer::callAfterDelay (2500, [safe = SafePointer<MainComponent> (this), snapshot]
        {
            if (safe == nullptr)
                return;

            const float scale = jlimit (1.0f, 4.0f, SystemStats::getEnvironmentVariable ("CHAINRIG_SNAPSHOT_SCALE", "1").getFloatValue());
            const auto image = safe->createComponentSnapshot (safe->getLocalBounds(), true, scale);
            File (snapshot).deleteFile();
            if (auto stream = File (snapshot).createOutputStream())
                PNGImageFormat().writeImageToStream (image, *stream);
            JUCEApplication::getInstance()->systemRequestedQuit();
        });

    statusDisplay.onClick = [this] { showUpdateDialog(); };

    // controllo aggiornamenti: qualche secondo dopo l'avvio, in background
    if (engine.props().getBoolValue ("checkUpdates", true))
    {
        SafePointer<MainComponent> safeThis (this);
        Timer::callAfterDelay (4000, [safeThis] { if (safeThis != nullptr) safeThis->checkForUpdates (false); });
    }

    // ripristino dopo una chiusura inattesa: avvisa quando la finestra è visibile
    if (const auto message = engine.takeStartupMessage(); message.isNotEmpty())
    {
        SafePointer<MainComponent> safeThis (this);
        MessageManager::callAsync ([safeThis, message]
        {
            if (safeThis != nullptr)
                AlertWindow::showAsync (MessageBoxOptions::makeOptionsOk (MessageBoxIconType::InfoIcon,
                                                                          "Session restored", message),
                                        nullptr);
        });
    }
}

MainComponent::~MainComponent()
{
    stopTimer();
    engine.removeChangeListener (this);
    engine.onProcessorAboutToBeDeleted = nullptr;
    pluginWindows.clear();
    textInput.reset();

    setLookAndFeel (nullptr);
    LookAndFeel::setDefaultLookAndFeel (nullptr);
}

//==============================================================================
void MainComponent::paint (Graphics& g)
{
    g.fillAll (Palette::background);

    // intestazione della catena: titolo e riepilogo (a destra c'è il TAP)
    int active = 0, bypassed = 0, empty = 0;
    for (int v = 0; v < Engine::numSlots; ++v)
    {
        const int i = getViewSlot (v);
        if (engine.isSlotEmpty (i))              ++empty;
        else if (engine.getSlotUserBypass (i))   ++bypassed;
        else if (engine.isSlotActive (i))        ++active;
    }

    auto header = chainHeader.toFloat().reduced (4.0f, 0.0f);
    header.removeFromRight ((float) tapButton.getWidth() + 14.0f);
    const bool voice = viewChain == Engine::voiceChain;
    const auto colours = getColours();
    {
        auto titleArea = header;
        Icons::draw (g, voice ? Icons::Ui::mic : Icons::Ui::guitar,
                     titleArea.removeFromLeft (18.0f).withSizeKeepingCentre (18.0f, 18.0f), colours.accent, 1.8f);
        titleArea.removeFromLeft (8.0f);
        g.setColour (colours.accent);
        g.setFont (Fonts::display (13.0f));
        const String title = voice ? "VOICE CHAIN" : "GUITAR CHAIN";
        g.drawText (title, titleArea, Justification::centredLeft);

        // voce senza ingresso: si dice dove sceglierlo
        if (voice && ! engine.isVoiceConnected())
        {
            titleArea.removeFromLeft (GlyphArrangement::getStringWidth (Fonts::display (13.0f), title) + 16.0f);
            g.setColour (Palette::textDim);
            g.setFont (Fonts::mono (12.0f));
            g.drawText (String::fromUTF8 ("no microphone input  ·  settings > Voice input"), titleArea, Justification::centredLeft);
        }
    }

    // Ableton Link acceso: LINK e il numero dei programmi collegati, accanto al TAP (dal vivo si vede se è agganciato)
    if (engine.isLinkEnabled())
    {
        const int peers = engine.getLinkPeers();
        const String text = "LINK " + String (peers);
        g.setFont (Fonts::mono (12.0f));
        const float width = GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 16.0f;
        const auto badge = header.removeFromRight (width).withSizeKeepingCentre (width, 22.0f);
        g.setColour (peers > 0 ? colours.accent : Palette::textDim);
        g.drawRoundedRectangle (badge.reduced (0.5f), 4.0f, 1.0f);
        g.drawText (text, badge, Justification::centred);
        header.removeFromRight (14.0f);
    }

    g.setColour (Palette::textDim);
    g.setFont (Fonts::mono (12.0f));
    g.drawText (String (active) + " on  " + String::fromUTF8 ("·") + "  " + String (bypassed) + " bypassed  " + String::fromUTF8 ("·") + "  "
                    + String (empty) + " empty",
                header, Justification::centredRight);

    // la pedaliera e il cavo, sotto i pedali (SlotView non ha fondo)
    if (boardImage.isValid())
        g.drawImage (boardImage, boardArea.toFloat());
    paintCable (g);
}

void MainComponent::resized()
{
    auto area = getLocalBounds();
    area.removeFromLeft (24);
    area.removeFromRight (24);
    area.removeFromTop (20);
    area.removeFromBottom (24);

    // barra superiore
    auto top = area.removeFromTop (68);
    presetSelector.setBounds (top.removeFromLeft (jmin (360, top.getWidth() / 4)));
    top.removeFromLeft (12);
    tunerButton.setBounds (top.removeFromLeft (132));
    top.removeFromLeft (12);
    recButton.setBounds (top.removeFromLeft (112));
    top.removeFromLeft (12);
    chainSwitch.setBounds (top.removeFromLeft (232));
    settingsButton.setBounds (top.removeFromRight (68));
    top.removeFromRight (12);
    editButton.setBounds (top.removeFromRight (112));
    top.removeFromRight (4);
    statusDisplay.setBounds (top);

    area.removeFromTop (20);

    // pedali in basso
    auto pedals = area.removeFromBottom (jlimit (140, 210, getHeight() * 22 / 100));
    const int gap = 14;
    const int pw = (pedals.getWidth() - gap * (Engine::numButtons - 1)) / Engine::numButtons;
    for (int i = 0; i < Engine::numButtons; ++i)
    {
        bigButtons[i]->setBounds (pedals.removeFromLeft (pw));
        pedals.removeFromLeft (gap);
    }

    area.removeFromBottom (20);

    // misuratore d'uscita a destra, ingresso (gain e MUTE) a sinistra
    {
        auto column = area.removeFromRight (84);
        coffeeButton.setBounds (column.removeFromBottom (56));
        column.removeFromBottom (14);
        outputMeter.setBounds (column);
    }
    area.removeFromRight (20);
    inputStrip.setBounds (area.removeFromLeft (84));
    area.removeFromLeft (20);

    // catena: intestazione (con il TAP a destra), poi la pedaliera con due file da cinque; ai lati IN e OUT
    chainHeader = area.removeFromTop (36);
    tapButton.setBounds (chainHeader.withLeft (chainHeader.getRight() - 132));
    area.removeFromTop (8);
    boardArea = area;
    area.reduce (58, 6);

    const int perRow = Engine::numSlots / 2;
    const int rowGap = 16;   // tra le file passa il cavo che torna indietro
    const int sw = (area.getWidth() - gap * (perRow - 1)) / perRow;
    const int sh = (area.getHeight() - rowGap) / 2;

    for (int row = 0; row < 2; ++row)
    {
        auto rowArea = area.removeFromTop (sh);
        area.removeFromTop (rowGap);

        for (int c = 0; c < perRow; ++c)
        {
            slotViews[row * perRow + c]->setBounds (rowArea.removeFromLeft (sw));
            rowArea.removeFromLeft (gap);
        }
    }

    renderBoard();
    tunerOverlay.setBounds (getLocalBounds());
    if (audioSetup != nullptr)
        audioSetup->setBounds (getLocalBounds());
    if (intro != nullptr)
        intro->setBounds (getLocalBounds());
}

//==============================================================================
/** Fondo della pedaliera: piano scuro con la grana del velcro, e per ogni fila un ripiano con lo
    spigolo chiaro in alto (come le pedaliere a gradini). Disegnato una volta, a doppia risoluzione. */
void MainComponent::renderBoard()
{
    if (boardArea.isEmpty())
        return;

    constexpr float scale = 2.0f;
    boardImage = Image (Image::ARGB, roundToInt ((float) boardArea.getWidth() * scale), roundToInt ((float) boardArea.getHeight() * scale), true);
    Graphics g (boardImage);
    g.addTransform (AffineTransform::scale (scale));
    const auto board = boardArea.withZeroOrigin().toFloat();

    g.setGradientFill (ColourGradient (Colour (0xff1d1e21), 0.0f, 0.0f, Colour (0xff121315), 0.0f, board.getBottom(), false));
    g.fillRoundedRectangle (board, 18.0f);

    {
        Graphics::ScopedSaveState state (g);
        Path clip;
        clip.addRoundedRectangle (board, 18.0f);
        g.reduceClipRegion (clip);

        // ripiani: uno per fila, dal pedale in giù
        for (int row = 0; row < 2; ++row)
        {
            const auto slot = slotViews[row * Engine::numSlots / 2]->getBounds().toFloat() - boardArea.getPosition().toFloat();
            const float top = slot.getY() + slot.getHeight() * 0.42f;
            const auto shelf = Rectangle<float> (board.getX(), top, board.getWidth(), slot.getBottom() + 8.0f - top);
            g.setGradientFill (ColourGradient (Colour (0xff2a2b2f), 0.0f, shelf.getY(), Colour (0xff1a1b1e), 0.0f, shelf.getBottom(), false));
            g.fillRect (shelf);
            g.setColour (Colours::white.withAlpha (0.10f));
            g.fillRect (shelf.withHeight (1.5f));
            g.setColour (Colours::black.withAlpha (0.5f));
            g.fillRect (shelf.withY (shelf.getBottom()).withHeight (3.0f));
        }

        // grana fine, sempre uguale
        Random random (17);
        for (int i = 0; i < (int) (board.getWidth() * board.getHeight() / 14.0f); ++i)
        {
            g.setColour ((random.nextBool() ? Colours::white : Colours::black).withAlpha (0.035f));
            g.fillRect (random.nextFloat() * board.getWidth(), random.nextFloat() * board.getHeight(), 1.0f, 1.0f);
        }
    }

    g.setColour (Colours::white.withAlpha (0.06f));
    g.drawRoundedRectangle (board.reduced (0.5f), 18.0f, 1.0f);
}

/** Il cavo: entra a sinistra nella prima fila, la attraversa, torna indietro tra le file ed esce a
    destra dalla seconda. Passa dietro i pedali, che ci stanno sopra. */
void MainComponent::paintCable (Graphics& g)
{
    const auto rowY = [this] (int row)
    {
        auto* slot = slotViews[row * Engine::numSlots / 2];
        return (float) slot->getY() + slot->getPedalArea().getCentreY();
    };
    const auto board = boardArea.toFloat();
    const float y1 = rowY (0), y2 = rowY (1);
    const float gapY = ((float) slotViews[0]->getBottom() + (float) slotViews[Engine::numSlots / 2]->getY()) * 0.5f;
    const float left = board.getX() + 22.0f, right = board.getRight() - 22.0f;

    Path cable;
    cable.startNewSubPath (board.getX() + 44.0f, y1);
    cable.lineTo (right, y1);
    cable.lineTo (right, gapY);
    cable.lineTo (left, gapY);
    cable.lineTo (left, y2);
    cable.lineTo (board.getRight() - 44.0f, y2);
    cable = cable.createPathWithRoundedCorners (16.0f);

    g.setColour (Colours::black.withAlpha (0.55f));
    g.strokePath (cable, PathStrokeType (9.0f, PathStrokeType::curved, PathStrokeType::rounded), AffineTransform::translation (0.0f, 2.5f));
    g.setColour (Colour (0xff0d0d0e));
    g.strokePath (cable, PathStrokeType (8.0f, PathStrokeType::curved, PathStrokeType::rounded));
    g.setColour (Colour (0xff55585e));
    g.strokePath (cable, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));
    g.setColour (Colours::white.withAlpha (0.18f));
    g.strokePath (cable, PathStrokeType (1.2f), AffineTransform::translation (0.0f, -1.2f));

    // prese IN e OUT ai due capi
    const auto jack = [&g] (Rectangle<float> r, const String& text)
    {
        g.setColour (Colours::black.withAlpha (0.5f));
        g.fillRoundedRectangle (r.translated (0.0f, 3.0f), 8.0f);
        g.setGradientFill (ColourGradient (Colour (0xff3a3c41), 0.0f, r.getY(), Colour (0xff222327), 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (Colours::white.withAlpha (0.12f));
        g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
        g.setColour (Palette::textDim);
        g.setFont (Fonts::display (11.0f));
        g.drawText (text, r.removeFromTop (r.getHeight() * 0.45f), Justification::centredBottom);
        const auto hole = Rectangle<float> (14.0f, 14.0f).withCentre ({ r.getCentreX(), r.getCentreY() + 2.0f });
        g.setGradientFill (ColourGradient (Colour (0xffd9d6ce), hole.getX(), hole.getY(), Colour (0xff6a6862), hole.getRight(), hole.getBottom(), false));
        g.fillEllipse (hole);
        g.setColour (Colours::black);
        g.fillEllipse (hole.reduced (4.0f));
    };
    jack (Rectangle<float> (40.0f, 58.0f).withCentre ({ board.getX() + 26.0f, y1 }), "IN");
    jack (Rectangle<float> (40.0f, 58.0f).withCentre ({ board.getRight() - 26.0f, y2 }), "OUT");
}

//==============================================================================
void MainComponent::changeListenerCallback (ChangeBroadcaster*)
{
    refresh();
}

void MainComponent::timerCallback()
{
    updateRecButton();
    updateStatus();
    for (auto* s : slotViews)
        s->repaintIfKnobsChanged();
    chainSwitch.setState (viewChain, engine.isInputMuted (Engine::voiceChain), engine.isVoiceConnected());
}

void MainComponent::setViewChain (int chain)
{
    if (chain == viewChain || ! isPositiveAndBelow (chain, Engine::numChains))
        return;

    // un trascinamento in corso riguarda l'altra pedaliera
    if (dragSource >= 0)
    {
        slotViews[dragSource]->setAlpha (1.0f);
        dragSource = dragTarget = -1;
        dragImage = {};
    }

    viewChain = chain;
    inputStrip.setChain (chain);
    refresh();
}

void MainComponent::updateStatus()
{
    if (lastRecording != File() && Time::getMillisecondCounter() < lastRecordingShownUntil)
    {
        statusDisplay.setLines ("Saved to Downloads", lastRecording.getFileName(), true);
        return;
    }

    const auto lines = StringArray::fromLines (engine.getStatusText());

    if (availableUpdate.newer)
        statusDisplay.setLines (lines[0], "Update v" + availableUpdate.latestVersion + String::fromUTF8 (" available  ·  tap"), false, true);
    else
        statusDisplay.setLines (lines[0], lines[1], false);
}

void MainComponent::toggleRecording()
{
    auto& recorder = engine.getRecorder();

    if (recorder.isRecording())
    {
        recorder.stop();   // il messaggio "Saved to Downloads" lo mostra updateRecButton()
    }
    else
    {
        String error;
        if (! recorder.start (error))
            showError ("Recording", error);
    }

    timerCallback();
}

void MainComponent::updateRecButton()
{
    auto& recorder = engine.getRecorder();
    const bool recording = recorder.isRecording();

    // Appena finita (dal pulsante o dal motore, per un cambio di scheda audio): mostra il file
    if (! recording && recButton.getToggleState())
    {
        lastRecording = recorder.getLastSavedFile();
        lastRecordingShownUntil = Time::getMillisecondCounter() + 6000;
    }

    recButton.setToggleState (recording, dontSendNotification);

    if (recording)
    {
        const int s = (int) recorder.getSeconds();
        recButton.setValueText (String::formatted ("%d:%02d", s / 60, s % 60));
    }
    else
    {
        recButton.setValueText ({});
    }
}

void MainComponent::updateTooltips()
{
    const auto cc = [] (int number) { return number >= 0 ? " MIDI: CC " + String (number) + "." : String(); };
    const bool voice = viewChain == Engine::voiceChain;

    tunerButton.setTooltip ("Tuner\nShows the tuner and mutes the output while it is open." + cc (engine.getTunerCC()));
    recButton.setTooltip ("Record\nRecords the output (guitar and voice) to a WAV file in your Downloads folder.");
    tapButton.setTooltip ("Tap tempo\nTap a few times to set the tempo of synced delays. It is stored in the guitar preset when you save it. With LINK on (Settings) it is shared with other apps."
                          + cc (engine.getTapTempoCC()));
    editButton.setTooltip ("Edit footswitches\nTurn it on, then tap a footswitch to choose the slots it switches, "
                           "rename it, or make it a scene or a kill switch. Tap EDIT again when done.");
    settingsButton.setTooltip ("Settings\nAudio device, plugins, inputs, MIDI foot controller, full screen and updates.");
    chainSwitch.setTooltip ("Guitar | Voice\nSwitches the screen between the two pedalboards. Both always play; "
                            "the voice board needs a microphone input chosen in Settings.");
    const int next = engine.getNextPresetCC (viewChain), prev = engine.getPrevPresetCC (viewChain);
    presetSelector.setTooltip ((voice ? "Voice preset" : "Preset")
                               + String ("\nArrows: previous / next. Tap the name to save, load or open a setlist.")
                               + (next >= 0 && prev >= 0 ? " MIDI: CC " + String (next) + " next, CC " + String (prev) + " previous."
                                                         : String()));
    statusDisplay.setTooltip ("Status\nAudio device, latency and CPU. Warnings and new versions show up here.");
    outputMeter.setTooltip ("Output\nLevel of the guitar (G) and voice (V) boards. CLIP stays lit until you tap the meter. "
                            "The knob is the master volume (double-click: 0 dB).");
    inputStrip.setTooltip ((voice ? String ("Microphone input") : String ("Guitar input"))
                           + "\nInput level, gain (double-click: 0 dB) and MUTE. Tap the meter to reset CLIP.");
}

void MainComponent::refresh()
{
    updateTooltips();

    const auto dot = String::fromUTF8 ("  ·  ");
    const int chain = viewChain;
    const bool unsaved = engine.hasUnsavedChanges (chain);

    if (chain == Engine::guitarChain && engine.isSetlistActive())
    {
        // in scaletta: grande la canzone, piccolo la posizione e il preset
        const int index = engine.getSetlistIndex();
        const int total = engine.getSetlist().size();

        if (index >= 0)
            presetSelector.setPreset (engine.getCurrentSongName(),
                                      "SONG " + twoDigits (index + 1) + " / " + twoDigits (total) + dot
                                          + engine.getCurrentPresetName (chain).toUpperCase(),
                                      unsaved);
        else
            presetSelector.setPreset (engine.getCurrentPresetName (chain),
                                      "NOT IN SETLIST" + dot + engine.getCurrentSetlistFile().getFileNameWithoutExtension().toUpperCase(),
                                      unsaved);
    }
    else
    {
        const auto files = engine.getPresetFiles (chain);
        const int number = files.indexOf (engine.getCurrentPresetFile (chain)) + 1;
        const String what = chain == Engine::voiceChain ? "VOICE PRESET " : "PRESET ";
        presetSelector.setPreset (engine.getCurrentPresetName (chain),
                                  number > 0 ? what + twoDigits (number) + " / " + twoDigits (files.size()) : "NEW " + what.trim(),
                                  unsaved);
    }

    presetSelector.setAccent (getColours().accent);
    chainSwitch.setState (viewChain, engine.isInputMuted (Engine::voiceChain), engine.isVoiceConnected());

    tunerButton.setToggleState (engine.isTunerActive(), dontSendNotification);
    editButton.setToggleState (editMode, dontSendNotification);

    const double bpm = engine.getBpm();
    tapButton.setValueText (approximatelyEqual (bpm, std::round (bpm)) ? String (roundToInt (bpm)) : String (bpm, 1));

    tunerOverlay.setVisible (engine.isTunerActive());
    if (engine.isTunerActive())
        tunerOverlay.toFront (false);
    if (audioSetup != nullptr)
        audioSetup->toFront (false);
    if (intro != nullptr)
        intro->toFront (false);

    for (auto* s : slotViews)  s->repaint();
    for (auto* b : bigButtons) b->repaint();
    inputStrip.refresh();
    repaint();
}

void MainComponent::setFullScreen (bool shouldBeFullScreen)
{
    auto* top = getTopLevelComponent();
    Desktop::getInstance().setKioskModeComponent (shouldBeFullScreen ? top : nullptr, false);
    engine.props().setValue ("fullscreen", shouldBeFullScreen);
    engine.props().saveIfNeeded();
}

//==============================================================================
void MainComponent::showSlotMenu (int slot)
{
    const auto types = engine.knownPlugins.getTypes();
    const bool empty = engine.isSlotEmpty (slot);

    enum { openEditor = 1, toggleBypass, renameSlot, moveLeft, moveRight, removePlugin, scanPlugins,
           builtInBase = 100, kindBase = 200 };

    // effetti integrati (NAM, pedali) in un menu a parte, divisi per categoria
    PopupMenu builtInMenu;
    {
        const auto& builtIns = BuiltIns::all();
        StringArray categories;
        for (auto& e : builtIns)
            categories.addIfNotAlreadyThere (e.menuCategory);

        for (auto& category : categories)
        {
            PopupMenu sub;
            for (int i = 0; i < (int) builtIns.size(); ++i)
                if (builtIns[(size_t) i].menuCategory == category)
                    sub.addItem (builtInBase + i, builtIns[(size_t) i].description.name);
            builtInMenu.addSubMenu (category, sub);
        }
    }

    PopupMenu pluginMenu;
    if (types.isEmpty())
        pluginMenu.addItem (scanPlugins, "No plugins in the list: choose plugins...");
    else
        KnownPluginList::addToMenu (pluginMenu, types, KnownPluginList::sortByManufacturer);

    // posizione nella sua catena (1-10) e confini per sposta a sinistra / a destra
    const int local = slot - Engine::firstSlot (Engine::chainOfSlot (slot));
    const bool voice = Engine::chainOfSlot (slot) == Engine::voiceChain;

    PopupMenu menu;
    menu.addSectionHeader ((voice ? "Voice slot " : "Slot ") + String (local + 1) + (empty ? String() : " - " + engine.getSlotName (slot)));

    if (empty)
    {
        menu.addSubMenu ("Built-in effects", builtInMenu);
        menu.addSubMenu ("Choose plugin", pluginMenu);
    }
    else
    {
        // Tipo: decide icona ed etichetta. "Automatic" lo ricava dal plugin.
        PopupMenu kindMenu;
        const auto setting = engine.getSlotKindSetting (slot);
        kindMenu.addItem (kindBase, "Automatic (" + Engine::getSlotKindName (engine.guessSlotKind (slot)) + ")",
                          true, setting == Engine::SlotKind::automatic);
        kindMenu.addSeparator();
        for (auto k : Engine::allSlotKinds)
            kindMenu.addItem (kindBase + (int) k, Engine::getSlotKindName (k), true, setting == k);

        menu.addItem (openEditor, "Open plugin editor");
        menu.addItem (toggleBypass, engine.getSlotUserBypass (slot) ? "Enable" : "Bypass");
        menu.addSeparator();
        menu.addItem (renameSlot, "Rename...");
        menu.addSubMenu ("Type: " + Engine::getSlotKindName (engine.getSlotKind (slot)), kindMenu);
        menu.addSeparator();
        menu.addSubMenu ("Replace with built-in effect", builtInMenu);
        menu.addSubMenu ("Replace with plugin", pluginMenu);
        menu.addItem (moveLeft,  "Move left", local > 0);
        menu.addItem (moveRight, "Move right",   local < Engine::numSlots - 1);
        menu.addSeparator();
        menu.addItem (removePlugin, "Remove");
    }

    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (slotViews[jlimit (0, Engine::numSlots - 1, local)]),
                        [this, slot, types] (int result)
    {
        if (result == 0)
            return;

        const int chosen = KnownPluginList::getIndexChosenByMenu (types, result);
        if (chosen >= 0)
        {
            String error;
            if (! engine.loadPluginIntoSlot (slot, types.getReference (chosen), error))
                showError ("Could not load the plugin", types.getReference (chosen).name + "\n\n" + error);
            return;
        }

        if (const int b = result - builtInBase; b >= 0 && b < (int) BuiltIns::all().size())
        {
            const auto& d = BuiltIns::all()[(size_t) b].description;
            String error;
            if (! engine.loadPluginIntoSlot (slot, d, error))
                showError ("Could not load the plugin", d.name + "\n\n" + error);
            else if (d.fileOrIdentifier == NamProcessor::identifier)
                openPluginWindow (engine.getSlotProcessor (slot));   // NAM vuoto: si sceglie subito la cattura
            return;
        }

        if (result >= kindBase && result <= kindBase + (int) Engine::SlotKind::fx)
        {
            engine.setSlotKind (slot, (Engine::SlotKind) (result - kindBase));
            return;
        }

        switch (result)
        {
            case openEditor:   openPluginWindow (engine.getSlotProcessor (slot)); break;
            case toggleBypass: engine.setSlotUserBypass (slot, ! engine.getSlotUserBypass (slot)); break;
            case renameSlot:
                askText ("Slot name (leave empty to use the plugin name)", engine.getSlotName (slot),
                         [this, slot] (String text)
                         {
                             engine.setSlotCustomName (slot, text == engine.getSlotPluginName (slot) ? String() : text);
                         },
                         true);
                break;
            case moveLeft:     engine.swapSlots (slot, slot - 1); break;
            case moveRight:    engine.swapSlots (slot, slot + 1); break;
            case removePlugin: engine.clearSlot (slot); break;
            case scanPlugins:  showPluginChooser(); break;
            default: break;
        }
    });
}

int MainComponent::slotAt (Point<int> p) const
{
    for (int i = 0; i < slotViews.size(); ++i)
        if (slotViews[i]->getBounds().expanded (7).contains (p))
            return i;
    return -1;
}

void MainComponent::slotDragStarted (int slot, Point<int> grabOffset)
{
    dragSource = slot;
    dragTarget = -1;
    dragGrabOffset = grabOffset;
    dragImage = slotViews[slot]->createComponentSnapshot (slotViews[slot]->getLocalBounds(), true);
    slotViews[slot]->setAlpha (0.3f);   // il posto d'origine resta, attenuato
}

void MainComponent::slotDragged (Point<int> position)
{
    dragPosition = position;
    const int target = slotAt (position);
    dragTarget = (target == dragSource) ? -1 : target;
    repaint();
}

void MainComponent::slotDropped()
{
    const int from = dragSource, to = dragTarget;

    if (from >= 0)
        slotViews[from]->setAlpha (1.0f);

    dragSource = dragTarget = -1;
    dragImage = {};

    if (from >= 0 && to >= 0)
        engine.moveSlot (getViewSlot (from), getViewSlot (to));   // manda un change message: refresh() ridisegna tutto

    refresh();
}

void MainComponent::paintOverChildren (Graphics& g)
{
    if (dragSource < 0)
        return;

    // destinazione: bordo ambra e cosa succederà
    if (dragTarget >= 0)
    {
        auto* target = slotViews[dragTarget];
        const auto r = target->getPedalArea().translated ((float) target->getX(), (float) target->getY()).expanded (5.0f);
        g.setColour (getColours().accent);
        g.drawRoundedRectangle (r, 16.0f, 3.0f);

        const String hint = engine.isSlotEmpty (getViewSlot (dragTarget)) ? "MOVE HERE" : "INSERT HERE";
        const auto font = Fonts::display (12.0f);
        const float w = GlyphArrangement::getStringWidth (font, hint) + 24.0f;
        auto pill = Rectangle<float> (w, 28.0f).withCentre ({ r.getCentreX(), r.getBottom() - 30.0f });
        g.fillRoundedRectangle (pill, 14.0f);
        g.setColour (Palette::background);
        g.setFont (font);
        g.drawText (hint, pill, Justification::centred);
    }

    // il posto segue il dito, leggermente trasparente e con un'ombra
    if (dragImage.isValid())
    {
        const auto topLeft = dragPosition - dragGrabOffset;
        const auto area = Rectangle<float> ((float) topLeft.x, (float) topLeft.y,
                                            (float) dragImage.getWidth(), (float) dragImage.getHeight());
        const auto pedal = slotViews[dragSource]->getPedalArea().translated (area.getX(), area.getY());
        g.setColour (Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (pedal.translated (0.0f, 10.0f).expanded (4.0f), 18.0f);
        g.setOpacity (0.92f);
        g.drawImage (dragImage, area);
    }
}

void MainComponent::bigButtonPressed (int index)
{
    if (editMode)
        showBigButtonEditMenu (index);
    else if (engine.getButton (index).mode == Engine::ButtonMode::kill || engine.getButton (index).mode == Engine::ButtonMode::hold)
        engine.setButtonActive (index, true);
    else
        engine.toggleButton (index);
}

void MainComponent::bigButtonReleased (int index)
{
    const auto mode = engine.getButton (index).mode;
    if ((mode == Engine::ButtonMode::kill || mode == Engine::ButtonMode::hold) && engine.getButton (index).active)
        engine.setButtonActive (index, false);
}

void MainComponent::showBigButtonEditMenu (int index)
{
    const auto& button = engine.getButton (index);
    const bool isScene = button.mode == Engine::ButtonMode::scene;
    const bool isKill  = button.mode == Engine::ButtonMode::kill;
    const bool isHold  = button.mode == Engine::ButtonMode::hold;
    const int chain = Engine::chainOfButton (index);
    const int base = Engine::firstSlot (chain);
    const int cc = engine.getButtonCC (index);

    enum { renameId = 1, modeSwitch, modeScene, modeKill, storeSceneId, modeHold, slotBase = 100 };

    PopupMenu menu;
    menu.addSectionHeader ((chain == Engine::voiceChain ? "Voice footswitch " : "Footswitch ") + String (index % Engine::numButtons + 1)
                           + (cc >= 0 ? "  (MIDI CC " + String (cc) + ")" : String ("  (no MIDI CC: set it in ChainRig.settings)")));
    menu.addItem (modeSwitch, "Mode: switch (turns slots on/off)", true, ! isScene && ! isKill && ! isHold);
    menu.addItem (modeHold,   "Mode: hold (slots play only while held)", true, isHold);
    menu.addItem (modeScene,  "Mode: scene (recalls a snapshot)", true, isScene);
    if (chain == Engine::guitarChain)   // il kill taglia la chitarra
        menu.addItem (modeKill, "Mode: kill (mutes the guitar while held, tails ring on)", true, isKill);
    menu.addSeparator();

    if (isKill)
    {
        menu.addItem (renameId, "Rename (now: " + button.label + ")...");
    }
    else if (isScene)
    {
        menu.addItem (storeSceneId, "Save current on/off to this scene");
        menu.addItem (renameId, "Rename scene (now: " + button.label + ")...");
        menu.addSectionHeader ("Slots on in this scene");

        for (int s = 0; s < Engine::numSlots; ++s)
            if (! engine.isSlotEmpty (base + s))
                menu.addItem (-1 - s, String (s + 1) + ".  " + engine.getSlotName (base + s), false, button.sceneOn.contains (base + s));
    }
    else
    {
        menu.addItem (renameId, "Name when no slots are assigned (now: " + button.label + ")...");
        menu.addSectionHeader (isHold ? "Slots it plays while held" : "Slots it switches on/off");

        for (int s = 0; s < Engine::numSlots; ++s)
        {
            const String name = engine.isSlotEmpty (base + s) ? String ("(empty)") : engine.getSlotName (base + s);
            menu.addItem (slotBase + s, String (s + 1) + ".  " + name, true, button.slots.contains (base + s));
        }
    }

    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (bigButtons[index % Engine::numButtons]),
                        [this, index, isScene, isKill, base] (int result)
    {
        if (result == renameId)
        {
            askText (isScene ? "Scene name" : (isKill ? "Footswitch name" : "Footswitch name when no slots are assigned"),
                     engine.getButton (index).label,
                     [this, index] (String text) { engine.setButtonLabel (index, text); });
        }
        else if (result == modeSwitch || result == modeScene || result == modeKill || result == modeHold)
        {
            engine.setButtonMode (index, result == modeScene ? Engine::ButtonMode::scene
                                       : (result == modeKill ? Engine::ButtonMode::kill
                                       : (result == modeHold ? Engine::ButtonMode::hold : Engine::ButtonMode::toggle)));
            showBigButtonEditMenu (index);
        }
        else if (result == storeSceneId)
        {
            engine.storeScene (index);
        }
        else if (result >= slotBase)
        {
            const int s = base + result - slotBase;
            engine.setButtonControlsSlot (index, s, ! engine.getButton (index).slots.contains (s));
            showBigButtonEditMenu (index);   // riapri: comodo per assegnare più posti
        }
    });
}

//==============================================================================
void MainComponent::showPresetMenu()
{
    enum { save = 1, saveAs, newPreset, openFolder, tempo, noSetlist, newSetlist, editSetlist, openSetlistFolder,
           renamePreset, duplicatePreset, presetBase = 1000, setlistBase = 2000, songBase = 3000 };

    // il menu è della pedaliera mostrata; scaletta e tempo stanno con la chitarra (la canzone)
    const int chain = viewChain;
    const bool guitar = chain == Engine::guitarChain;
    const bool inSetlist = guitar && engine.isSetlistActive();
    const auto files = engine.getPresetFiles (chain);
    const auto current = engine.getCurrentPresetFile (chain);
    const auto setlistFiles = engine.getSetlistFiles();
    const auto currentSetlist = engine.getCurrentSetlistFile();

    PopupMenu setlistMenu;
    setlistMenu.addItem (noSetlist, "No setlist: all presets", true, ! engine.isSetlistActive());
    for (int i = 0; i < setlistFiles.size(); ++i)
        setlistMenu.addItem (setlistBase + i, setlistFiles[i].getFileNameWithoutExtension(), true, setlistFiles[i] == currentSetlist);
    setlistMenu.addSeparator();
    setlistMenu.addItem (newSetlist, "New setlist...");
    setlistMenu.addItem (editSetlist, "Edit this setlist...", engine.isSetlistActive());
    setlistMenu.addItem (openSetlistFolder, "Open setlist folder");

    PopupMenu menu;
    if (! guitar)
        menu.addSectionHeader ("Voice presets");
    menu.addItem (save, "Save", current.existsAsFile());
    menu.addItem (saveAs, "Save as...");
    menu.addItem (renamePreset, "Rename...", current.existsAsFile());
    menu.addItem (duplicatePreset, "Duplicate...", current.existsAsFile());
    menu.addItem (newPreset, guitar ? "New empty preset" : "New empty voice preset");
    menu.addItem (openFolder, guitar ? "Open preset folder" : "Open voice preset folder");

    if (guitar)
    {
        menu.addSeparator();
        menu.addItem (tempo, "Tempo: " + String (roundToInt (engine.getBpm())) + " BPM...");
        menu.addSubMenu (engine.isSetlistActive() ? "Setlist: " + currentSetlist.getFileNameWithoutExtension() : String ("Setlist"),
                         setlistMenu);
    }

    if (inSetlist)
    {
        // in scaletta: prima le canzoni, i preset restano in un sottomenu
        menu.addSectionHeader ("Songs");
        const auto& songs = engine.getSetlist();
        for (int i = 0; i < songs.size(); ++i)
        {
            const auto& s = songs.getReference (i);
            menu.addItem (songBase + i, twoDigits (i + 1) + ".  " + (s.song.isNotEmpty() ? s.song + String::fromUTF8 ("  ·  ") + s.preset : s.preset),
                          true, i == engine.getSetlistIndex());
        }

        PopupMenu presetMenu;
        for (int i = 0; i < files.size(); ++i)
            presetMenu.addItem (presetBase + i, files[i].getFileNameWithoutExtension(), true, files[i] == current);
        menu.addSubMenu ("All presets", presetMenu, ! files.isEmpty());
    }
    else if (! files.isEmpty())
    {
        menu.addSectionHeader (guitar ? "Preset" : "Voice preset");
        for (int i = 0; i < files.size(); ++i)
            menu.addItem (presetBase + i, files[i].getFileNameWithoutExtension(), true, files[i] == current);
    }

    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (presetSelector),
                        [this, chain, files, setlistFiles] (int result)
    {
        if (result == noSetlist)        { engine.closeSetlist(); return; }
        if (result == newSetlist)       { showSetlistEditor ({}); return; }
        if (result == editSetlist)      { showSetlistEditor (engine.getCurrentSetlistFile()); return; }
        if (result == openSetlistFolder) { engine.getSetlistFolder().startAsProcess(); return; }

        if (result >= setlistBase && result - setlistBase < setlistFiles.size())
        {
            engine.openSetlist (setlistFiles[result - setlistBase]);
            return;
        }

        if (result >= songBase && result - songBase < engine.getSetlist().size())
        {
            const int song = result - songBase;
            Array<int> affected { Engine::guitarChain };
            if (engine.getSetlist()[song].voicePreset.isNotEmpty())
                affected.add (Engine::voiceChain);

            confirmPresetSwitch (affected, [this, song]
            {
                String errors;
                if (! engine.loadSetlistEntry (song, errors))
                    showError ("Could not load the song", errors);
            });
            return;
        }

        if (result == save)
        {
            engine.savePreset (chain, engine.getCurrentPresetFile (chain));
        }
        else if (result == saveAs)
        {
            saveCurrentPresetAs (chain, nullptr);
        }
        else if (result == renamePreset || result == duplicatePreset)
        {
            const bool rename = result == renamePreset;
            const auto name = engine.getCurrentPresetFile (chain).getFileNameWithoutExtension();
            askText (rename ? "Rename preset" : "Duplicate preset: name of the copy", rename ? name : name + " copy",
                     [this, chain, rename] (String text)
                     {
                         String error;
                         if (! (rename ? engine.renamePreset (chain, text, error) : engine.duplicatePreset (chain, text, error)))
                             showError (rename ? "Could not rename the preset" : "Could not duplicate the preset", error);
                         refresh();
                     });
        }
        else if (result == newPreset)
        {
            confirmPresetSwitch ({ chain }, [this, chain] { engine.newEmptyPreset (chain); });
        }
        else if (result == tempo)
        {
            askText ("Tempo for synced delays and reverbs (BPM)", String (roundToInt (engine.getBpm())),
                     [this] (String text)
                     {
                         if (const double bpm = text.getDoubleValue(); bpm > 0.0)
                             engine.setBpm (bpm);
                     });
        }
        else if (result == openFolder)
        {
            engine.getPresetFolder (chain).startAsProcess();
        }
        else if (result >= presetBase && result - presetBase < files.size())
        {
            const auto file = files[result - presetBase];
            confirmPresetSwitch ({ chain }, [this, chain, file]
            {
                String errors;
                if (! engine.loadPreset (chain, file, errors))
                    showError ("Some plugins could not be loaded", errors);
            });
        }
    });
}

String MainComponent::getCurrentVersion() const
{
    // CHAINRIG_FAKE_VERSION=0.1.0 serve solo per provare l'avviso di aggiornamento
    const auto fake = SystemStats::getEnvironmentVariable ("CHAINRIG_FAKE_VERSION", {});
    return fake.isNotEmpty() ? fake : String (JUCE_APPLICATION_VERSION_STRING);
}

void MainComponent::checkForUpdates (bool manual)
{
    SafePointer<MainComponent> safeThis (this);

    updateChecker.check (getCurrentVersion(), [safeThis, manual] (UpdateChecker::Result result)
    {
        if (safeThis == nullptr)
            return;

        auto& self = *safeThis;
        const bool skipped = result.latestVersion == self.engine.props().getValue ("skippedUpdate");

        if (result.ok && result.newer && (manual || ! skipped))
        {
            self.availableUpdate = result;
            self.updateStatus();

            // anche al controllo automatico: la sola riga nella barra di stato passava inosservata.
            // Compare a ogni avvio finché non si aggiorna o si sceglie "Skip this version".
            self.showUpdateDialogWhenFree();
        }
        else if (manual)
        {
            AlertWindow::showAsync (MessageBoxOptions::makeOptionsOk (MessageBoxIconType::InfoIcon, "Updates",
                result.ok ? "You have the latest version (" + self.getCurrentVersion() + ")."
                          : String ("Could not reach GitHub. Check your internet connection and try again.")),
                nullptr);
        }
    });
}

void MainComponent::showUpdateDialogWhenFree()
{
    // se c'è già una finestra modale (es. "Session restored"), aspetta che venga chiusa
    if (ModalComponentManager::getInstance()->getNumModalComponents() > 0)
    {
        SafePointer<MainComponent> safeThis (this);
        Timer::callAfterDelay (1000, [safeThis] { if (safeThis != nullptr) safeThis->showUpdateDialogWhenFree(); });
        return;
    }

    showUpdateDialog();
}

void MainComponent::showUpdateDialog()
{
    if (! availableUpdate.newer)
        return;

    const auto options = MessageBoxOptions()
                             .withIconType (MessageBoxIconType::InfoIcon)
                             .withTitle ("Update available")
                             .withMessage ("ChainRig " + availableUpdate.latestVersion + " is available (you have "
                                           + getCurrentVersion() + ").\n\nDownload it from the release page, unzip it "
                                           "and replace the current app. Your presets and settings are kept.")
                             .withButton ("Download", 1)
                             .withButton ("Skip this version", 2)
                             .withButton ("Later", 0);

    SafePointer<MainComponent> safeThis (this);
    AlertWindow::showAsync (options, [safeThis] (int result)
    {
        if (safeThis == nullptr)
            return;

        auto& self = *safeThis;

        if (result == 1)
        {
            URL (self.availableUpdate.pageUrl).launchInDefaultBrowser();
        }
        else if (result == 2)
        {
            self.engine.props().setValue ("skippedUpdate", self.availableUpdate.latestVersion);
            self.engine.props().saveIfNeeded();
            self.availableUpdate = {};
            self.updateStatus();
        }
    });
}

void MainComponent::saveCurrentPresetAs (int chain, std::function<void()> afterSave)
{
    askText (chain == Engine::voiceChain ? "Save voice preset as" : "Save preset as",
             engine.getCurrentPresetFile (chain).getFileNameWithoutExtension(),
             [this, chain, afterSave] (String name)
    {
        const auto file = engine.getPresetFolder (chain).getChildFile (File::createLegalFileName (name));
        if (! engine.savePreset (chain, file))
            showError ("Save failed", file.getFullPathName());
        else if (afterSave != nullptr)
            afterSave();
    });
}

void MainComponent::confirmPresetSwitch (Array<int> chainsToSwitch, std::function<void()> switchPreset)
{
    // la prima catena con modifiche non salvate: si chiede per lei, poi si passa alle altre
    int chain = -1;
    for (int i = 0; i < chainsToSwitch.size() && chain < 0; ++i)
        if (engine.hasUnsavedChanges (chainsToSwitch[i]))
            chain = chainsToSwitch[i];

    if (chain < 0)
    {
        switchPreset();
        return;
    }

    chainsToSwitch.removeAllInstancesOf (chain);
    const auto next = [safeThis = SafePointer<MainComponent> (this), chainsToSwitch, switchPreset]
    {
        if (safeThis != nullptr)
            safeThis->confirmPresetSwitch (chainsToSwitch, switchPreset);
    };

    const String what = chain == Engine::voiceChain ? "voice preset" : "preset";
    const auto options = MessageBoxOptions()
                             .withIconType (MessageBoxIconType::QuestionIcon)
                             .withTitle ("Unsaved changes")
                             .withMessage ("The " + what + " \"" + engine.getCurrentPresetName (chain) + "\" has unsaved changes.")
                             .withButton ("Save and switch", 1)
                             .withButton ("Switch without saving", 2)
                             .withButton ("Cancel", 0);

    SafePointer<MainComponent> safeThis (this);
    AlertWindow::showAsync (options, [safeThis, chain, next] (int result)
    {
        if (safeThis == nullptr)
            return;

        if (result == 1)   // salva e cambia
        {
            const auto current = safeThis->engine.getCurrentPresetFile (chain);

            if (current.existsAsFile())
            {
                if (safeThis->engine.savePreset (chain, current))
                    next();
                else
                    safeThis->showError ("Save failed", current.getFullPathName());
            }
            else
            {
                safeThis->saveCurrentPresetAs (chain, next);   // preset nuovo: prima serve un nome
            }
        }
        else if (result == 2)   // cambia senza salvare (poi si chiede per le altre catene)
        {
            next();
        }
    });
}

MainComponent::CoffeeButton::CoffeeButton() : Button ("Buy me a coffee")
{
    logo = ImageCache::getFromMemory (BinaryData::buymeacoffee_png, BinaryData::buymeacoffee_pngSize);
}

void MainComponent::CoffeeButton::paintButton (Graphics& g, bool isMouseOver, bool isDown)
{
    auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Palette::panel.brighter (isDown ? 0.12f : (isMouseOver ? 0.04f : 0.0f)));
    g.fillRoundedRectangle (bounds, 14.0f);
    g.setColour (Palette::border);
    g.drawRoundedRectangle (bounds, 14.0f, 1.0f);

    const float size = jmin (bounds.getHeight() - 16.0f, bounds.getWidth() - 16.0f);
    g.drawImage (logo, Rectangle<float> (size, size).withCentre (bounds.getCentre()), RectanglePlacement::centred);
}

void MainComponent::openDonationPage()
{
    URL ("https://buymeacoffee.com/andreabrunelli").launchInDefaultBrowser();
}

void MainComponent::showSetlistEditor (const File& existing)
{
    launchDialog (existing.existsAsFile() ? "Edit setlist" : "New setlist", new SetlistEditor (engine, existing));
}

void MainComponent::showSettingsMenu()
{
    enum { audioSettings = 1, askAudioDevice, showIntro, pluginList, midiMomentary, midiAbsolute, fullScreen, quit,
           checkUpdatesNow, autoUpdateCheck, donate, spillover, voiceOff, voiceMix, voiceSeparate, link,
           inputBase = 100, voiceInputBase = 200 };

    PopupMenu inputMenu;
    const int numInputs = engine.getNumDeviceInputs();
    for (int i = 0; i < jmax (1, numInputs); ++i)
        inputMenu.addItem (inputBase + i, "Input " + String (i + 1), i < numInputs, engine.getInputChannel() == i);

    // microfono: spento finché non lo scegli (un ingresso libero non deve finire nelle uscite)
    PopupMenu voiceInputMenu;
    voiceInputMenu.addItem (voiceOff, "Off", true, engine.getVoiceInputChannel() < 0);
    for (int i = 0; i < numInputs; ++i)
        voiceInputMenu.addItem (voiceInputBase + i, "Input " + String (i + 1) + (i == engine.getInputChannel() ? "  (guitar input)" : String()),
                                true, engine.getVoiceInputChannel() == i);

    PopupMenu voiceOutputMenu;
    const bool canSeparate = engine.getNumDeviceOutputs() >= 4;
    voiceOutputMenu.addItem (voiceMix, "Mixed with the guitar (outputs 1-2)", true,
                             engine.getVoiceOutput() == Engine::VoiceOutput::mix || ! canSeparate);
    voiceOutputMenu.addItem (voiceSeparate, canSeparate ? String ("Separate (outputs 3-4)") : String ("Separate (outputs 3-4): this device has only 2"),
                             canSeparate, engine.getVoiceOutput() == Engine::VoiceOutput::separate && canSeparate);

    PopupMenu midiMenu;
    midiMenu.addItem (midiMomentary, "Momentary: each press toggles", true, engine.getMidiMode() == Engine::MidiMode::momentary);
    midiMenu.addItem (midiAbsolute,  "Absolute: the value decides (127 = on, 0 = off)", true, engine.getMidiMode() == Engine::MidiMode::absolute);
    midiMenu.addSeparator();
    midiMenu.addItem (-1, "Footswitches: CC " + String (engine.getButtonCC (0)) + "-" + String (engine.getButtonCC (Engine::numButtons - 1))
                            + "   Tuner: CC " + String (engine.getTunerCC()) + "   Tap tempo: CC " + String (engine.getTapTempoCC()), false);
    midiMenu.addItem (-2, "Presets: CC " + String (engine.getNextPresetCC (Engine::guitarChain)) + " next, CC "
                            + String (engine.getPrevPresetCC (Engine::guitarChain)) + " previous, Program Change = preset number", false);
    midiMenu.addItem (-3, "Expression pedal (Whammy treadle): CC " + String (engine.getExpressionCC()), false);
    {
        const auto ccText = [] (int cc) { return cc >= 0 ? "CC " + String (cc) : String ("-"); };
        StringArray voiceButtons;
        for (int i = 0; i < Engine::numButtons; ++i)
            voiceButtons.add (ccText (engine.getButtonCC (Engine::firstButton (Engine::voiceChain) + i)));

        midiMenu.addItem (-4, "Voice footswitches: " + voiceButtons.joinIntoString (", ") + "   Voice mute: " + ccText (engine.getVoiceMuteCC())
                                + "   Voice presets: " + ccText (engine.getNextPresetCC (Engine::voiceChain)) + " next, "
                                + ccText (engine.getPrevPresetCC (Engine::voiceChain)) + " previous", false);
        midiMenu.addItem (-5, "Voice CCs are set in ChainRig.settings: cc_voiceButton1-4, cc_voiceMute, cc_voiceNextPreset, cc_voicePrevPreset", false);
    }

    const bool isFullScreen = Desktop::getInstance().getKioskModeComponent() != nullptr;

    PopupMenu menu;
    menu.addSectionHeader ("ChainRig " + getCurrentVersion());
    menu.addItem (audioSettings, "Audio device...");
    menu.addItem (askAudioDevice, "Ask for the audio device at startup", true, engine.getAskAudioDeviceAtStartup());
    menu.addItem (pluginList, "Choose plugins...");
    menu.addSubMenu ("Guitar input", inputMenu);
    menu.addSubMenu ("Voice input", voiceInputMenu);
    menu.addSubMenu ("Voice output", voiceOutputMenu);
    menu.addSubMenu ("MIDI foot controller", midiMenu);
    menu.addItem (fullScreen, "Full screen", true, isFullScreen);
    menu.addItem (showIntro, "Play the intro animation at startup", true, engine.props().getBoolValue ("showIntro", true));
    menu.addItem (spillover, "Let delay and reverb tails ring out on preset change", true, engine.isSpilloverEnabled());
    if (Engine::isLinkAvailable())
    {
        const int peers = engine.getLinkPeers();
        menu.addItem (link, "LINK: share the tempo with other apps (Ableton Link)"
                                + (engine.isLinkEnabled() ? String::fromUTF8 ("  ·  ") + String (peers) + (peers == 1 ? " app connected" : " apps connected") : String()),
                      true, engine.isLinkEnabled());
    }
    menu.addSeparator();
    menu.addItem (checkUpdatesNow, "Check for updates now");
    menu.addItem (autoUpdateCheck, "Check for updates at startup", true, engine.props().getBoolValue ("checkUpdates", true));
    menu.addSeparator();
    // ChainRig è gratuito: un link per chi vuole sostenerlo, mai mostrato da solo
    menu.addItem (donate, "Support ChainRig: buy me a coffee...");
    menu.addSeparator();
    menu.addItem (quit, "Quit");

    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (settingsButton),
                        [this, isFullScreen] (int result)
    {
        switch (result)
        {
            case audioSettings: showAudioSettings(); break;
            case askAudioDevice: engine.setAskAudioDeviceAtStartup (! engine.getAskAudioDeviceAtStartup()); break;
            case showIntro:
                engine.props().setValue ("showIntro", ! engine.props().getBoolValue ("showIntro", true));
                engine.props().saveIfNeeded();
                break;
            case pluginList:    showPluginChooser(); break;
            case midiMomentary: engine.setMidiMode (Engine::MidiMode::momentary); break;
            case midiAbsolute:  engine.setMidiMode (Engine::MidiMode::absolute); break;
            case fullScreen:    setFullScreen (! isFullScreen); break;
            case spillover:     engine.setSpilloverEnabled (! engine.isSpilloverEnabled()); break;
            case link:          engine.setLinkEnabled (! engine.isLinkEnabled()); break;
            case checkUpdatesNow: checkForUpdates (true); break;
            case autoUpdateCheck:
                engine.props().setValue ("checkUpdates", ! engine.props().getBoolValue ("checkUpdates", true));
                engine.props().saveIfNeeded();
                break;
            case donate:        openDonationPage(); break;
            case quit:          JUCEApplication::getInstance()->systemRequestedQuit(); break;
            case voiceOff:      engine.setVoiceInputChannel (-1); break;
            case voiceMix:      engine.setVoiceOutput (Engine::VoiceOutput::mix); break;
            case voiceSeparate: engine.setVoiceOutput (Engine::VoiceOutput::separate); break;
            default:
                if (result >= voiceInputBase)
                    engine.setVoiceInputChannel (result - voiceInputBase);
                else if (result >= inputBase)
                    engine.setInputChannel (result - inputBase);
                break;
        }
    });
}

//==============================================================================
void MainComponent::launchDialog (const String& title, Component* content)
{
    DialogWindow::LaunchOptions options;
    options.content.setOwned (content);
    options.dialogTitle = title;
    options.dialogBackgroundColour = Palette::panel;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;

    if (auto* window = options.launchAsync())
        window->setAlwaysOnTop (true);
}

void MainComponent::writeIntroFrames (const File& folder)
{
    // fotogrammi dell'animazione (30 al secondo), con l'interfaccia sotto come nell'app; poi chiude
    if (intro != nullptr)
    {
        folder.createDirectory();
        int index = 0;
        for (double ms = 0.0; ms <= IntroOverlay::lengthMs; ms += 1000.0 / 30.0, ++index)
        {
            intro->showFrameForTest (ms);
            const auto image = createComponentSnapshot (getLocalBounds(), true, 1.0f);
            const auto file = folder.getChildFile (String::formatted ("intro_%04d.png", index));
            file.deleteFile();
            if (auto stream = file.createOutputStream())
                PNGImageFormat().writeImageToStream (image, *stream);
        }
    }

    JUCEApplication::getInstance()->systemRequestedQuit();
}

void MainComponent::showAudioSettings()
{
    auto* selector = new AudioDeviceSelectorComponent (engine.deviceManager, 1, 2, 2, 4,
                                                       true, false, false, false);
    selector->setItemHeight (36);
    selector->setSize (640, 560);
    launchDialog ("Audio device", selector);
}

void MainComponent::showPluginChooser()
{
    SafePointer<MainComponent> safeThis (this);
    launchDialog ("Choose plugin", new PluginChooser (engine, [safeThis]
    {
        if (safeThis != nullptr)
            safeThis->showPluginList();
    }));
}

void MainComponent::showPluginList()
{
    auto* list = new PluginListComponent (engine.formatManager, engine.knownPlugins,
                                          engine.getDeadMansPedalFile(), &engine.props(), true);
    list->setSize (760, 560);
    launchDialog ("Full plugin list (advanced)", list);
}

void MainComponent::openSlotEditor (int slot)
{
    if (! engine.isSlotEmpty (slot))
        openPluginWindow (engine.getSlotProcessor (slot));
}

void MainComponent::openPluginWindow (AudioProcessor* processor)
{
    if (processor == nullptr)
        return;

    if (auto it = pluginWindows.find (processor); it != pluginWindows.end())
    {
        it->second->toFront (true);
        return;
    }

    SafePointer<MainComponent> safeThis (this);
    pluginWindows[processor] = std::make_unique<PluginWindow> (*processor, [safeThis, processor]
    {
        // chiudi in modo asincrono: la finestra non può cancellarsi mentre gestisce il suo evento
        MessageManager::callAsync ([safeThis, processor]
        {
            if (safeThis != nullptr)
                safeThis->pluginWindows.erase (processor);
        });
    });
}

void MainComponent::askText (const String& title, const String& initial, std::function<void (String)> onOk,
                             bool allowEmpty)
{
    textInput = std::make_unique<AlertWindow> (title, String(), MessageBoxIconType::NoIcon);
    textInput->addTextEditor ("text", initial);
    textInput->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
    textInput->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    textInput->setAlwaysOnTop (true);

    SafePointer<MainComponent> safeThis (this);
    textInput->enterModalState (true, ModalCallbackFunction::create ([safeThis, onOk, allowEmpty] (int result)
    {
        if (safeThis == nullptr || safeThis->textInput == nullptr)
            return;

        const auto text = safeThis->textInput->getTextEditorContents ("text").trim();
        safeThis->textInput->setVisible (false);

        if (result == 1 && (text.isNotEmpty() || allowEmpty))
            onOk (text);
    }), false);
}

void MainComponent::showError (const String& title, const String& message)
{
    AlertWindow::showAsync (MessageBoxOptions()
                                .withIconType (MessageBoxIconType::WarningIcon)
                                .withTitle (title)
                                .withMessage (message)
                                .withButton ("OK", 1),
                            nullptr);
}
