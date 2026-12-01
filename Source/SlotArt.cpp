#include "SlotArt.h"
#include "Look.h"

using namespace juce;

namespace
{
    constexpr float width = 440.0f, height = 760.0f;

    /** Tolex: nero con una grana fine sempre uguale. */
    void tolex (Graphics& g, juce::Rectangle<float> r, float corner)
    {
        g.setGradientFill (ColourGradient (Colour (0xff2a2826), r.getX(), r.getY(),
                                           Colour (0xff121110), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, corner);

        Graphics::ScopedSaveState state (g);
        Path clip;
        clip.addRoundedRectangle (r, corner);
        g.reduceClipRegion (clip);
        Random random (31);
        for (int i = 0; i < (int) (r.getWidth() * r.getHeight() / 60.0f); ++i)
        {
            const float x = r.getX() + random.nextFloat() * r.getWidth();
            const float y = r.getY() + random.nextFloat() * r.getHeight();
            g.setColour ((random.nextBool() ? Colours::white : Colours::black).withAlpha (0.05f + 0.05f * random.nextFloat()));
            g.fillEllipse (x, y, 2.2f, 2.2f);
        }
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.35f), r.getX(), r.getY(),
                                           Colours::black.withAlpha (0.5f), r.getX(), r.getBottom(), false));
        g.drawRoundedRectangle (r.reduced (1.0f), corner, 2.0f);
    }

    /** Tela della griglia: trama a lisca di pesce con due colori. */
    void grilleCloth (Graphics& g, juce::Rectangle<float> r, Colour base, Colour thread)
    {
        g.setColour (base);
        g.fillRect (r);

        Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (r.toNearestInt());
        for (float x = r.getX() - r.getHeight(); x < r.getRight(); x += 7.0f)
        {
            g.setColour (thread.withAlpha (0.55f));
            g.drawLine (x, r.getBottom(), x + r.getHeight(), r.getY(), 2.0f);
            g.setColour (Colours::black.withAlpha (0.18f));
            g.drawLine (x + 3.5f, r.getY(), x + 3.5f + r.getHeight(), r.getBottom(), 1.2f);
        }

        // ombra interna: la tela è dietro la cornice
        g.setGradientFill (ColourGradient (Colours::black.withAlpha (0.45f), r.getX(), r.getY(),
                                           Colours::transparentBlack, r.getX(), r.getY() + 26.0f, false));
        g.fillRect (r);
    }

    void piping (Graphics& g, juce::Rectangle<float> r, float corner)
    {
        g.setColour (Colour (0xffd8cfb8));
        g.drawRoundedRectangle (r, corner, 3.0f);
        g.setColour (Colours::black.withAlpha (0.35f));
        g.drawRoundedRectangle (r.translated (0.0f, 1.5f), corner, 1.0f);
    }

    void smallKnob (Graphics& g, Point<float> c, float r, float angle)
    {
        g.setColour (Colours::black.withAlpha (0.4f));
        g.fillEllipse (c.x - r, c.y - r + 2.0f, 2 * r, 2 * r);
        g.setGradientFill (ColourGradient (Colour (0xfff3ecd8), c.x - r * 0.4f, c.y - r * 0.6f,
                                           Colour (0xffa8a08b), c.x, c.y + r, true));
        g.fillEllipse (c.x - r, c.y - r, 2 * r, 2 * r);
        g.setColour (Colours::black.withAlpha (0.5f));
        g.drawEllipse (c.x - r, c.y - r, 2 * r, 2 * r, 1.0f);
        g.setColour (Colour (0xff1a1a1a));
        g.drawLine (c.x, c.y, c.x + r * 0.85f * std::sin (angle), c.y - r * 0.85f * std::cos (angle), 2.5f);
    }

    void metalCorner (Graphics& g, Point<float> corner, float sx, float sy)
    {
        Path p;
        p.startNewSubPath (corner);
        p.lineTo (corner.x + sx * 46.0f, corner.y);
        p.quadraticTo (corner.x + sx * 22.0f, corner.y + sy * 22.0f, corner.x, corner.y + sy * 46.0f);
        p.closeSubPath();
        const auto b = p.getBounds();
        g.setGradientFill (ColourGradient (Colour (0xffeeeae2), b.getX(), b.getY(), Colour (0xff6d6a64), b.getRight(), b.getBottom(), false));
        g.fillPath (p.createPathWithRoundedCorners (6.0f));
        g.setColour (Colours::black.withAlpha (0.4f));
        g.strokePath (p.createPathWithRoundedCorners (6.0f), PathStrokeType (1.0f));
        g.setColour (Colour (0xff3a3834));
        g.fillEllipse (corner.x + sx * 14.0f - 3.0f, corner.y + sy * 14.0f - 3.0f, 6.0f, 6.0f);
    }

    //==============================================================================
    /** Testata sopra una cassa 2x12 verticale: tolex nero, tela marrone e pannello dorato sulla testata,
        tela chiara sulla cassa con l'ombra dei due coni. */
    void drawAmpCab (Graphics& g)
    {
        // maniglia
        {
            const juce::Rectangle<float> strap (150, 14, 140, 30);
            g.setColour (Colour (0xff17130f));
            g.fillRoundedRectangle (strap, 12.0f);
            g.setColour (Colours::white.withAlpha (0.12f));
            g.drawRoundedRectangle (strap.reduced (4.0f), 9.0f, 1.2f);
            for (const float x : { 136.0f, 282.0f })
            {
                g.setGradientFill (ColourGradient (Colour (0xffe8e4dc), x, 30, Colour (0xff66635d), x + 22, 48, false));
                g.fillRoundedRectangle (x, 30, 22, 18, 4.0f);
            }
        }

        // testata
        const juce::Rectangle<float> head (20, 42, 400, 214);
        g.setColour (Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (head.translated (0, 6), 16.0f);
        tolex (g, head, 16.0f);
        piping (g, head.reduced (10.0f), 10.0f);

        const juce::Rectangle<float> headCloth (38, 60, 364, 96);
        grilleCloth (g, headCloth, Colour (0xff4a2a1e), Colour (0xff9b6a3f));
        {
            // targhetta vuota
            const juce::Rectangle<float> badge (170, 98, 100, 22);
            g.setGradientFill (ColourGradient (Colour (0xfff0d88f), badge.getX(), badge.getY(),
                                               Colour (0xff8d6a2a), badge.getX(), badge.getBottom(), false));
            g.fillRoundedRectangle (badge, 5.0f);
            g.setColour (Colours::black.withAlpha (0.35f));
            g.drawRoundedRectangle (badge, 5.0f, 1.0f);
        }

        const juce::Rectangle<float> panel (38, 166, 364, 72);
        g.setGradientFill (ColourGradient (Colour (0xffe6c873), panel.getX(), panel.getY(),
                                           Colour (0xff9c7a32), panel.getX(), panel.getBottom(), false));
        g.fillRoundedRectangle (panel, 4.0f);
        {
            Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (panel.toNearestInt());
            Random random (3);
            for (float y = panel.getY(); y < panel.getBottom(); y += 1.5f)
            {
                g.setColour ((random.nextBool() ? Colours::white : Colours::black).withAlpha (0.04f + 0.05f * random.nextFloat()));
                g.drawLine (panel.getX(), y, panel.getRight(), y, 0.7f);
            }
        }
        g.setColour (Colours::black.withAlpha (0.4f));
        g.drawRoundedRectangle (panel, 4.0f, 1.2f);

        // spia, interruttori, sei manopole
        g.setColour (Colour (0xffff3b2f).withAlpha (0.35f));
        g.fillEllipse (52, 186, 30, 30);
        g.setGradientFill (ColourGradient (Colour (0xffffd2c8), 62, 194, Colour (0xffc01e14), 67, 210, true));
        g.fillEllipse (57, 191, 20, 20);
        for (const float x : { 96.0f, 120.0f })
        {
            g.setColour (Colour (0xff2b2b2b));
            g.fillRoundedRectangle (x, 190, 12, 24, 3.0f);
            g.setGradientFill (ColourGradient (Colours::white, x + 3, 188, Colour (0xff77746d), x + 9, 200, false));
            g.fillRoundedRectangle (x + 3, 180, 6, 18, 3.0f);
        }
        for (int i = 0; i < 6; ++i)
            smallKnob (g, { 162.0f + 42.0f * (float) i, 202.0f }, 15.0f, -2.0f + 0.65f * (float) i);

        // cassa
        const juce::Rectangle<float> cab (20, 266, 400, 470);
        g.setColour (Colours::black.withAlpha (0.5f));
        g.fillRoundedRectangle (cab.translated (0, 8), 16.0f);
        tolex (g, cab, 16.0f);
        piping (g, cab.reduced (12.0f), 10.0f);

        const juce::Rectangle<float> cloth (40, 286, 360, 430);
        grilleCloth (g, cloth, Colour (0xff8c7d5f), Colour (0xffd8ccae));
        for (const float cy : { 400.0f, 604.0f })   // i coni dietro la tela
        {
            g.setGradientFill (ColourGradient (Colours::black.withAlpha (0.32f), 220.0f, cy,
                                               Colours::transparentBlack, 220.0f + 150.0f, cy, true));
            g.fillEllipse (70.0f, cy - 150.0f, 300.0f, 300.0f);
            g.setColour (Colours::black.withAlpha (0.12f));
            g.fillEllipse (196.0f, cy - 24.0f, 48.0f, 48.0f);
        }
        {
            const juce::Rectangle<float> badge (58, 302, 64, 16);
            g.setGradientFill (ColourGradient (Colour (0xfff0d88f), badge.getX(), badge.getY(),
                                               Colour (0xff8d6a2a), badge.getX(), badge.getBottom(), false));
            g.fillRoundedRectangle (badge, 4.0f);
        }

        metalCorner (g, cab.getTopLeft(), 1, 1);
        metalCorner (g, cab.getTopRight(), -1, 1);
        metalCorner (g, cab.getBottomLeft(), 1, -1);
        metalCorner (g, cab.getBottomRight(), -1, -1);
        metalCorner (g, head.getTopLeft(), 1, 1);
        metalCorner (g, head.getTopRight(), -1, 1);
    }

    //==============================================================================
    /** Cartuccia di una cattura: corpo scuro con le scanalature, etichetta con una rete neurale
        tra un'onda pulita e una distorta, contatti dorati in basso. */
    void drawCapture (Graphics& g)
    {
        const juce::Rectangle<float> body (40, 26, 360, 708);
        g.setColour (Colours::black.withAlpha (0.5f));
        g.fillRoundedRectangle (body.translated (0, 8), 30.0f);
        g.setGradientFill (ColourGradient (Colour (0xff2c3238), body.getX(), body.getY(),
                                           Colour (0xff111417), body.getRight(), body.getBottom(), false));
        g.fillRoundedRectangle (body, 30.0f);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.35f), body.getX(), body.getY(),
                                           Colours::black.withAlpha (0.4f), body.getX(), body.getBottom(), false));
        g.drawRoundedRectangle (body.reduced (1.0f), 29.0f, 2.0f);

        for (int i = 0; i < 6; ++i)   // scanalature per la presa
        {
            const float y = 54.0f + 12.0f * (float) i;
            g.setColour (Colours::black.withAlpha (0.55f));
            g.fillRoundedRectangle (110, y, 220, 4, 2.0f);
            g.setColour (Colours::white.withAlpha (0.08f));
            g.fillRoundedRectangle (110, y + 4, 220, 1.5f, 0.75f);
        }

        // etichetta
        const juce::Rectangle<float> label (68, 142, 304, 420);
        g.setColour (Colours::black.withAlpha (0.4f));
        g.fillRoundedRectangle (label.expanded (4.0f), 12.0f);
        g.setGradientFill (ColourGradient (Colour (0xfff3ecdc), label.getX(), label.getY(),
                                           Colour (0xffd9cfb8), label.getX(), label.getBottom(), false));
        g.fillRoundedRectangle (label, 10.0f);

        auto text = label.reduced (22.0f, 18.0f);
        g.setColour (Colour (0xff1d2226));
        g.setFont (Fonts::display (40.0f));
        g.drawText ("TONE3000", text.removeFromTop (46.0f), Justification::centredLeft, false);
        g.setColour (Colour (0xff1d2226).withAlpha (0.6f));
        g.setFont (Fonts::display (16.0f));
        g.drawText ("NEURAL CAPTURE", text.removeFromTop (22.0f), Justification::centredLeft, false);
        text.removeFromTop (12.0f);
        g.setColour (Palette::accent);
        g.fillRect (text.removeFromTop (6.0f));
        text.removeFromTop (16.0f);

        // rete: onda pulita a sinistra, tre colonne di nodi, onda distorta a destra
        const auto net = text.removeFromTop (190.0f);
        const float cols[] = { net.getX() + 74.0f, net.getCentreX(), net.getRight() - 74.0f };
        const int counts[] = { 3, 5, 3 };
        std::vector<std::vector<Point<float>>> nodes (3);
        for (int c = 0; c < 3; ++c)
            for (int i = 0; i < counts[c]; ++i)
                nodes[(size_t) c].push_back ({ cols[c], net.getY() + net.getHeight() * ((float) i + 0.5f) / (float) counts[c] });

        g.setColour (Colour (0xff1d2226).withAlpha (0.35f));
        for (int c = 0; c < 2; ++c)
            for (auto a : nodes[(size_t) c])
                for (auto b : nodes[(size_t) c + 1])
                    g.drawLine ({ a, b }, 1.4f);

        for (auto& column : nodes)
            for (auto p : column)
            {
                g.setColour (Colour (0xff1d2226));
                g.fillEllipse (p.x - 9.0f, p.y - 9.0f, 18.0f, 18.0f);
                g.setColour (Palette::accent);
                g.fillEllipse (p.x - 4.0f, p.y - 4.0f, 8.0f, 8.0f);
            }

        const auto wave = [&g, &net] (float x0, float x1, bool driven)
        {
            Path p;
            for (int i = 0; i <= 60; ++i)
            {
                const float t = (float) i / 60.0f;
                float v = std::sin (MathConstants<float>::twoPi * 1.5f * t);
                if (driven)
                    v = std::tanh (4.0f * v) / std::tanh (4.0f);
                const Point<float> q (x0 + (x1 - x0) * t, net.getCentreY() - 22.0f * v);
                if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
            }
            g.setColour (Colour (0xff1d2226));
            g.strokePath (p, PathStrokeType (3.5f, PathStrokeType::curved, PathStrokeType::rounded));
        };
        wave (net.getX(), cols[0] - 16.0f, false);
        wave (cols[2] + 16.0f, net.getRight(), true);

        text.removeFromTop (18.0f);
        g.setColour (Colour (0xff1d2226).withAlpha (0.45f));
        g.setFont (Fonts::mono (15.0f));
        g.drawText (".NAM", text.removeFromTop (22.0f), Justification::centredLeft, false);

        // finestrella con la spia e i contatti
        g.setColour (Colours::black.withAlpha (0.6f));
        g.fillRoundedRectangle (176, 590, 88, 26, 13.0f);
        g.setColour (Palette::accent.withAlpha (0.35f));
        g.fillEllipse (184, 593, 20, 20);
        g.setColour (Palette::accent);
        g.fillEllipse (189, 598, 10, 10);

        g.setColour (Colours::black.withAlpha (0.55f));
        g.fillRect (64, 646, 312, 70);
        for (int i = 0; i < 12; ++i)
        {
            const float x = 74.0f + 25.0f * (float) i;
            g.setGradientFill (ColourGradient (Colour (0xfff7dc8a), x, 652, Colour (0xff9a7426), x + 14, 712, false));
            g.fillRoundedRectangle (x, 652, 15, 60, 3.0f);
        }
    }

    //==============================================================================
    Colour colourFor (Engine::SlotKind kind)
    {
        switch (kind)
        {
            case Engine::SlotKind::drive:      return Colour (0xffb5532c);
            case Engine::SlotKind::compressor: return Colour (0xff9e2f3a);
            case Engine::SlotKind::eq:         return Colour (0xff2f7d78);
            case Engine::SlotKind::modulation: return Colour (0xff6a4c93);
            case Engine::SlotKind::delay:      return Colour (0xff3d6b45);
            case Engine::SlotKind::reverb:     return Colour (0xff2e4a78);
            case Engine::SlotKind::tape:       return Colour (0xff7a5a36);
            case Engine::SlotKind::amp:
            case Engine::SlotKind::ir:         return Colour (0xff5a4a3a);
            case Engine::SlotKind::automatic:
            case Engine::SlotKind::fx:
            default:                           return Colour (0xff4a4f58);
        }
    }

    /** Scatola neutra: corpo verniciato del colore del tipo, l'icona grande, due manopole e un pedale. */
    void drawGeneric (Graphics& g, Engine::SlotKind kind)
    {
        const auto colour = colourFor (kind);
        const juce::Rectangle<float> body (12, 6, 416, 742);
        g.setColour (Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (body.translated (0, 6), 24.0f);
        g.setGradientFill (ColourGradient (colour.brighter (0.25f), body.getX(), body.getY(),
                                           colour.darker (0.55f), body.getRight(), body.getBottom(), false));
        g.fillRoundedRectangle (body, 22.0f);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.4f), body.getX(), body.getY(),
                                           Colours::black.withAlpha (0.35f), body.getX(), body.getBottom(), false));
        g.drawRoundedRectangle (body.reduced (1.0f), 21.0f, 2.0f);

        for (const float x : { 130.0f, 310.0f })
        {
            const juce::Rectangle<float> knob (x - 48, 70, 96, 96);
            g.setColour (Colours::black.withAlpha (0.35f));
            g.fillEllipse (knob.translated (0, 5));
            g.setGradientFill (ColourGradient (Colour (0xff3a3a3a), x, knob.getY(), Colour (0xff0c0c0c), x, knob.getBottom(), false));
            g.fillEllipse (knob);
            g.setColour (Colour (0xffe9e6df));
            g.drawLine (x, knob.getCentreY(), x, knob.getY() + 12, 4.0f);
        }

        // finestra scura con l'icona del tipo
        const juce::Rectangle<float> window (80, 230, 280, 280);
        g.setColour (Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (window, 26.0f);
        g.setColour (Colours::white.withAlpha (0.12f));
        g.drawRoundedRectangle (window, 26.0f, 1.5f);
        Icons::draw (g, kind == Engine::SlotKind::automatic ? Engine::SlotKind::fx : kind,
                     window.reduced (60.0f), Colour (0xffeee9de), 1.6f);

        g.setColour (Colour (0xffeee9de).withAlpha (0.8f));
        g.setFont (Fonts::display (22.0f));
        g.drawText ("PLUG-IN", juce::Rectangle<float> (40, 548, 360, 30), Justification::centred, false);

        // interruttore a pedale
        const juce::Rectangle<float> foot (178, 612, 84, 84);
        g.setGradientFill (ColourGradient (Colour (0xfff2f0ea), foot.getX(), foot.getY(), Colour (0xff6a6862), foot.getRight(), foot.getBottom(), false));
        g.fillEllipse (foot);
        const auto cap = foot.reduced (20.0f);
        g.setGradientFill (ColourGradient (Colours::white, cap.getX() + 12, cap.getY() + 10, Colour (0xff8d8a83), cap.getCentreX(), cap.getBottom(), true));
        g.fillEllipse (cap);
        g.setColour (Colours::black.withAlpha (0.35f));
        g.drawEllipse (cap, 1.2f);
    }
}

