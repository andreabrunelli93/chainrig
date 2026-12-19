#include "PedalArt.h"
#include "../Look.h"

using namespace juce;

namespace
{
    /** Rumore deterministico (sempre lo stesso pedale "usato"): valore 0-1 per un punto intero. */
    float hash (int x, int y, uint32 seed)
    {
        uint32 h = (uint32) x * 374761393u + (uint32) y * 668265263u + seed * 2246822519u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return (float) (h ^ (h >> 16)) / 4294967295.0f;
    }

    /** Rumore a valori interpolati, liscio: chiazze di grandezza ~1 unità. */
    float valueNoise (float x, float y, uint32 seed)
    {
        const int ix = (int) std::floor (x), iy = (int) std::floor (y);
        const float fx = x - (float) ix, fy = y - (float) iy;
        const float sx = fx * fx * (3.0f - 2.0f * fx), sy = fy * fy * (3.0f - 2.0f * fy);
        const float a = hash (ix, iy, seed), b = hash (ix + 1, iy, seed);
        const float c = hash (ix, iy + 1, seed), d = hash (ix + 1, iy + 1, seed);
        return jmap (sy, jmap (sx, a, b), jmap (sx, c, d));
    }

    constexpr float cornerRadius = 22.0f;
    constexpr float nameFont = 44.0f, nameFontTwoLines = 38.0f, maxNameWidth = 350.0f;

    /** Manopole per fila quando il pedale non le sceglie: al massimo 4 per fila. */
    std::vector<int> automaticRows (int n)
    {
        switch (n)
        {
            case 0:  return {};
            case 4:  return { 2, 2 };
            case 5:  return { 3, 2 };
            case 6:  return { 3, 3 };
            case 7:  return { 4, 3 };
            case 8:  return { 4, 4 };
            default: break;
        }
        if (n <= 3)
            return { n };

        std::vector<int> rows;
        for (int left = n; left > 0; left -= 4)
            rows.push_back (jmin (4, left));
        return rows;
    }

    /** Nome su una riga o, se è troppo largo, su due righe il più possibile uguali. */
    StringArray nameLines (const String& name)
    {
        const auto upper = name.toUpperCase();
        if (GlyphArrangement::getStringWidth (Fonts::display (nameFont), upper) <= maxNameWidth)
            return { upper };

        const auto words = StringArray::fromTokens (upper, " ", "");
        if (words.size() < 2)
            return { upper };

        int best = 1;
        float bestDifference = 1.0e9f;
        for (int split = 1; split < words.size(); ++split)
        {
            StringArray a (words), b (words);
            a.removeRange (split, words.size());
            b.removeRange (0, split);
            const float wa = GlyphArrangement::getStringWidth (Fonts::display (nameFontTwoLines), a.joinIntoString (" "));
            const float wb = GlyphArrangement::getStringWidth (Fonts::display (nameFontTwoLines), b.joinIntoString (" "));
            if (std::abs (wa - wb) < bestDifference)
            {
                bestDifference = std::abs (wa - wb);
                best = split;
            }
        }

        StringArray a (words), b (words);
        a.removeRange (best, words.size());
        b.removeRange (0, best);
        return { a.joinIntoString (" "), b.joinIntoString (" ") };
    }

