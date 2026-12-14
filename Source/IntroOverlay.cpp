#include "IntroOverlay.h"

using namespace juce;

namespace
{
    // Coordinate del logo (assets/logo.svg, 512 x 512): centro della corona, raggi, plettro
    constexpr float centre = 256.0f, innerRadius = 118.0f, baseRadius = 174.0f, tipRadius = 195.0f;
    constexpr float cutFrom = 4.0f, cutTo = 296.0f;      // la corona va da 4° a 296° (il taglio in alto a destra)
    constexpr float toothStep = 15.0f, toothCentre = 7.5f, toothBase = 4.2f, toothTip = 1.75f;   // 24 denti
    const Point<float> pickHome { 394.6f, 176.0f };
    constexpr float pickScale = 84.0f, pickAngle = 60.0f;

    // Tempi (ms)
    constexpr double pickIn = 0.0, pickLand = 1050.0;
    constexpr double gearIn = 700.0, gearLock = 2700.0;
    constexpr double nameIn = 2600.0, letterStep = 55.0, letterMs = 420.0;
    constexpr double cableIn = 3200.0, cableMs = 600.0;
    constexpr double versionIn = 3650.0, charMs = 38.0;
    constexpr float gearTravel = 1300.0f;                // la corona arriva da così lontano (unità del logo)

    const Colour pickColour { 0xfff5c518 };              // il giallo del logo

    float clamp01 (double v)                          { return (float) jlimit (0.0, 1.0, v); }
    float ramp (double t, double from, double ms)     { return clamp01 ((t - from) / ms); }
    float easeOutCubic (float f)                      { return 1.0f - std::pow (1.0f - f, 3.0f); }
    float easeInOut (float f)                         { return f < 0.5f ? 4.0f * f * f * f : 1.0f - std::pow (-2.0f * f + 2.0f, 3.0f) * 0.5f; }
    float easeOutBack (float f, float c1 = 1.70158f)
    {
        const float c3 = c1 + 1.0f, u = f - 1.0f;
        return 1.0f + c3 * u * u * u + c1 * u * u;
    }

    /** Raggio del bordo esterno della corona all'angolo a (gradi): dente pieno, fianco, fondo. */
    float outerRadius (float a)
    {
        float d = std::fmod (a - toothCentre, toothStep);
        if (d < 0.0f)
            d += toothStep;
        d = jmin (d, toothStep - d);

        if (d <= toothTip)  return tipRadius;
        if (d >= toothBase) return baseRadius;
        return tipRadius + (baseRadius - tipRadius) * (d - toothTip) / (toothBase - toothTip);
    }

    Point<float> polar (float radius, float degrees)
    {
        const float a = degreesToRadians (degrees);
        return { centre + radius * std::cos (a), centre + radius * std::sin (a) };
    }

    /** La corona a forma di C del logo: denti fuori, foro tondo, taglio dritto dove sta il plettro. */
    Path makeGear()
    {
        Path p;
        p.startNewSubPath (polar (outerRadius (cutFrom), cutFrom));
        for (float a = cutFrom + 0.25f; a < cutTo; a += 0.25f)
            p.lineTo (polar (outerRadius (a), a));
        p.lineTo (polar (outerRadius (cutTo), cutTo));
        for (float a = cutTo; a > cutFrom; a -= 2.0f)
            p.lineTo (polar (innerRadius, a));
        p.lineTo (polar (innerRadius, cutFrom));
        p.closeSubPath();
        return p;
    }

    /** Il plettro del logo, di misura unitaria (punta verso +y), centrato in 0. */
    Path makePick()
    {
        Path p;
        p.startNewSubPath (0.0f, -1.0f);
        p.cubicTo (0.62f, -1.0f, 1.0f, -0.72f, 1.0f, -0.3f);
        p.cubicTo (1.0f, 0.18f, 0.42f, 0.72f, 0.0f, 1.0f);
        p.cubicTo (-0.42f, 0.72f, -1.0f, 0.18f, -1.0f, -0.3f);
        p.cubicTo (-1.0f, -0.72f, -0.62f, -1.0f, 0.0f, -1.0f);
        p.closeSubPath();
        return p;
    }
}

//==============================================================================
IntroOverlay::IntroOverlay (String versionToShow, std::function<void()> onFinishedToCall)
    : version (std::move (versionToShow)),
      onFinished (std::move (onFinishedToCall)),
      vblank (this, [this] { tick(); }),
      gear (makeGear()),
      pick (makePick())
{
    setOpaque (false);
    setTitle ("ChainRig intro: tap to skip");
}

double IntroOverlay::now() const
{
    if (frozenMs >= 0.0)
        return frozenMs;
    return startMs > 0.0 ? Time::getMillisecondCounterHiRes() - startMs + skipOffsetMs : 0.0;
}