//==============================================================================
std::optional<SlotArt::Art> SlotArt::forManufacturer (const String& manufacturer, const String& pluginName)
{
    struct Entry { const char* name; Art art; };
    static const Entry table[] = { { "TONE3000", Art::capture } };

    for (auto& e : table)
        if (manufacturer.containsIgnoreCase (e.name) || pluginName.containsIgnoreCase (e.name))
            return e.art;
    return std::nullopt;
}

void SlotArt::draw (Graphics& g, Art art, Engine::SlotKind kind, juce::Rectangle<float> area)
{
    const float scale = jmin (area.getWidth() / width, area.getHeight() / height);
    const auto r = area.withSizeKeepingCentre (width * scale, height * scale);

    Graphics::ScopedSaveState state (g);
    g.addTransform (AffineTransform::scale (scale).translated (r.getX(), r.getY()));
    switch (art)
    {
        case Art::ampCab:  drawAmpCab (g); break;
        case Art::capture: drawCapture (g); break;
        case Art::generic: drawGeneric (g, kind); break;
    }
}

Image SlotArt::render (Art art, Engine::SlotKind kind, int w, int h)
{
    Image image (Image::ARGB, jmax (1, w), jmax (1, h), true);
    Graphics g (image);
    draw (g, art, kind, image.getBounds().toFloat());
    return image;
}