    //==============================================================================
    void paintBody (Graphics& g, const PedalArt::Layout& l, const PedalProcessor::Look& look)
    {
        const auto body = l.body;

        g.setColour (Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (body.translated (0.0f, 6.0f).expanded (2.0f), cornerRadius + 2.0f);

        g.setGradientFill (ColourGradient (look.enclosureTop, body.getX(), body.getY(),
                                           look.enclosureBottom, body.getRight(), body.getBottom(), false));
        g.fillRoundedRectangle (body, cornerRadius);

        if (look.brushed)
        {
            // metallo spazzolato: righe orizzontali sottili, sempre uguali (seme fisso)
            Graphics::ScopedSaveState state (g);
            Path clip;
            clip.addRoundedRectangle (body, cornerRadius);
            g.reduceClipRegion (clip);

            Random random (7);
            for (float yy = body.getY(); yy < body.getBottom(); yy += 1.5f)
            {
                const bool light = random.nextBool();
                g.setColour ((light ? Colours::white : Colours::black).withAlpha (0.015f + 0.035f * random.nextFloat()));
                const float x0 = body.getX() + random.nextFloat() * body.getWidth() * 0.3f;
                g.drawLine (x0, yy, x0 + body.getWidth() * (0.4f + 0.6f * random.nextFloat()), yy, 0.6f);
            }
        }

        // smusso: chiaro in alto, scuro in basso; riflesso morbido sulla metà alta
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.10f), body.getX(), body.getY(),
                                           Colours::transparentWhite, body.getX() + body.getWidth() * 0.6f, body.getY() + body.getHeight() * 0.45f, false));
        g.fillRoundedRectangle (body, cornerRadius);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.45f), body.getX(), body.getY(),
                                           Colours::black.withAlpha (0.35f), body.getX(), body.getBottom(), false));
        g.drawRoundedRectangle (body.reduced (1.0f), cornerRadius - 1.0f, 2.0f);

        for (auto p : { body.getTopLeft() + Point<float> (20.0f, 20.0f), body.getTopRight() + Point<float> (-20.0f, 20.0f),
                        body.getBottomLeft() + Point<float> (20.0f, -20.0f), body.getBottomRight() + Point<float> (-20.0f, -20.0f) })
        {
            const auto screw = juce::Rectangle<float> (12.0f, 12.0f).withCentre (p);
            g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.8f), screw.getX(), screw.getY(),
                                               Colour (0xff6e6a62), screw.getRight(), screw.getBottom(), false));
            g.fillEllipse (screw);
            g.setColour (Colours::black.withAlpha (0.45f));
            g.drawEllipse (screw, 0.8f);
            g.drawLine (screw.getX() + 3.0f, screw.getCentreY(), screw.getRight() - 3.0f, screw.getCentreY(), 1.2f);
        }

        // fondo dei selettori e degli interruttori (nella finestra i pulsanti ci disegnano sopra)
        for (auto b : l.buttons)
        {
            const auto r = b.reduced (1.0f);
            g.setColour (look.enclosureBottom);
            g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
            g.setColour (Colours::black.withAlpha (0.3f));
            g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
            g.setColour (look.ink.withAlpha (0.6f));
            g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.2f);
        }

        // fessure dei cursori
        for (auto f : l.faders)
        {
            const auto slot = juce::Rectangle<float> (6.0f, f.getHeight() + 12.0f).withCentre (f.getCentre());
            g.setColour (Colours::black.withAlpha (0.75f));
            g.fillRoundedRectangle (slot, 3.0f);
            g.setColour (Colours::white.withAlpha (0.18f));
            g.drawLine (slot.getX(), slot.getBottom() + 0.5f, slot.getRight(), slot.getBottom() + 0.5f, 1.0f);
        }

        // ghiera della spia
        const auto bezel = juce::Rectangle<float> (24.0f, 24.0f).withCentre (l.led);
        g.setGradientFill (ColourGradient (Colour (0xffe8e4da), bezel.getX(), bezel.getY(),
                                           Colour (0xff5d5a54), bezel.getRight(), bezel.getBottom(), false));
        g.fillEllipse (bezel);
        g.setColour (Colours::black.withAlpha (0.5f));
        g.drawEllipse (bezel, 1.0f);
    }

    /** Interruttore a pedale: dado esagonale e cappello cromato, come sui pedali veri. */
    void paintFootswitch (Graphics& g, juce::Rectangle<float> r)
    {
        const auto c = r.getCentre();
        const float radius = r.getWidth() * 0.5f;

        g.setColour (Colours::black.withAlpha (0.4f));
        g.fillEllipse (r.translated (0.0f, 4.0f).reduced (2.0f));

        Path nut;
        for (int i = 0; i < 6; ++i)
        {
            const float a = MathConstants<float>::twoPi * (float) i / 6.0f + MathConstants<float>::pi / 6.0f;
            const Point<float> p (c.x + radius * std::cos (a), c.y + radius * std::sin (a));
            if (i == 0) nut.startNewSubPath (p); else nut.lineTo (p);
        }
        nut.closeSubPath();
        g.setGradientFill (ColourGradient (Colour (0xfff2f0ea), c.x - radius, c.y - radius,
                                           Colour (0xff6a6862), c.x + radius, c.y + radius, false));
        g.fillPath (nut);
        g.setColour (Colours::black.withAlpha (0.45f));
        g.strokePath (nut, PathStrokeType (1.2f));

        const auto washer = r.reduced (radius * 0.2f);
        g.setGradientFill (ColourGradient (Colour (0xff57554f), washer.getX(), washer.getY(),
                                           Colour (0xffd9d6ce), washer.getRight(), washer.getBottom(), false));
        g.fillEllipse (washer);

        const auto cap = r.reduced (radius * 0.33f);
        g.setGradientFill (ColourGradient (Colours::white, cap.getX() + cap.getWidth() * 0.3f, cap.getY() + cap.getHeight() * 0.25f,
                                           Colour (0xff8d8a83), cap.getCentreX(), cap.getBottom(), true));
        g.fillEllipse (cap);
        g.setColour (Colours::black.withAlpha (0.35f));
        g.drawEllipse (cap, 1.2f);
        g.setColour (Colours::black.withAlpha (0.12f));
        g.drawEllipse (cap.reduced (cap.getWidth() * 0.18f), 1.0f);
    }

    /** Vernice scrostata (si vede l'alluminio), soprattutto sui bordi e in basso, e graffi. */
    void paintWear (Graphics& g, juce::Rectangle<float> body, float wear)
    {
        Graphics::ScopedSaveState state (g);
        Path clip;
        clip.addRoundedRectangle (body, cornerRadius);
        g.reduceClipRegion (clip);

        Random random (1934);
        const auto metal = [&g] (const Path& p, juce::Rectangle<float> b)
        {
            g.setGradientFill (ColourGradient (Colour (0xffd9d5cb), b.getX(), b.getY(),
                                               Colour (0xffaaa59b), b.getRight(), b.getBottom(), false));
            g.fillPath (p);
            g.setColour (Colour (0xff4a3a1c).withAlpha (0.22f));   // bordo della vernice
            g.strokePath (p, PathStrokeType (0.6f));
        };

        const auto chip = [&] (Point<float> c, float radius, float stretchX = 1.0f, float stretchY = 1.0f)
        {
            Path p;
            const int points = 16;
            for (int i = 0; i < points; ++i)
            {
                const float a = MathConstants<float>::twoPi * (float) i / (float) points;
                const float r = radius * (0.55f + 0.6f * random.nextFloat());
                const Point<float> q (c.x + r * std::cos (a) * stretchX, c.y + r * std::sin (a) * 0.8f * stretchY);
                if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
            }
            p.closeSubPath();
            metal (p.createPathWithRoundedCorners (radius * 0.4f), p.getBounds());
        };

        // bordi e angoli, dove il pedale sbatte: scrostature allungate lungo il bordo, quasi tutte vicine
        const int edgeChips = roundToInt (60.0f * wear);
        for (int i = 0; i < edgeChips; ++i)
        {
            const float t = random.nextFloat();
            const float inset = 1.0f + std::pow (random.nextFloat(), 4.0f) * 22.0f;
            const float radius = 1.5f + std::pow (random.nextFloat(), 3.0f) * 9.0f;
            const float stretch = 1.4f + random.nextFloat() * 1.6f;
            switch (random.nextInt (4))
            {
                case 0:  chip ({ body.getX() + t * body.getWidth(), body.getY() + inset }, radius, stretch, 1.0f); break;
                case 1:  chip ({ body.getX() + t * body.getWidth(), body.getBottom() - inset }, radius, stretch, 1.0f); break;
                case 2:  chip ({ body.getX() + inset, body.getY() + t * body.getHeight() }, radius, 1.0f, stretch); break;
                default: chip ({ body.getRight() - inset, body.getY() + t * body.getHeight() }, radius, 1.0f, stretch); break;
            }
        }

        // in basso, attorno all'interruttore dove arriva la scarpa: vernice consumata a strisce
        for (int i = 0; i < roundToInt (16.0f * wear); ++i)
            chip ({ body.getCentreX() + (random.nextFloat() - 0.5f) * 220.0f,
                    body.getBottom() - 24.0f - random.nextFloat() * 110.0f },
                  1.5f + random.nextFloat() * 5.0f, 2.5f, 0.8f);

        // qualche colpo sparso sulla faccia
        for (int i = 0; i < roundToInt (10.0f * wear); ++i)
            chip ({ body.getX() + 30.0f + random.nextFloat() * (body.getWidth() - 60.0f),
                    body.getY() + 30.0f + random.nextFloat() * (body.getHeight() - 60.0f) },
                  1.0f + random.nextFloat() * 2.5f);

        // graffi: una riga chiara (metallo) con l'ombra scura accanto
        for (int i = 0; i < roundToInt (100.0f * wear); ++i)
        {
            const Point<float> a (body.getX() + random.nextFloat() * body.getWidth(),
                                  body.getY() + random.nextFloat() * body.getHeight());
            const float angle = random.nextFloat() * MathConstants<float>::pi;
            const float length = 6.0f + std::pow (random.nextFloat(), 2.0f) * 80.0f;
            const Point<float> b (a.x + length * std::cos (angle), a.y + length * std::sin (angle));
            const Point<float> mid ((a + b) * 0.5f + Point<float> ((random.nextFloat() - 0.5f) * 8.0f, (random.nextFloat() - 0.5f) * 8.0f));

            Path scratch;
            scratch.startNewSubPath (a);
            scratch.quadraticTo (mid, b);
            g.setColour (Colours::black.withAlpha (0.12f + 0.12f * random.nextFloat()));
            g.strokePath (scratch, PathStrokeType (0.9f), AffineTransform::translation (0.6f, 0.8f));
            g.setColour (Colours::white.withAlpha (0.25f + 0.3f * random.nextFloat()));
            g.strokePath (scratch, PathStrokeType (0.6f + 0.6f * random.nextFloat()));
        }

        // sporco verso i bordi
        g.setGradientFill (ColourGradient (Colours::transparentBlack, body.getCentreX(), body.getCentreY(),
                                           Colour (0xff2a2010).withAlpha (0.28f * wear), body.getX(), body.getY(), true));
        g.fillRoundedRectangle (body, cornerRadius);
    }

    void engrave (Graphics& g, const PedalProcessor::Look& look, const String& s,
                  juce::Rectangle<float> area, const Font& font)
    {
        g.setFont (font);
        g.setColour (Colours::white.withAlpha (0.3f));   // bordo chiaro dell'incisione
        g.drawText (s, area.translated (0.0f, 1.2f), Justification::centred, false);
        g.setColour (look.ink);
        g.drawText (s, area, Justification::centred, false);
    }

    /** Inchiostro funzionale: tacche ed etichette delle manopole, nomi dei pulsanti (resta leggibile). */
    void paintInk (Graphics& g, const PedalProcessor& pedal, const PedalArt::Layout& l)
    {
        const auto& look = pedal.getInfo().look;
        for (size_t i = 0; i < l.knobs.size(); ++i)
        {
            const auto b = l.knobs[i];
            const auto c = b.getCentre();
            const float radius = b.getWidth() * 0.5f;

            g.setColour (look.ink.withAlpha (0.8f));
            for (int t = 0; t <= 10; ++t)
            {
                const float a = PedalArt::startAngle + (float) t / 10.0f * (PedalArt::endAngle - PedalArt::startAngle);
                const float r1 = radius + 5.0f, r2 = radius + (t % 5 == 0 ? 15.0f : 10.0f);
                g.drawLine (c.x + r1 * std::sin (a), c.y - r1 * std::cos (a),
                            c.x + r2 * std::sin (a), c.y - r2 * std::cos (a), t % 5 == 0 ? 2.2f : 1.4f);
            }

            engrave (g, look, pedal.getKnobs()[(int) i]->getName (32).toUpperCase(), PedalArt::labelArea (b),
                     Fonts::display (b.getWidth() < 80.0f ? 14.0f : 16.0f));
        }

        for (size_t i = 0; i < l.faders.size(); ++i)
        {
            const auto f = l.faders[i];
            const auto* param = pedal.getFaders()[(int) i];
            g.setColour (look.ink.withAlpha (0.8f));
            for (int t = 0; t <= 6; ++t)   // tacche ogni sesto della corsa, più lunghe agli estremi e al centro
            {
                const float y = f.getBottom() - f.getHeight() * (float) t / 6.0f;
                const float w = (t % 3 == 0) ? 9.0f : 5.0f;
                g.drawLine (f.getCentreX() - 6.0f - w, y, f.getCentreX() - 6.0f, y, t % 3 == 0 ? 1.8f : 1.1f);
                g.drawLine (f.getCentreX() + 6.0f, y, f.getCentreX() + 6.0f + w, y, t % 3 == 0 ? 1.8f : 1.1f);
            }
            engrave (g, look, param->getName (32).toUpperCase(), PedalArt::faderLabelArea (f), Fonts::display (13.0f));

            // scala del primo cursore (massimo, centro, minimo) a sinistra della fila
            if (i == 0)
            {
                const auto unitText = [] (float v) { return (v > 0.0f ? "+" : "") + String (roundToInt (v)); };
                const auto& r = param->range;
                for (auto [frac, v] : { std::pair { 1.0f, r.end }, { 0.5f, (r.start + r.end) * 0.5f }, { 0.0f, r.start } })
                {
                    const float y = f.getBottom() - f.getHeight() * frac;
                    engrave (g, look, unitText (v), { f.getX() - 40.0f, y - 8.0f, 30.0f, 16.0f }, Fonts::mono (12.0f));
                }
                if (param->getLabel().isNotEmpty())
                    engrave (g, look, param->getLabel(), { f.getX() - 40.0f, f.getY() - 34.0f, 30.0f, 14.0f }, Fonts::display (11.0f));
            }
        }
    }

    /** Inchiostro decorativo (disegno, nome, sottotitolo): può consumarsi molto. */
    void paintArt (Graphics& g, const PedalProcessor& pedal, const PedalArt::Layout& l)
    {
        const auto& look = pedal.getInfo().look;

        if (! look.emblem.empty() && ! l.art.isEmpty())
        {
            const auto bounds = Artwork::getBounds (look.emblem);
            // non oltre 220: sui pedali con pochi comandi il disegno resta proporzionato
            const float h = jmin (l.art.getHeight(), 220.0f);
            const auto area = l.art.withSizeKeepingCentre (jmin (l.art.getWidth(), h * 1.6f), h);
            const auto fitted = RectanglePlacement (RectanglePlacement::centred).getTransformToFit (bounds, area);
            // ombra chiara sotto ogni parte, trasparente quanto la parte (gli echi che sfumano non hanno un'ombra piena)
            for (size_t i = 0; i < look.emblem.fills.size(); ++i)
            {
                const float a = i < look.emblem.fillColours.size() ? look.emblem.fillColours[i].getFloatAlpha() : 1.0f;
                g.setColour (Colours::white.withAlpha (0.3f * a));
                g.fillPath (look.emblem.fills[i], fitted.translated (0.0f, 1.2f));
            }
            for (size_t i = 0; i < look.emblem.fills.size(); ++i)
            {
                g.setColour (i < look.emblem.fillColours.size() ? look.emblem.fillColours[i] : look.ink);
                g.fillPath (look.emblem.fills[i], fitted);
            }
            g.setColour (look.enclosureTop.interpolatedWith (look.enclosureBottom, 0.5f));
            for (auto& part : look.emblem.cuts)
                g.fillPath (part, fitted);
            g.setColour (look.ink);
            for (auto& part : look.emblem.overs)
                g.fillPath (part, fitted);
            g.setColour (look.enclosureTop.interpolatedWith (look.enclosureBottom, 0.5f));
            for (auto& part : look.emblem.overCuts)
                g.fillPath (part, fitted);
        }

        auto text = l.name;
        const auto lines = nameLines (pedal.getInfo().name);
        const float size = lines.size() > 1 ? nameFontTwoLines : nameFont;
        for (auto& line : lines)
            engrave (g, look, line, text.removeFromTop (size + 4.0f), Fonts::display (size));

        if (look.subtitle.isNotEmpty())
        {
            text.removeFromTop (4.0f);
            g.setColour (look.ink.withAlpha (0.45f));
            g.drawLine (l.body.getCentreX() - 100.0f, text.getY(), l.body.getCentreX() + 100.0f, text.getY(), 1.0f);
            engrave (g, look, look.subtitle, text.removeFromTop (24.0f).translated (0.0f, 3.0f), Fonts::display (13.0f));
        }
    }

    /** Inchiostro consumato: chiazze dove è sparito (rumore liscio) e grana fine.
        Le chiazze sono in unità del pedale, così miniatura e finestra si consumano uguali. */
    void wearInk (Image& ink, float wear, float pixelsPerUnit)
    {
        const float threshold = 0.45f * wear;
        const float coarse = 35.0f * pixelsPerUnit, fine = 9.0f * pixelsPerUnit;
        Image::BitmapData data (ink, Image::BitmapData::readWrite);

        for (int y = 0; y < data.height; ++y)
        {
            for (int x = 0; x < data.width; ++x)
            {
                auto pixel = data.getPixelColour (x, y);
                if (pixel.getAlpha() == 0)
                    continue;

                const float n = 0.6f * valueNoise ((float) x / coarse, (float) y / coarse, 11)
                              + 0.4f * valueNoise ((float) x / fine, (float) y / fine, 23);
                float keep = jlimit (0.0f, 1.0f, (n - threshold) / 0.12f);
                if (pixelsPerUnit > 1.0f && hash (x, y, 5) < 0.18f * wear)   // grana: solo dove si vede
                    keep *= 0.35f;

                if (keep < 1.0f)
                    data.setPixelColour (x, y, pixel.withMultipliedAlpha (keep));
            }
        }
    }
}