void IntroOverlay::showFrameForTest (double ms)
{
    frozenMs = ms;
    setAlpha (1.0f - easeInOut (ramp (ms, fadeAtMs, lengthMs - fadeAtMs)));
    repaint();
}

void IntroOverlay::tick()
{
    if (finished || frozenMs >= 0.0)
        return;

    // parte quando la finestra si vede davvero (l'avvio di ChainRig prende qualche istante prima)
    if (startMs <= 0.0)
    {
        if (! isShowing())
            return;
        startMs = Time::getMillisecondCounterHiRes();
    }

    const double t = now();
    setAlpha (1.0f - easeInOut (ramp (t, fadeAtMs, lengthMs - fadeAtMs)));
    repaint();

    if (t >= lengthMs)
    {
        finished = true;
        if (onFinished != nullptr)
            onFinished();   // MainComponent toglie l'animazione (in modo asincrono)
    }
}

void IntroOverlay::mouseDown (const MouseEvent&)
{
    // un tocco salta alla dissolvenza finale
    if (frozenMs < 0.0 && now() < fadeAtMs)
        skipOffsetMs += fadeAtMs - now();
}

//==============================================================================
void IntroOverlay::paint (Graphics& g)
{
    const double t = now();
    const auto bounds = getLocalBounds().toFloat();

    // fondo: grafite con un alone appena più chiaro attorno al logo
    const float size = jmin (bounds.getWidth() * 0.30f, bounds.getHeight() * 0.42f);   // lato del logo in pixel
    const Point<float> logoCentre { bounds.getCentreX(), bounds.getY() + bounds.getHeight() * 0.38f };

    g.fillAll (Palette::background);
    g.setGradientFill (ColourGradient (Palette::panelLight.withAlpha (0.9f), logoCentre,
                                       Palette::background, logoCentre.translated (bounds.getWidth() * 0.55f, 0.0f), true));
    g.fillRect (bounds);

    const float zoom = 1.0f + 0.05f * easeInOut (ramp (t, fadeAtMs, lengthMs - fadeAtMs));
    const float s = size / 512.0f * zoom;
    const auto toScreen = AffineTransform::translation (-centre, -centre).scaled (s).translated (logoCentre);

    // ---- il rig: arriva rotolando da sinistra (il giro segue la strada fatta) e si ferma sul plettro
    const float gearProgress = easeOutBack (ramp (t, gearIn, gearLock - gearIn), 0.9f);
    if (t >= gearIn)
    {
        const float dx = -gearTravel * (1.0f - gearProgress);
        const float angle = dx / tipRadius;   // rotola: avanza di r·angolo
        const auto gearTransform = AffineTransform::rotation (angle, centre, centre).translated (dx, 0.0f).followedBy (toScreen);
        const float alpha = ramp (t, gearIn, 250.0);

        // all'arrivo un lampo sui denti
        const float flash = t >= gearLock ? 1.0f - ramp (t, gearLock, 500.0) : 0.0f;
        auto shape = gear;
        shape.applyTransform (gearTransform);

        DropShadow (Palette::accent.withAlpha (0.25f + 0.45f * flash), roundToInt (18.0f + 22.0f * flash), {}).drawForPath (g, shape);
        g.setColour (Palette::accent.interpolatedWith (pickColour, flash * 0.6f).withMultipliedAlpha (alpha));
        g.fillPath (shape);
    }

    // ---- il plettro: entra girando dall'alto a destra lungo una curva e si posa
    if (t >= pickIn)
    {
        const float f = ramp (t, pickIn, pickLand - pickIn);
        const float e = easeOutCubic (f);
        const Point<float> from { 860.0f, -300.0f }, via { 760.0f, 120.0f };
        const auto a = from + (via - from) * e, b = via + (pickHome - via) * e;
        const auto position = a + (b - a) * e;

        // all'arrivo del rig il plettro pulsa
        const float pulse = t >= gearLock ? std::sin (MathConstants<float>::pi * ramp (t, gearLock, 320.0)) : 0.0f;
        const float scale = pickScale * (0.35f + 0.65f * easeOutBack (f)) * (1.0f + 0.14f * pulse);
        const float angle = degreesToRadians (pickAngle - 540.0f * (1.0f - e));

        auto shape = pick;
        shape.applyTransform (AffineTransform::scale (scale).rotated (angle).translated (position).followedBy (toScreen));

        DropShadow (pickColour.withAlpha (0.35f + 0.4f * pulse), roundToInt (16.0f + 20.0f * pulse), {}).drawForPath (g, shape);
        g.setColour (pickColour.withMultipliedAlpha (ramp (t, pickIn, 160.0)));
        g.fillPath (shape);

        // onda che parte dal plettro quando il rig lo raggiunge
        if (t >= gearLock && t < gearLock + 700.0)
        {
            const float w = ramp (t, gearLock, 700.0);
            const auto c = pickHome.transformedBy (toScreen);
            const float r = s * (70.0f + 300.0f * easeOutCubic (w));
            g.setColour (pickColour.withAlpha (0.55f * (1.0f - w)));
            g.drawEllipse (Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c), 3.0f * (1.0f - w) + 0.5f);
        }
    }

    // ---- il nome: CHAIN chiaro, RIG ambra, ogni lettera sale da sotto con un piccolo rimbalzo
    const String name ("CHAINRIG");
    const auto nameFont = Fonts::display (jmax (40.0f, size * 0.30f));
    const float tracking = nameFont.getHeight() * 0.09f;
    const float nameTop = logoCentre.y + tipRadius * s / zoom + size * 0.16f;

    Array<float> widths;
    float total = -tracking;
    for (int i = 0; i < name.length(); ++i)
    {
        widths.add (GlyphArrangement::getStringWidth (nameFont, name.substring (i, i + 1)));
        total += widths.getLast() + tracking;
    }

    const float nameLeft = bounds.getCentreX() - total * 0.5f;
    float x = nameLeft;
    g.setFont (nameFont);

    for (int i = 0; i < name.length(); ++i)
    {
        const double at = nameIn + i * letterStep;
        if (t >= at)
        {
            const float f = ramp (t, at, letterMs);
            const float rise = (1.0f - easeOutBack (f, 2.2f)) * nameFont.getHeight() * 0.55f;
            const float letterScale = 0.7f + 0.3f * easeOutBack (f, 1.4f);
            const auto box = Rectangle<float> (widths[i] + 4.0f, nameFont.getHeight()).withPosition (x - 2.0f, nameTop + rise);

            Graphics::ScopedSaveState state (g);
            g.addTransform (AffineTransform::scale (letterScale, letterScale, box.getCentreX(), box.getBottom()));
            g.setColour ((i < 5 ? Palette::text : Palette::accent).withMultipliedAlpha (ramp (t, at, 160.0)));
            g.drawText (name.substring (i, i + 1), box, Justification::centred, false);
        }
        x += widths[i] + tracking;
    }

    // ---- il cavo sotto il nome, da un jack all'altro
    const float cableY = nameTop + nameFont.getHeight() + size * 0.05f;
    if (t >= cableIn)
    {
        const float f = easeInOut (ramp (t, cableIn, cableMs));
        const float x0 = nameLeft, x1 = nameLeft + total;
        g.setColour (Palette::accent.withAlpha (0.8f));
        g.fillRoundedRectangle (x0, cableY - 1.5f, (x1 - x0) * f, 3.0f, 1.5f);

        g.setColour (Palette::accent);
        g.fillEllipse (Rectangle<float> (12.0f, 12.0f).withCentre ({ x0, cableY }).withSizeKeepingCentre (12.0f * ramp (t, cableIn, 120.0), 12.0f * ramp (t, cableIn, 120.0)));
        const float end = ramp (t, cableIn + cableMs - 60.0, 160.0);
        g.fillEllipse (Rectangle<float> (12.0f * end, 12.0f * end).withCentre ({ x1, cableY }));
    }

    // ---- la versione, scritta un carattere alla volta
    if (t >= versionIn)
    {
        const String text ("VERSION " + version);
        const int shown = jmin (text.length(), 1 + (int) ((t - versionIn) / charMs));
        const auto font = Fonts::mono (jmax (14.0f, size * 0.052f));
        const float w = GlyphArrangement::getStringWidth (font, text);
        const auto line = Rectangle<float> (w + 40.0f, font.getHeight() * 1.4f)
                              .withPosition (bounds.getCentreX() - w * 0.5f, cableY + size * 0.07f);

        g.setFont (font);
        g.setColour (Palette::textDim);
        g.drawText (text.substring (0, shown), line, Justification::centredLeft, false);

        // cursore che lampeggia finché si scrive e poco dopo
        if (shown < text.length() || (std::fmod (t, 500.0) < 250.0 && t < versionIn + text.length() * charMs + 900.0))
        {
            const float cx = line.getX() + GlyphArrangement::getStringWidth (font, text.substring (0, shown)) + 4.0f;
            g.setColour (Palette::accent);
            g.fillRect (Rectangle<float> (font.getHeight() * 0.5f, font.getHeight() * 0.9f).withPosition (cx, line.getCentreY() - font.getHeight() * 0.45f));
        }
    }
}