//==============================================================================
PedalArt::Layout PedalArt::layout (const PedalProcessor& pedal)
{
    const auto& look = pedal.getInfo().look;
    Layout l;
    l.body = { 12.0f, 6.0f, width - 24.0f, height - 18.0f };
    l.led = { l.body.getCentreX(), l.body.getY() + 34.0f };

    // manopole a file, dall'alto
    const int n = pedal.getKnobs().size();
    auto rows = look.knobRows.empty() ? automaticRows (n) : look.knobRows;
    const float left = l.body.getX() + 28.0f, span = l.body.getWidth() - 56.0f;
    float y = l.body.getY() + 70.0f;
    int k = 0;

    // tutte le file con la stessa grandezza, quella della fila più piena
    int widest = 0;
    for (const int count : rows)
        widest = jmax (widest, count);
    // con più file le manopole sono più piccole, così resta posto per il disegno
    const bool single = rows.size() <= 1;
    const bool hasButtons = ! pedal.getSelectors().empty() || ! pedal.getSwitches().isEmpty();
    const float base = widest <= 1 ? 130.0f : widest == 2 ? (single ? 112.0f : 96.0f)
                     : widest == 3 ? (single ? 96.0f : 80.0f) : 64.0f;

    for (const int count : rows)
    {
        const auto sizeOf = [&] (int index)
        {
            return base * ((size_t) index < look.knobScale.size() ? look.knobScale[(size_t) index] : 1.0f);
        };

        float rowHeight = 0.0f;
        for (int i = 0; i < count && k + i < n; ++i)
            rowHeight = jmax (rowHeight, sizeOf (k + i));

        const float step = span / (float) count;
        for (int i = 0; i < count && k < n; ++i, ++k)
        {
            const float s = sizeOf (k);
            l.knobs.push_back (juce::Rectangle<float> (s, s).withCentre ({ left + step * ((float) i + 0.5f), y + rowHeight * 0.5f }));
        }
        // tra due file: etichetta, valore e tacche della fila sotto; con una fila sola basta meno, ma non se
        // sotto ci sono selettori o interruttori (coprivano il valore: Whammy, Vocal Tune)
        y += rowHeight + (single && ! hasButtons ? 60.0f : 76.0f);
    }

    // cursori in fila: la corsa, poi nome e valore sotto; a sinistra c'è posto per la scala
    if (const int nf = pedal.getFaders().size(); nf > 0)
    {
        const float scaleRoom = 34.0f, travel = 230.0f, top = y + 24.0f;
        const float step = (span - scaleRoom) / (float) nf;
        for (int i = 0; i < nf; ++i)
            l.faders.push_back (juce::Rectangle<float> (step, travel)
                                    .withPosition (left + scaleRoom + step * (float) i, top));
        y = top + travel + 66.0f;
    }

    // selettori e interruttori in fila
    const int buttons = (int) pedal.getSelectors().size() + pedal.getSwitches().size();
    if (buttons > 0)
    {
        const float gap = 14.0f, h = 40.0f;
        const float w = buttons == 1 ? 220.0f : (span - gap * (float) (buttons - 1)) / (float) buttons;
        float x = l.body.getCentreX() - (w * (float) buttons + gap * (float) (buttons - 1)) * 0.5f;
        for (int i = 0; i < buttons; ++i, x += w + gap)
            l.buttons.push_back ({ x, y - 6.0f, w, h });
        y += h + 6.0f;
    }

    // dal basso: interruttore a pedale, nome, sottotitolo; il disegno prende quel che resta
    l.footswitch = juce::Rectangle<float> (84.0f, 84.0f).withCentre ({ l.body.getCentreX(), l.body.getBottom() - 70.0f });

    l.nameLines = nameLines (pedal.getInfo().name).size();
    const float nameHeight = l.nameLines > 1 ? 2.0f * (nameFontTwoLines + 4.0f) : nameFont + 4.0f;
    const float total = nameHeight + (look.subtitle.isNotEmpty() ? 30.0f : 0.0f);
    l.name = { l.body.getX() + 20.0f, l.footswitch.getY() - 16.0f - total, l.body.getWidth() - 40.0f, total };

    l.art = juce::Rectangle<float>::leftTopRightBottom (l.body.getX() + 40.0f, y + 12.0f,
                                                        l.body.getRight() - 40.0f, l.name.getY() - 12.0f);
    if (l.art.getHeight() < 40.0f)
        l.art = {};
    return l;
}

juce::Rectangle<float> PedalArt::labelArea (juce::Rectangle<float> knob)
{
    return knob.withY (knob.getBottom() + 20.0f).withHeight (20.0f).expanded (24.0f, 0.0f);
}

juce::Rectangle<float> PedalArt::valueArea (juce::Rectangle<float> knob)
{
    return labelArea (knob).translated (0.0f, 20.0f);
}

juce::Rectangle<float> PedalArt::faderLabelArea (juce::Rectangle<float> travel)
{
    return travel.withY (travel.getBottom() + 18.0f).withHeight (16.0f).expanded (6.0f, 0.0f);
}

juce::Rectangle<float> PedalArt::faderValueArea (juce::Rectangle<float> travel)
{
    return faderLabelArea (travel).translated (0.0f, 17.0f);
}

void PedalArt::drawFader (Graphics& g, juce::Rectangle<float> travel, float position01, const PedalProcessor::Look& look)
{
    const float y = travel.getBottom() - jlimit (0.0f, 1.0f, position01) * travel.getHeight();
    const auto cap = juce::Rectangle<float> (jmin (34.0f, travel.getWidth() - 6.0f), 22.0f).withCentre ({ travel.getCentreX(), y });

    g.setColour (Colours::black.withAlpha (0.4f));
    g.fillRoundedRectangle (cap.translated (0.0f, 3.0f), 3.0f);
    g.setGradientFill (ColourGradient (look.knob.brighter (0.5f), cap.getX(), cap.getY(),
                                       look.knob.darker (0.5f), cap.getX(), cap.getBottom(), false));
    g.fillRoundedRectangle (cap, 3.0f);
    g.setColour (Colours::black.withAlpha (0.5f));
    g.drawRoundedRectangle (cap, 3.0f, 0.8f);

    // righe di presa e la linea di riferimento al centro
    g.setColour (Colours::white.withAlpha (0.12f));
    for (float dy : { -6.0f, -3.0f, 3.0f, 6.0f })
        g.drawLine (cap.getX() + 4.0f, y + dy, cap.getRight() - 4.0f, y + dy, 0.8f);
    g.setColour (look.pointer);
    g.drawLine (cap.getX() + 2.0f, y, cap.getRight() - 2.0f, y, 2.2f);
}

juce::Rectangle<float> PedalArt::fit (juce::Rectangle<float> area)
{
    const float scale = jmin (area.getWidth() / width, area.getHeight() / height);
    return area.withSizeKeepingCentre (width * scale, height * scale);
}

//==============================================================================
Image PedalArt::renderEnclosure (const PedalProcessor& pedal, float pixelsPerUnit, bool withFootswitch)
{
    const int w = jmax (1, roundToInt (width * pixelsPerUnit)), h = jmax (1, roundToInt (height * pixelsPerUnit));
    const auto& look = pedal.getInfo().look;
    const auto l = layout (pedal);
    const auto scale = AffineTransform::scale (pixelsPerUnit);

    Image enclosure (Image::ARGB, w, h, true);
    {
        Graphics g (enclosure);
        g.addTransform (scale);
        paintBody (g, l, look);
        if (look.wear > 0.0f)
            paintWear (g, l.body, look.wear);
    }

    // inchiostro su livelli a parte, consumati e poi appoggiati sul corpo: le tacche e le
    // etichette poco (devono restare leggibili), disegno e nome molto
    Graphics g (enclosure);
    for (const bool art : { false, true })
    {
        Image ink (Image::ARGB, w, h, true);
        {
            Graphics gi (ink);
            gi.addTransform (scale);
            if (art) paintArt (gi, pedal, l); else paintInk (gi, pedal, l);
        }
        if (look.wear > 0.0f)
            wearInk (ink, art ? look.wear : look.wear * 0.25f, pixelsPerUnit);
        g.drawImageAt (ink, 0, 0);
    }

    // l'interruttore a pedale è cromato: sopra l'usura, non si consuma
    g.addTransform (scale);
    if (withFootswitch)
        paintFootswitch (g, l.footswitch);
    return enclosure;
}

void PedalArt::drawKnob (Graphics& g, juce::Rectangle<float> knob, float position01, const PedalProcessor::Look& look,
                         int knobIndex)
{
    const auto colour = look.knobColour (knobIndex);
    const float size = knob.getWidth();
    const auto c = knob.getCentre();
    const float angle = startAngle + jlimit (0.0f, 1.0f, position01) * (endAngle - startAngle);

    g.setColour (Colours::black.withAlpha (0.35f));
    g.fillEllipse (knob.translated (0.0f, size * 0.05f).expanded (1.0f));

    g.setGradientFill (ColourGradient (colour.brighter (0.35f), c.x, knob.getY(),
                                       colour.darker (0.6f), c.x, knob.getBottom(), false));
    g.fillEllipse (knob);

    const auto face = knob.reduced (size * 0.1f);
    g.setGradientFill (ColourGradient (colour.brighter (0.55f), face.getX() + face.getWidth() * 0.3f, face.getY(),
                                       colour, face.getCentreX(), face.getBottom(), true));
    g.fillEllipse (face);
    g.setColour (Colours::black.withAlpha (0.5f));
    g.drawEllipse (face, jmax (0.5f, size * 0.01f));

    const float r1 = size * 0.12f, r2 = size * 0.44f;
    Path line;
    line.startNewSubPath (c.x + r1 * std::sin (angle), c.y - r1 * std::cos (angle));
    line.lineTo (c.x + r2 * std::sin (angle), c.y - r2 * std::cos (angle));
    g.setColour (look.pointer);
    g.strokePath (line, PathStrokeType (size * 0.05f, PathStrokeType::curved, PathStrokeType::rounded));
}

void PedalArt::drawLed (Graphics& g, Point<float> centre, bool lit, const PedalProcessor::Look& look)
{
    const auto led = juce::Rectangle<float> (14.0f, 14.0f).withCentre (centre);
    if (lit)
    {
        g.setColour (look.led.withAlpha (0.25f));
        g.fillEllipse (led.expanded (10.0f));
        g.setColour (look.led.withAlpha (0.45f));
        g.fillEllipse (led.expanded (4.0f));
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.9f), led.getCentreX() - 2.0f, led.getCentreY() - 3.0f,
                                           look.led, led.getCentreX(), led.getBottom(), true));
    }
    else
    {
        g.setGradientFill (ColourGradient (look.led.withMultipliedBrightness (0.55f).withMultipliedSaturation (0.6f),
                                           led.getCentreX() - 2.0f, led.getCentreY() - 3.0f,
                                           look.led.withMultipliedBrightness (0.25f), led.getCentreX(), led.getBottom(), true));
    }
    g.fillEllipse (led);
    g.setColour (Colours::black.withAlpha (0.4f));
    g.drawEllipse (led.expanded (1.5f), 1.2f);
}

void PedalArt::drawThumbnail (Graphics& g, const PedalProcessor& pedal, const Image& enclosure,
                              juce::Rectangle<float> area, bool lit)
{
    const auto r = fit (area);
    g.drawImage (enclosure, r, RectanglePlacement::stretchToFit);

    Graphics::ScopedSaveState state (g);
    g.addTransform (AffineTransform::scale (r.getWidth() / width).translated (r.getX(), r.getY()));

    const auto l = layout (pedal);
    const auto& look = pedal.getInfo().look;
    for (size_t i = 0; i < l.knobs.size(); ++i)
    {
        const auto& range = pedal.getKnobs()[(int) i]->range;
        drawKnob (g, l.knobs[i], range.convertTo0to1 (pedal.getKnobDisplayValue ((int) i)), look, (int) i);
    }
    for (size_t i = 0; i < l.faders.size(); ++i)
    {
        const auto* f = pedal.getFaders()[(int) i];
        drawFader (g, l.faders[i], f->range.convertTo0to1 (f->get()), look);
    }
    drawLed (g, l.led, lit, look);
}
