#include "Artwork.h"

using namespace juce;

namespace
{
    /** Arto o coda: spezzata ammorbidita (curve tra i punti medi), resa come tratto pieno. */
    Path limb (std::initializer_list<Point<float>> points, float width)
    {
        const std::vector<Point<float>> p (points);
        Path line;
        line.startNewSubPath (p.front());
        for (size_t i = 1; i + 1 < p.size(); ++i)
            line.quadraticTo (p[i], (p[i] + p[i + 1]) * 0.5f);
        line.lineTo (p.back());

        Path stroked;
        PathStrokeType (width, PathStrokeType::curved, PathStrokeType::rounded).createStrokedPath (stroked, line);
        return stroked;
    }

    Path ellipse (float x, float y, float w, float h)
    {
        Path e;
        e.addEllipse (x, y, w, h);
        return e;
    }
}

juce::Rectangle<float> Artwork::getBounds (const Drawing& d)
{
    juce::Rectangle<float> r;
    for (auto* parts : { &d.fills, &d.overs })
        for (auto& p : *parts)
            r = r.isEmpty() ? p.getBounds() : r.getUnion (p.getBounds());
    return r;
}

Artwork::Drawing Artwork::centurionCentaur()
{
    Drawing d;
    auto& parts = d.fills;

    // corpo del cavallo: groppa, ventre, petto
    parts.push_back (ellipse (44, 100, 50, 48));
    parts.push_back (ellipse (56, 104, 100, 46));
    parts.push_back (ellipse (124, 98, 44, 50));

    // zampe posteriori, anteriore poggiata, anteriore alzata
    parts.push_back (limb ({ { 62, 136 }, { 54, 160 }, { 64, 178 }, { 61, 192 } }, 9.0f));
    parts.push_back (limb ({ { 80, 140 }, { 74, 162 }, { 84, 178 }, { 82, 192 } }, 8.0f));
    parts.push_back (limb ({ { 140, 140 }, { 143, 166 }, { 140, 192 } }, 8.5f));
    parts.push_back (limb ({ { 154, 136 }, { 172, 150 }, { 166, 170 } }, 8.0f));
    for (auto [x, y] : { std::pair { 61.0f, 193.0f }, { 82.0f, 193.0f }, { 140.0f, 193.0f } })
        parts.push_back (ellipse (x - 6.5f, y - 4.0f, 13.0f, 7.0f));
    parts.push_back (ellipse (159.0f, 167.0f, 12.0f, 7.0f));

    // coda
    parts.push_back (limb ({ { 50, 112 }, { 30, 116 }, { 30, 138 }, { 33, 158 }, { 22, 172 } }, 7.0f));

    // busto umano, collo, testa e naso
    {
        Path torso;
        torso.startNewSubPath (134, 114);
        torso.lineTo (161, 114);
        torso.quadraticTo (167, 92, 160, 74);
        torso.quadraticTo (152, 63, 141, 66);
        torso.quadraticTo (131, 74, 134, 92);
        torso.closeSubPath();
        parts.push_back (torso);
    }
    {
        Path neck;
        neck.addRectangle (143.0f, 56.0f, 10.0f, 12.0f);
        parts.push_back (neck);
    }
    parts.push_back (ellipse (139, 40, 20, 20));
    {
        Path nose;
        nose.addTriangle (157, 47, 163, 53, 157, 55);
        parts.push_back (nose);
    }

    // elmo da centurione: calotta e cresta trasversale a ventaglio
    parts.push_back (ellipse (137, 36, 24, 15));
    {
        Path crest;
        crest.startNewSubPath (132, 42);
        crest.quadraticTo (149, 10, 167, 40);
        crest.quadraticTo (150, 26, 132, 42);
        crest.closeSubPath();
        parts.push_back (crest);
    }

    // braccio avanti con la lancia, scudo tondo sull'altro braccio
    parts.push_back (limb ({ { 155, 74 }, { 169, 86 }, { 179, 72 } }, 7.0f));
    {
        const Point<float> butt (128, 152), top (186, 30);
        parts.push_back (limb ({ butt, top }, 3.6f));

        const auto dir = (top - butt) / top.getDistanceFrom (butt);
        const Point<float> side (-dir.y, dir.x);
        Path head;
        head.addTriangle (top + dir * 16.0f, top + side * 5.0f, top - side * 5.0f);
        parts.push_back (head);
    }
    parts.push_back (ellipse (120, 70, 32, 32));

    // dettagli in negativo: bordo e borchia dello scudo, cintura, linea dell'elmo, zampe staccate dal corpo
    const auto cut = [&d] (Path p, float width)
    {
        Path stroked;
        PathStrokeType (width, PathStrokeType::curved, PathStrokeType::rounded).createStrokedPath (stroked, p);
        d.cuts.push_back (stroked);
    };
    {
        Path rim;
        rim.addEllipse (124.5f, 74.5f, 23.0f, 23.0f);
        cut (rim, 1.6f);
        Path boss;
        boss.addEllipse (133.0f, 83.0f, 6.0f, 6.0f);
        cut (boss, 1.4f);
    }
    {
        Path belt;
        belt.startNewSubPath (150.0f, 108.0f);
        belt.quadraticTo (156.0f, 109.5f, 163.0f, 107.0f);
        cut (belt, 1.6f);
    }
    {
        Path helmet;
        helmet.startNewSubPath (138.0f, 46.0f);
        helmet.quadraticTo (149.0f, 49.0f, 160.0f, 45.0f);
        cut (helmet, 1.4f);
        Path cheek;
        cheek.startNewSubPath (146.0f, 47.0f);
        cheek.lineTo (146.0f, 56.0f);
        cut (cheek, 1.3f);
    }
    {
        Path hind;
        hind.startNewSubPath (58.0f, 138.0f);
        hind.quadraticTo (68.0f, 148.0f, 82.0f, 146.0f);
        cut (hind, 1.4f);
        Path fore;
        fore.startNewSubPath (136.0f, 140.0f);
        fore.quadraticTo (146.0f, 146.0f, 158.0f, 140.0f);
        cut (fore, 1.4f);
    }
    return d;
}

Artwork::Drawing Artwork::tapeReels()
{
    Drawing d;
    constexpr float r = 44.0f, cy = 82.0f;
    for (const float cx : { 52.0f, 148.0f })
    {
        Path disc;
        disc.addEllipse (cx - r, cy - r, 2 * r, 2 * r);
        d.fills.push_back (disc);

        // tre finestre tra i raggi, il mozzo e il foro centrale
        for (int w = 0; w < 3; ++w)
        {
            const float a = juce::MathConstants<float>::twoPi * (float) w / 3.0f + 0.25f;
            Path window;
            window.addPieSegment (cx - r + 7, cy - r + 7, 2 * r - 14, 2 * r - 14, a, a + 1.55f, 0.42f);
            d.cuts.push_back (window);
        }
        Path hub;
        hub.addEllipse (cx - 6.0f, cy - 6.0f, 12.0f, 12.0f);
        d.cuts.push_back (hub);
    }

    // nastro: dal bordo esterno di ogni bobina giù ai rulli guida, poi dritto sopra la testina
    Path tape;
    tape.startNewSubPath (8.5f, 84.0f);
    tape.lineTo (18.0f, 160.0f);
    tape.lineTo (182.0f, 160.0f);
    tape.lineTo (191.5f, 84.0f);
    Path stroke;
    PathStrokeType (4.0f, PathStrokeType::mitered, PathStrokeType::butt).createStrokedPath (stroke, tape);
    d.fills.push_back (stroke);

    for (const float x : { 18.0f, 182.0f })   // rulli guida
    {
        Path roller;
        roller.addEllipse (x - 8.0f, 152.0f, 16.0f, 16.0f);
        d.fills.push_back (roller);
        Path pin;
        pin.addEllipse (x - 2.5f, 157.5f, 5.0f, 5.0f);
        d.cuts.push_back (pin);
    }

    // testine sotto il nastro: cancellazione, registrazione, lettura
    for (const float x : { 62.0f, 92.0f, 122.0f })
    {
        Path head;
        head.addRoundedRectangle (x, 164.0f, 16.0f, 20.0f, 3.0f);
        d.fills.push_back (head);
        Path headGap;
        headGap.addRectangle (x + 7.0f, 164.0f, 2.0f, 8.0f);
        d.cuts.push_back (headGap);
    }
    return d;
}

//==============================================================================
namespace
{
    constexpr float pi = MathConstants<float>::pi, twoPi = MathConstants<float>::twoPi;

    Path stroke (const Path& p, float width, bool rounded = true)
    {
        Path s;
        PathStrokeType (width, PathStrokeType::curved, rounded ? PathStrokeType::rounded : PathStrokeType::butt)
            .createStrokedPath (s, p);
        return s;
    }

    Path line (std::initializer_list<Point<float>> points)
    {
        Path p;
        bool first = true;
        for (auto q : points)
        {
            if (first) p.startNewSubPath (q); else p.lineTo (q);
            first = false;
        }
        return p;
    }

    Path polygon (std::initializer_list<Point<float>> points)
    {
        auto p = line (points);
        p.closeSubPath();
        return p;
    }

    Path circle (float cx, float cy, float r)
    {
        return ellipse (cx - r, cy - r, 2.0f * r, 2.0f * r);
    }

    Path box (float x, float y, float w, float h, float corner = 0.0f)
    {
        Path p;
        if (corner > 0.0f) p.addRoundedRectangle (x, y, w, h, corner); else p.addRectangle (x, y, w, h);
        return p;
    }

    /** Stella a quattro punte (scintilla). */
    Path sparkle (float cx, float cy, float r)
    {
        Path p;
        p.addStar ({ cx, cy }, 4, r * 0.28f, r);
        return p;
    }

    /** Curva campionata: f(t) con t da 0 a 1. */
    template <typename F>
    Path curve (F&& f, int steps = 80)
    {
        Path p;
        for (int i = 0; i <= steps; ++i)
        {
            const Point<float> q = f ((float) i / (float) steps);
            if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
        }
        return p;
    }
}

Artwork::Drawing Artwork::hydraulicPress()
{
    Drawing d;
    d.fills.push_back (box (14, 176, 172, 14, 3));    // basamento
    d.fills.push_back (box (24, 30, 14, 150));        // colonne
    d.fills.push_back (box (162, 30, 14, 150));
    d.fills.push_back (box (14, 14, 172, 24, 4));     // traversa
    d.fills.push_back (box (80, 38, 40, 24, 3));      // cilindro
    d.fills.push_back (box (93, 62, 14, 26));         // stelo
    d.fills.push_back (box (46, 88, 108, 12, 2));     // piatto

    // l'onda schiacciata: creste tagliate piatte sotto il piatto
    d.fills.push_back (stroke (curve ([] (float t)
    {
        const float x = 50.0f + 100.0f * t;
        const float s = std::tanh (3.0f * std::sin (twoPi * 2.0f * t)) / std::tanh (3.0f);
        return Point<float> (x, 140.0f + 24.0f * s);
    }, 120), 7.0f));

    for (const float x : { 60.0f, 140.0f })   // frecce verso il basso
        d.fills.push_back (polygon ({ { x - 9, 60 }, { x + 9, 60 }, { x, 76 } }));

    d.cuts.push_back (stroke (line ({ { 22, 26 }, { 178, 26 } }), 1.6f));
    for (const float x : { 31.0f, 169.0f })
    {
        d.cuts.push_back (circle (x, 183, 3.2f));
        d.cuts.push_back (stroke (line ({ { x, 48 }, { x, 168 } }), 1.4f));
    }
    d.cuts.push_back (stroke (line ({ { 84, 50 }, { 116, 50 } }), 1.4f));
    return d;
}

Artwork::Drawing Artwork::crownedWave()
{
    Drawing d;
    d.fills.push_back (polygon ({ { 42, 100 }, { 32, 42 }, { 68, 74 }, { 100, 28 }, { 132, 74 }, { 168, 42 }, { 158, 100 } }));
    d.fills.push_back (box (38, 96, 124, 24, 4));
    for (auto [x, y, r] : { std::tuple { 32.0f, 38.0f, 8.0f }, { 100.0f, 24.0f, 9.0f }, { 168.0f, 38.0f, 8.0f },
                            { 68.0f, 70.0f, 5.0f }, { 132.0f, 70.0f, 5.0f } })
        d.fills.push_back (circle (x, y, r));

    // gioielli e filetti sulla fascia
    d.cuts.push_back (stroke (line ({ { 42, 101 }, { 158, 101 } }), 1.5f));
    d.cuts.push_back (stroke (line ({ { 42, 115 }, { 158, 115 } }), 1.5f));
    d.cuts.push_back (polygon ({ { 100, 100 }, { 108, 108 }, { 100, 116 }, { 92, 108 } }));
    d.cuts.push_back (circle (66, 108, 4.5f));
    d.cuts.push_back (circle (134, 108, 4.5f));
    d.cuts.push_back (stroke (line ({ { 100, 44 }, { 100, 88 } }), 1.6f));

    // l'onda: grande all'inizio, poi tenuta allo stesso livello
    d.fills.push_back (stroke (curve ([] (float t)
    {
        const float x = 28.0f + 144.0f * t;
        const float amplitude = 10.0f + 16.0f * std::exp (-6.0f * t);
        return Point<float> (x, 160.0f + amplitude * std::sin (twoPi * 4.5f * t));
    }, 160), 4.5f));
    for (const float y : { 146.0f, 174.0f })   // i limiti
        d.fills.push_back (stroke (line ({ { 90, y }, { 172, y } }), 1.6f));
    return d;
}

Artwork::Drawing Artwork::screamingTube()
{
    Drawing d;
    {
        Path glass;
        glass.startNewSubPath (70, 162);
        glass.lineTo (70, 80);
        glass.cubicTo (70, 40, 130, 40, 130, 80);
        glass.lineTo (130, 162);
        glass.closeSubPath();
        d.fills.push_back (glass);
    }
    d.fills.push_back (box (95, 30, 10, 14, 3));     // punta del vetro
    d.fills.push_back (box (60, 158, 80, 26, 5));    // zoccolo
    for (const float x : { 74.0f, 89.0f, 104.0f, 119.0f })
        d.fills.push_back (box (x, 184, 6, 12, 2));

    // dentro il vetro: placca, filamento, getter
    d.cuts.push_back (stroke (box (84, 86, 32, 58, 3), 3.0f));
    d.cuts.push_back (stroke (line ({ { 100, 150 }, { 92, 134 }, { 108, 120 }, { 92, 106 }, { 108, 94 }, { 100, 80 } }), 2.2f));
    d.cuts.push_back (stroke (ellipse (86, 58, 28, 10), 2.0f));
    d.cuts.push_back (stroke (line ({ { 62, 168 }, { 138, 168 } }), 1.5f));

    // l'urlo: lampi ai due lati
    for (const float side : { -1.0f, 1.0f })
    {
        const auto x = [side] (float v) { return side < 0.0f ? v : 200.0f - v; };
        d.fills.push_back (stroke (line ({ { x (58), 84 }, { x (42), 78 }, { x (48), 70 }, { x (24), 60 } }), 4.5f));
        d.fills.push_back (stroke (line ({ { x (56), 112 }, { x (36), 112 }, { x (42), 104 }, { x (14), 104 } }), 4.5f));
        d.fills.push_back (stroke (line ({ { x (58), 140 }, { x (42), 146 }, { x (48), 152 }, { x (24), 164 } }), 4.5f));
    }
    return d;
}

Artwork::Drawing Artwork::sawBlade()
{
    Drawing d;
    const Point<float> c (96, 100);
    {
        Path blade;
        const int teeth = 24;
        const float step = twoPi / (float) teeth;
        for (int i = 0; i < teeth; ++i)
        {
            const float a = step * (float) i;
            const auto at = [c] (float r, float angle) { return Point<float> (c.x + r * std::cos (angle), c.y + r * std::sin (angle)); };
            if (i == 0) blade.startNewSubPath (at (64, a)); else blade.lineTo (at (64, a));
            blade.lineTo (at (80, a + step * 0.7f));
            blade.lineTo (at (70, a + step));
        }
        blade.closeSubPath();
        d.fills.push_back (blade);
    }

    d.cuts.push_back (circle (c.x, c.y, 10));
    d.cuts.push_back (stroke (circle (c.x, c.y, 22), 2.0f));
    for (int i = 0; i < 4; ++i)   // fessure di dilatazione
    {
        const float a = twoPi * (float) i / 4.0f + 0.3f;
        Path slot;
        slot.addCentredArc (c.x, c.y, 46, 46, 0.0f, a, a + 0.55f, true);
        d.cuts.push_back (stroke (slot, 3.5f));
        const float b = a + pi / 4.0f;
        d.cuts.push_back (circle (c.x + 34.0f * std::sin (b), c.y - 34.0f * std::cos (b), 3.0f));
    }

    // scintille in basso a destra
    for (auto [x0, y0, x1, y1] : { std::tuple { 166.0f, 150.0f, 194.0f, 164.0f }, { 160.0f, 160.0f, 180.0f, 186.0f },
                                   { 172.0f, 138.0f, 198.0f, 140.0f } })
        d.fills.push_back (stroke (line ({ { x0, y0 }, { x1, y1 } }), 3.0f));
    for (auto [x, y] : { std::pair { 190.0f, 176.0f }, { 196.0f, 154.0f }, { 172.0f, 196.0f } })
        d.fills.push_back (circle (x, y, 2.5f));
    return d;
}

Artwork::Drawing Artwork::twinSheep()
{
    Drawing d;
    // la stessa pecora due volte, identica: dietro (in alto a sinistra) e davanti
    const std::tuple<float, float, float> fleece[] = { { 0, 0, 20 }, { 22, -6, 21 }, { 44, 0, 19 }, { 10, 16, 17 },
                                                       { 34, 16, 17 }, { -8, 10, 13 }, { 54, 12, 13 }, { 22, -20, 13 } };
    const auto headAt = [] (float ox, float oy, float grow)
    {
        Path head;
        head.addEllipse (ox + 54 - grow, oy - 26 - grow, 22 + 2 * grow, 32 + 2 * grow);
        head.applyTransform (AffineTransform::rotation (-0.35f, ox + 65, oy - 10));
        return head;
    };
    const auto sheep = [&] (std::vector<Path>& body, std::vector<Path>& details, float ox, float oy)
    {
        for (const float x : { 2.0f, 14.0f, 32.0f, 44.0f })   // zampe
            body.push_back (box (ox + x, oy + 26, 7, 28, 3));
        for (auto [x, y, r] : fleece)
            body.push_back (circle (ox + x, oy + y, r));
        body.push_back (headAt (ox, oy, 0.0f));
        body.push_back (ellipse (ox + 70, oy - 22, 14, 7));   // orecchio

        for (auto [x, y, r] : fleece)                          // riccioli
            details.push_back (stroke (circle (ox + x, oy + y, r * 0.55f), 1.4f));
        details.push_back (circle (ox + 68, oy - 12, 2.6f));  // occhio
    };

    sheep (d.fills, d.cuts, 22, 64);

    // la pecora davanti si stacca da quella dietro con un bordo in negativo
    const float ox = 78, oy = 108;
    for (auto [x, y, r] : fleece)
        d.cuts.push_back (circle (ox + x, oy + y, r + 4.0f));
    d.cuts.push_back (headAt (ox, oy, 4.0f));
    for (const float x : { 2.0f, 14.0f, 32.0f, 44.0f })
        d.cuts.push_back (box (ox + x - 4, oy + 26, 15, 32, 5));

    sheep (d.overs, d.overCuts, ox, oy);
    return d;
}

Artwork::Drawing Artwork::threeVoices()
{
    Drawing d;
    d.fills.push_back (stroke (circle (100, 100, 82), 5.0f));
    const float widths[] = { 7.0f, 4.5f, 2.5f };
    for (int v = 0; v < 3; ++v)
    {
        const float phase = 2.1f * (float) v;
        d.fills.push_back (stroke (curve ([phase] (float t)
        {
            return Point<float> (34.0f + 132.0f * t, 100.0f + 28.0f * std::sin (twoPi * 2.0f * t + phase));
        }, 120), widths[v]));
    }
    for (auto [x, y] : { std::pair { 100.0f, 8.0f }, { 100.0f, 192.0f } })
        d.fills.push_back (circle (x, y, 6));
    return d;
}

Artwork::Drawing Artwork::jellyfish()
{
    Drawing d;
    {
        Path dome;
        dome.startNewSubPath (40, 98);
        dome.cubicTo (40, 28, 160, 28, 160, 98);
        const int scallops = 5;
        for (int i = 0; i < scallops; ++i)
        {
            const float x0 = 160.0f - 24.0f * (float) i, x1 = x0 - 24.0f;
            dome.quadraticTo ((x0 + x1) * 0.5f, 112.0f, x1, 98.0f);
        }
        dome.closeSubPath();
        d.fills.push_back (dome);
    }
    for (int i = 0; i < 6; ++i)
    {
        const float x = 52.0f + 19.2f * (float) i;
        d.fills.push_back (limb ({ { x, 100 }, { x - 8, 124 }, { x + 8, 146 }, { x - 6, 168 }, { x + 4, 192 } }, 3.5f));
    }
    d.fills.push_back (limb ({ { 92, 100 }, { 84, 130 }, { 100, 150 }, { 88, 176 } }, 8.0f));
    d.fills.push_back (limb ({ { 108, 100 }, { 116, 128 }, { 102, 152 }, { 114, 174 } }, 8.0f));

    {
        Path inner;
        inner.startNewSubPath (58, 92);
        inner.cubicTo (58, 48, 142, 48, 142, 92);
        d.cuts.push_back (stroke (inner, 2.2f));
    }
    for (auto [x, y, r] : { std::tuple { 80.0f, 70.0f, 5.0f }, { 102.0f, 60.0f, 4.0f }, { 122.0f, 72.0f, 5.0f }, { 98.0f, 82.0f, 3.0f } })
        d.cuts.push_back (circle (x, y, r));

    // pulsazioni sopra la cupola
    for (auto [spread, top, w] : { std::tuple { 66.0f, 6.0f, 3.0f }, { 84.0f, -12.0f, 2.0f } })
    {
        Path pulse;
        pulse.startNewSubPath (100 - spread, 70);
        pulse.quadraticTo (100, top, 100 + spread, 70);
        d.fills.push_back (stroke (pulse, w));
    }
    return d;
}

Artwork::Drawing Artwork::ringedPlanet()
{
    Drawing d;
    const Point<float> c (92, 106);
    const float rx = 84, ry = 20, tilt = -0.32f;
    const auto ringPoint = [=] (float t)
    {
        const Point<float> p (rx * std::cos (t), ry * std::sin (t));
        return c + Point<float> (p.x * std::cos (tilt) - p.y * std::sin (tilt), p.x * std::sin (tilt) + p.y * std::cos (tilt));
    };
    const auto ringHalf = [&] (float from)
    {
        return curve ([&] (float t) { return ringPoint (from + pi * t); }, 60);
    };

    d.fills.push_back (circle (c.x, c.y, 46));
    d.fills.push_back (stroke (ringHalf (pi), 6.0f));   // metà dietro

    // fasce del pianeta e spazio attorno alla metà davanti dell'anello
    for (const float dy : { -26.0f, -8.0f, 24.0f })
    {
        Path band;
        const float half = std::sqrt (46.0f * 46.0f - dy * dy) - 4.0f;
        band.startNewSubPath (c.x - half, c.y + dy);
        band.quadraticTo (c.x, c.y + dy + 6.0f, c.x + half, c.y + dy);
        d.cuts.push_back (stroke (band, 2.4f));
    }
    d.cuts.push_back (stroke (ringHalf (0.0f), 14.0f));
    d.overs.push_back (stroke (ringHalf (0.0f), 6.0f));

    // echi: copie del pianeta sempre più piccole
    for (auto [x, y, r] : { std::tuple { 158.0f, 44.0f, 13.0f }, { 180.0f, 24.0f, 8.0f }, { 194.0f, 12.0f, 4.5f } })
        d.fills.push_back (circle (x, y, r));
    for (auto [x, y, r] : { std::tuple { 26.0f, 28.0f, 9.0f }, { 50.0f, 176.0f, 7.0f }, { 170.0f, 178.0f, 6.0f } })
        d.fills.push_back (sparkle (x, y, r));
    return d;
}

Artwork::Drawing Artwork::rocket()
{
    Drawing d;
    const auto turn = AffineTransform::rotation (pi / 4.0f, 100, 100);
    const auto add = [&turn] (std::vector<Path>& parts, Path p) { p.applyTransform (turn); parts.push_back (p); };

    {
        Path body;
        body.startNewSubPath (86, 140);
        body.lineTo (86, 82);
        body.cubicTo (86, 58, 94, 40, 100, 28);
        body.cubicTo (106, 40, 114, 58, 114, 82);
        body.lineTo (114, 140);
        body.closeSubPath();
        add (d.fills, body);
    }
    add (d.fills, polygon ({ { 86, 108 }, { 66, 138 }, { 66, 152 }, { 86, 140 } }));
    add (d.fills, polygon ({ { 114, 108 }, { 134, 138 }, { 134, 152 }, { 114, 140 } }));
    add (d.fills, box (90, 140, 20, 8, 2));
    add (d.fills, polygon ({ { 88, 152 }, { 94, 168 }, { 100, 194 }, { 106, 168 }, { 112, 152 } }));
    for (auto [y, r] : { std::pair { 206.0f, 4.5f }, { 220.0f, 3.5f }, { 232.0f, 2.5f } })
        add (d.fills, circle (100, y, r));

    add (d.cuts, circle (100, 80, 10));
    add (d.cuts, stroke (line ({ { 86, 120 }, { 114, 120 } }), 2.0f));
    add (d.cuts, polygon ({ { 95, 154 }, { 100, 178 }, { 105, 154 } }));
    add (d.overs, circle (100, 80, 5.5f));

    for (auto [x, y, r] : { std::tuple { 40.0f, 44.0f, 9.0f }, { 160.0f, 160.0f, 7.0f }, { 22.0f, 110.0f, 5.0f } })
        d.fills.push_back (sparkle (x, y, r));
    return d;
}

Artwork::Drawing Artwork::octopus()
{
    Drawing d;
    d.fills.push_back (ellipse (58, 18, 84, 92));
    for (int i = 0; i < 8; ++i)
    {
        const float x0 = 66.0f + 9.7f * (float) i;
        const float dx = ((float) i - 3.5f) * 15.0f;
        const float curl = (i % 2 == 0 ? 1.0f : -1.0f) * 10.0f;
        d.fills.push_back (limb ({ { x0, 96 }, { x0 + dx * 0.45f, 128 }, { x0 + dx * 0.85f, 152 },
                                   { x0 + dx * 1.05f + curl, 172 }, { x0 + dx * 0.9f + curl * 1.6f, 186 },
                                   { x0 + dx * 0.75f + curl * 1.2f, 180 } }, 7.0f));
    }
    for (const float x : { 84.0f, 116.0f })
    {
        d.cuts.push_back (circle (x, 78, 8));
        d.overs.push_back (circle (x + 1.5f, 80, 3.5f));
    }
    for (auto [x, y, r] : { std::tuple { 82.0f, 40.0f, 4.0f }, { 100.0f, 32.0f, 3.0f }, { 118.0f, 42.0f, 4.5f }, { 98.0f, 52.0f, 2.5f } })
        d.cuts.push_back (circle (x, y, r));
    {
        Path smile;
        smile.startNewSubPath (92, 96);
        smile.quadraticTo (100, 102, 108, 96);
        d.cuts.push_back (stroke (smile, 2.0f));
    }
    return d;
}

Artwork::Drawing Artwork::snail()
{
    Drawing d;
    const Point<float> c (114, 92);
    d.fills.push_back (circle (c.x, c.y, 54));
    d.fills.push_back (box (20, 136, 160, 22, 11));                                // piede
    d.fills.push_back (polygon ({ { 170, 138 }, { 198, 156 }, { 170, 158 } }));      // coda
    {
        Path head;
        head.addEllipse (16, 100, 36, 50);
        head.applyTransform (AffineTransform::rotation (-0.25f, 34, 125));
        d.fills.push_back (head);
    }
    d.fills.push_back (limb ({ { 28, 108 }, { 22, 92 }, { 18, 76 } }, 4.0f));
    d.fills.push_back (limb ({ { 42, 106 }, { 44, 90 }, { 46, 72 } }, 4.0f));
    d.fills.push_back (circle (18, 74, 5.5f));
    d.fills.push_back (circle (46, 70, 5.5f));

    // spirale del guscio, bordo tra guscio e piede
    d.cuts.push_back (stroke (curve ([c] (float t)
    {
        const float a = t * twoPi * 2.6f;
        const float r = 4.0f + 44.0f * t;
        return Point<float> (c.x + r * std::cos (a), c.y + r * std::sin (a));
    }, 200), 4.0f));
    {
        Path rim;
        rim.addCentredArc (c.x, c.y, 54, 54, 0.0f, pi * 0.62f, pi * 1.38f, true);
        d.cuts.push_back (stroke (rim, 3.0f));
    }
    d.cuts.push_back (stroke (line ({ { 44, 150 }, { 170, 150 } }), 1.5f));
    d.cuts.push_back (circle (26, 118, 2.4f));
    return d;
}

Artwork::Drawing Artwork::castleGate()
{
    Drawing d;
    for (const float x : { 18.0f, 136.0f })
    {
        d.fills.push_back (box (x, 56, 46, 136));
        for (int m = 0; m < 3; ++m)
            d.fills.push_back (box (x + 17.0f * (float) m, 42, 12, 16));
        Path window;
        window.addRoundedRectangle (x + 17, 92, 12, 22, 6, 6, true, true, false, false);
        d.cuts.push_back (window);
    }
    d.fills.push_back (box (64, 78, 72, 114));
    for (int m = 0; m < 4; ++m)
        d.fills.push_back (box (66.0f + 19.0f * (float) m, 66, 11, 14));

    // bandiera
    d.fills.push_back (stroke (line ({ { 41, 42 }, { 41, 14 } }), 2.5f));
    d.fills.push_back (polygon ({ { 42, 14 }, { 64, 21 }, { 42, 28 } }));

    // arco della porta e saracinesca alzata a metà, con le punte
    const float cx = 100, top = 132, r = 24, bottom = 192;
    {
        Path arch;
        arch.startNewSubPath (cx - r, bottom);
        arch.lineTo (cx - r, top);
        arch.addCentredArc (cx, top, r, r, 0.0f, -pi * 0.5f, pi * 0.5f);
        arch.lineTo (cx + r, bottom);
        arch.closeSubPath();
        d.cuts.push_back (arch);
    }
    const float gateBottom = 172;
    for (float x = cx - r + 6.0f; x < cx + r - 2.0f; x += 9.0f)
    {
        const float y0 = top - std::sqrt (jmax (0.0f, r * r - (x - cx) * (x - cx))) + 2.0f;
        d.overs.push_back (box (x - 1.5f, y0, 3, gateBottom - y0));
        d.overs.push_back (polygon ({ { x - 3, gateBottom }, { x + 3, gateBottom }, { x, gateBottom + 7 } }));
    }
    for (float y = top; y < gateBottom; y += 12.0f)
        d.overs.push_back (box (cx - r, y, 2 * r, 3));
    d.cuts.push_back (stroke (line ({ { 18, 192 }, { 182, 192 } }), 1.0f));
    return d;
}

Artwork::Drawing Artwork::mountainSky()
{
    Drawing d;
    d.fills.push_back (polygon ({ { 0, 192 }, { 42, 112 }, { 64, 134 }, { 102, 62 }, { 140, 122 }, { 158, 102 }, { 200, 192 } }));
    d.cuts.push_back (polygon ({ { 88, 88 }, { 102, 62 }, { 116, 88 }, { 109, 83 }, { 102, 92 }, { 95, 83 } }));
    d.cuts.push_back (polygon ({ { 34, 128 }, { 42, 112 }, { 50, 128 }, { 46, 124 }, { 42, 130 }, { 38, 124 } }));
    d.cuts.push_back (polygon ({ { 151, 115 }, { 158, 102 }, { 166, 116 }, { 162, 113 }, { 158, 118 }, { 154, 113 } }));

    d.fills.push_back (circle (150, 40, 24));   // luna: il cerchio, poi un taglio per la falce
    d.cuts.push_back (circle (162, 32, 21));

    for (auto [x, y, r] : { std::tuple { 30.0f, 32.0f, 9.0f }, { 70.0f, 20.0f, 5.0f }, { 104.0f, 30.0f, 6.0f },
                            { 186.0f, 82.0f, 5.0f }, { 58.0f, 64.0f, 4.0f }, { 14.0f, 80.0f, 4.0f } })
        d.fills.push_back (sparkle (x, y, r));
    return d;
}

Artwork::Drawing Artwork::diamondEchoes()
{
    Drawing d;
    const auto gem = [] (float cx)
    {
        return polygon ({ { cx - 30, 52 }, { cx + 30, 52 }, { cx + 52, 82 }, { cx, 170 }, { cx - 52, 82 } });
    };
    d.fills.push_back (stroke (gem (66), 2.0f));   // le copie, dietro, sempre più sottili
    d.fills.push_back (stroke (gem (92), 3.5f));
    d.fills.push_back (gem (120));

    const float cx = 120;
    d.cuts.push_back (stroke (line ({ { cx - 52, 82 }, { cx + 52, 82 } }), 2.0f));
    d.cuts.push_back (stroke (line ({ { cx - 30, 52 }, { cx - 18, 82 }, { cx, 52 }, { cx + 18, 82 }, { cx + 30, 52 } }), 2.0f));
    d.cuts.push_back (stroke (line ({ { cx - 18, 82 }, { cx, 170 }, { cx + 18, 82 } }), 2.0f));
    d.cuts.push_back (stroke (line ({ { cx - 52, 82 }, { cx - 8, 128 } }), 1.4f));
    d.cuts.push_back (stroke (line ({ { cx + 52, 82 }, { cx + 8, 128 } }), 1.4f));

    for (auto [x, y, r] : { std::tuple { 176.0f, 40.0f, 10.0f }, { 168.0f, 150.0f, 6.0f }, { 150.0f, 28.0f, 5.0f } })
        d.fills.push_back (sparkle (x, y, r));
    return d;
}

Artwork::Drawing Artwork::pixelBounce()
{
    Drawing d;
    // campioni (asta e testa quadrata) di un'onda e delle sue ripetizioni, sempre più basse
    const float axis = 100.0f;
    const float amplitudes[] = { 74.0f, 50.0f, 32.0f, 19.0f };
    const int samples = 9;
    const float spacing = 4.0f;   // 9 campioni = 32 unità, poi 16 di silenzio
    for (int burst = 0; burst < 4; ++burst)
    {
        const float x0 = 14.0f + 48.0f * (float) burst;
        for (int i = 0; i < samples; ++i)
        {
            const float t = ((float) i + 0.5f) / (float) samples;
            const float v = amplitudes[burst] * std::sin (pi * t) * std::sin (twoPi * 2.0f * t);
            const float x = x0 + spacing * (float) i;
            const float y = axis - v;
            d.fills.push_back (box (x - 1.0f, jmin (axis, y), 2.0f, std::abs (v)));
            d.fills.push_back (box (x - 3.0f, y - 3.0f, 6.0f, 6.0f));
        }
    }
    d.fills.push_back (box (6, axis - 1.0f, 188, 2));
    return d;
}

Artwork::Drawing Artwork::fuzzyEarmuffs()
{
    Drawing d;

    // archetto: un arco spesso dall'imbottitura sinistra alla destra, con la cucitura in negativo
    {
        Path band;
        band.addCentredArc (100, 116, 66, 74, 0.0f, -pi * 0.47f, pi * 0.47f, true);
        d.fills.push_back (stroke (band, 13.0f));
        Path seam;
        seam.addCentredArc (100, 116, 66, 74, 0.0f, -pi * 0.42f, pi * 0.42f, true);
        d.cuts.push_back (stroke (seam, 1.6f));
    }

    // due imbottiture di pelo: cerchi col bordo a ciuffi, davanti all'archetto
    for (const float cx : { 40.0f, 160.0f })
    {
        const float cy = 128.0f, r = 36.0f;
        Path pad = curve ([cx, cy, r] (float t)
        {
            const float a = t * twoPi;
            // lobi arrotondati (|sin|^0,6: gobbe larghe, rientri stretti), come il bordo di una nuvola
            const float rr = r - 3.0f + 6.0f * std::pow (std::abs (std::sin (a * 6.5f)), 0.6f);
            return Point<float> (cx + rr * std::cos (a), cy + rr * std::sin (a));
        }, 240);
        pad.closeSubPath();
        d.overs.push_back (pad);

        // ciuffi del pelo in negativo, piccoli archi che girano attorno al centro
        for (int i = 0; i < 9; ++i)
        {
            const float a = twoPi * (float) i / 9.0f + (cx < 100 ? 0.2f : 0.5f);
            const float rr = (i % 3 == 0) ? 12.0f : 23.0f;
            const float x = cx + rr * std::cos (a), y = cy + rr * std::sin (a);
            Path tuft;
            tuft.addCentredArc (x, y, 6.0f, 6.0f, a, -pi * 0.35f, pi * 0.35f, true);
            d.overCuts.push_back (stroke (tuft, 1.8f));
        }
        d.overCuts.push_back (circle (cx, cy, 3.0f));
    }

    // tre righe di "suono attutito" sopra l'archetto
    for (int i = 0; i < 3; ++i)
    {
        const float y = 22.0f + 8.0f * (float) i;
        d.fills.push_back (stroke (curve ([y] (float t)
        {
            return Point<float> (72.0f + 56.0f * t, y + 2.5f * std::sin (t * twoPi * 2.0f));
        }, 60), 2.4f));
    }
    return d;
}


Artwork::Drawing Artwork::tapeLoop()
{
    Drawing d;

    // tre rulli ai vertici di un triangolo, il nastro che li avvolge (un anello sottile: il contorno
    // del triangolo allargato del raggio dei rulli) e una freccia che sale nel mezzo
    const Point<float> rollers[] { { 44.0f, 150.0f }, { 156.0f, 150.0f }, { 100.0f, 54.0f } };
    const float r = 22.0f;
    Path tri;
    tri.startNewSubPath (rollers[0]);
    tri.lineTo (rollers[1]);
    tri.lineTo (rollers[2]);
    tri.closeSubPath();

    // banda e triangolo riempiti a parte: uniti in un solo Path lasciavano una riga sui lati
    d.fills.push_back (stroke (tri, 2.0f * (r + 7.0f)));
    d.fills.push_back (tri);
    d.cuts.push_back (stroke (tri, 2.0f * (r + 2.0f)));
    d.cuts.push_back (tri);

    for (auto c : rollers)
    {
        d.overs.push_back (circle (c.x, c.y, r));
        d.overCuts.push_back (stroke (circle (c.x, c.y, r - 5.0f), 1.6f));
        d.overCuts.push_back (circle (c.x, c.y, 5.0f));
        for (int i = 0; i < 3; ++i)
        {
            const float a = twoPi * (float) i / 3.0f + 0.3f;
            d.overCuts.push_back (stroke (line ({ { c.x + 8.0f * std::cos (a), c.y + 8.0f * std::sin (a) },
                                                  { c.x + 14.0f * std::cos (a), c.y + 14.0f * std::sin (a) } }), 3.0f));
        }
    }

    // freccia
    d.overs.push_back (stroke (line ({ { 100.0f, 138.0f }, { 100.0f, 104.0f } }), 9.0f));
    d.overs.push_back (polygon ({ { 100.0f, 84.0f }, { 116.0f, 108.0f }, { 84.0f, 108.0f } }));
    return d;
}

Artwork::Drawing Artwork::cryingMoon()
{
    Drawing d;
    const float cx = 86.0f, cy = 104.0f, r = 62.0f;

    // luna piena
    d.fills.push_back (circle (cx, cy, r));

    // crateri (cerchi vuoti) sul bordo
    d.cuts.push_back (stroke (circle (cx - 38.0f, cy - 28.0f, 9.0f), 2.0f));
    d.cuts.push_back (stroke (circle (cx - 44.0f, cy + 18.0f, 6.0f), 1.8f));
    d.cuts.push_back (stroke (circle (cx + 30.0f, cy + 40.0f, 7.0f), 1.8f));
    d.cuts.push_back (circle (cx + 8.0f, cy - 48.0f, 3.5f));

    // occhi chiusi (archi all'ingiù)
    for (const float ex : { cx - 18.0f, cx + 20.0f })
    {
        Path eye;
        eye.addCentredArc (ex, cy - 14.0f, 10.0f, 7.0f, 0.0f, pi * 0.6f, pi * 1.4f, true);
        d.cuts.push_back (stroke (eye, 3.4f));
    }

    // bocca che urla "aaah": ovale aperto
    d.cuts.push_back (ellipse (cx - 11.0f, cy + 4.0f, 24.0f, 30.0f));

    // lacrime: gocce sotto gli occhi (punta in alto)
    for (const float tx : { cx - 26.0f, cx + 30.0f })
    {
        Path tear;
        const float ty = cy + 2.0f;
        tear.startNewSubPath (tx, ty - 10.0f);
        tear.quadraticTo (tx + 7.0f, ty + 2.0f, tx, ty + 6.0f);
        tear.quadraticTo (tx - 7.0f, ty + 2.0f, tx, ty - 10.0f);
        tear.closeSubPath();
        d.cuts.push_back (tear);
    }

    // onde del suono che escono a destra, sempre più larghe
    for (int i = 0; i < 3; ++i)
    {
        const float rr = 74.0f + 14.0f * (float) i;
        Path arc;
        arc.addCentredArc (cx, cy + 14.0f, rr, rr, 0.0f, pi * 0.34f, pi * 0.66f, true);
        d.fills.push_back (stroke (arc, 5.0f - (float) i));
    }
    return d;
}

Artwork::Drawing Artwork::spiralGalaxy()
{
    Drawing d;
    const float cx = 100.0f, cy = 100.0f;

    // due bracci: spirali logaritmiche, larghe al centro e sottili in fondo, sfasate di mezzo giro
    for (int arm = 0; arm < 2; ++arm)
    {
        const float a0 = pi * (float) arm;
        for (int seg = 0; seg < 6; ++seg)
        {
            const float t0 = (float) seg / 6.0f, t1 = (float) (seg + 1) / 6.0f;
            Path p = curve ([=] (float u)
            {
                const float t = t0 + (t1 - t0) * u;
                const float a = a0 + t * 3.3f * pi;
                const float r = 10.0f * std::exp (t * 2.15f);
                return Point<float> (cx + r * std::cos (a), cy + r * std::sin (a) * 0.82f);
            }, 30);
            d.fills.push_back (stroke (p, 13.0f - 1.7f * (float) seg));
        }
    }
    // nucleo con un anello in negativo
    d.overs.push_back (circle (cx, cy, 16.0f));
    d.overCuts.push_back (stroke (circle (cx, cy, 9.0f), 2.0f));

    // stelle intorno
    const Point<float> stars[] { { 26, 30 }, { 170, 40 }, { 178, 150 }, { 30, 168 }, { 104, 22 }, { 150, 182 } };
    const float sizes[] { 7, 5, 8, 6, 4, 5 };
    for (size_t i = 0; i < 6; ++i)
        d.fills.push_back (sparkle (stars[i].x, stars[i].y, sizes[i]));
    return d;
}

Artwork::Drawing Artwork::singingBird()
{
    Drawing d;

    // corpo: goccia inclinata; testa; coda a ventaglio
    {
        Path body;
        body.startNewSubPath (40.0f, 150.0f);
        body.cubicTo (60.0f, 100.0f, 110.0f, 78.0f, 128.0f, 92.0f);
        body.cubicTo (142.0f, 104.0f, 132.0f, 138.0f, 100.0f, 152.0f);
        body.cubicTo (78.0f, 162.0f, 56.0f, 160.0f, 40.0f, 150.0f);
        body.closeSubPath();
        d.fills.push_back (body);
        d.fills.push_back (circle (128.0f, 80.0f, 19.0f));
        for (int i = 0; i < 3; ++i)
        {
            const float a = 2.55f + 0.22f * (float) i;
            Path feather = stroke (line ({ { 48.0f, 148.0f }, { 48.0f + 46.0f * std::cos (a), 148.0f + 46.0f * std::sin (a) } }), 9.0f);
            d.fills.push_back (feather);
        }
        // zampe
        d.fills.push_back (stroke (line ({ { 88.0f, 154.0f }, { 84.0f, 176.0f }, { 76.0f, 180.0f } }), 3.0f));
        d.fills.push_back (stroke (line ({ { 102.0f, 150.0f }, { 100.0f, 176.0f }, { 92.0f, 180.0f } }), 3.0f));
    }

    // becco aperto (due triangoli) e occhio
    d.fills.push_back (polygon ({ { 140.0f, 70.0f }, { 168.0f, 62.0f }, { 144.0f, 80.0f } }));
    d.fills.push_back (polygon ({ { 142.0f, 84.0f }, { 166.0f, 94.0f }, { 140.0f, 92.0f } }));
    d.cuts.push_back (circle (131.0f, 75.0f, 3.5f));

    // ala in negativo
    {
        Path wing;
        wing.startNewSubPath (70.0f, 128.0f);
        wing.cubicTo (86.0f, 104.0f, 110.0f, 100.0f, 116.0f, 112.0f);
        wing.cubicTo (104.0f, 126.0f, 88.0f, 134.0f, 70.0f, 128.0f);
        d.cuts.push_back (stroke (wing, 2.6f));
    }

    // voce: tre archi che si allargano davanti al becco
    for (int i = 0; i < 3; ++i)
    {
        const float rr = 16.0f + 11.0f * (float) i;
        Path arc;
        arc.addCentredArc (166.0f, 78.0f, rr, rr, 0.0f, pi * 0.25f, pi * 0.75f, true);
        d.fills.push_back (stroke (arc, 3.6f - 0.6f * (float) i));
    }
    return d;
}

Artwork::Drawing Artwork::cheeseWedge()
{
    Drawing d;

    // fetta vista di tre quarti: faccia di sopra (triangolo) e fianco alto
    d.fills.push_back (polygon ({ { 30.0f, 120.0f }, { 170.0f, 78.0f }, { 178.0f, 104.0f }, { 44.0f, 132.0f } }));
    d.fills.push_back (polygon ({ { 44.0f, 132.0f }, { 178.0f, 104.0f }, { 178.0f, 168.0f }, { 44.0f, 186.0f } }));

    // spigolo tra le due facce, buchi sul fianco e sulla faccia di sopra
    d.cuts.push_back (stroke (line ({ { 44.0f, 132.0f }, { 178.0f, 104.0f } }), 2.4f));
    for (auto [x, y, r] : { std::tuple { 72.0f, 156.0f, 11.0f }, { 110.0f, 144.0f, 7.0f }, { 140.0f, 158.0f, 13.0f },
                            { 96.0f, 172.0f, 5.0f }, { 160.0f, 128.0f, 6.0f }, { 120.0f, 104.0f, 4.0f } })
        d.cuts.push_back (circle (x, y, r));

    // il morso: tre archi tolti dalla punta della fetta
    for (auto [x, y] : { std::pair { 40.0f, 140.0f }, { 50.0f, 158.0f }, { 46.0f, 176.0f } })
        d.cuts.push_back (circle (x, y, 10.0f));

    // briciole cadute
    for (auto [x, y, r] : { std::tuple { 24.0f, 196.0f, 3.0f }, { 36.0f, 202.0f, 2.2f }, { 14.0f, 186.0f, 2.0f } })
        d.fills.push_back (circle (x, y, r));
    return d;
}

Artwork::Drawing Artwork::tulipRow()
{
    Drawing d;

    // sette tulipani di altezze diverse, come le bande di un equalizzatore, su una striscia di terra
    constexpr float heights[] = { 70.0f, 100.0f, 84.0f, 120.0f, 92.0f, 108.0f, 76.0f };
    for (int i = 0; i < 7; ++i)
    {
        const float x = 30.0f + 24.0f * (float) i, top = 180.0f - heights[i];
        d.fills.push_back (stroke (line ({ { x, 182.0f }, { x, top + 14.0f } }), 3.0f));
        Path flower;
        flower.startNewSubPath (x - 9.0f, top);
        flower.lineTo (x - 4.5f, top + 7.0f);
        flower.lineTo (x, top - 2.0f);
        flower.lineTo (x + 4.5f, top + 7.0f);
        flower.lineTo (x + 9.0f, top);
        flower.cubicTo (x + 10.0f, top + 12.0f, x + 6.0f, top + 18.0f, x, top + 18.0f);
        flower.cubicTo (x - 6.0f, top + 18.0f, x - 10.0f, top + 12.0f, x - 9.0f, top);
        flower.closeSubPath();
        d.fills.push_back (flower);
        // una foglia, alternata a destra e a sinistra
        const float side = (i % 2 == 0) ? 1.0f : -1.0f, ly = 166.0f - 0.25f * heights[i];
        Path leaf;
        leaf.startNewSubPath (x, ly + 14.0f);
        leaf.quadraticTo (x + side * 12.0f, ly + 6.0f, x + side * 10.0f, ly - 6.0f);
        leaf.quadraticTo (x + side * 2.0f, ly + 2.0f, x, ly + 14.0f);
        d.fills.push_back (leaf);
    }
    d.fills.push_back (polygon ({ { 14.0f, 182.0f }, { 190.0f, 182.0f }, { 186.0f, 192.0f }, { 18.0f, 192.0f } }));
    return d;
}

Artwork::Drawing Artwork::jetContrail()
{
    Drawing d;

    // aereo a reazione che sale verso destra (fusoliera, ali a freccia, coda)
    Path jet;
    jet.startNewSubPath (150.0f, 56.0f);
    jet.lineTo (184.0f, 40.0f);
    jet.lineTo (178.0f, 52.0f);
    jet.lineTo (158.0f, 66.0f);
    jet.closeSubPath();
    d.fills.push_back (jet);
    d.fills.push_back (polygon ({ { 160.0f, 52.0f }, { 150.0f, 30.0f }, { 158.0f, 30.0f }, { 172.0f, 48.0f } }));   // ala sopra
    d.fills.push_back (polygon ({ { 164.0f, 60.0f }, { 176.0f, 78.0f }, { 168.0f, 80.0f }, { 156.0f, 64.0f } }));   // ala sotto
    d.fills.push_back (polygon ({ { 150.0f, 56.0f }, { 140.0f, 46.0f }, { 146.0f, 46.0f }, { 156.0f, 54.0f } }));   // coda
    d.cuts.push_back (stroke (line ({ { 170.0f, 46.0f }, { 178.0f, 43.0f } }), 1.6f));                             // finestrini

    // scia: due nastri che si avvolgono uno sull'altro scendendo verso sinistra (il pettine del flanger)
    for (int strand = 0; strand < 2; ++strand)
    {
        Path trail;
        const float phase = strand == 0 ? 0.0f : MathConstants<float>::pi;
        for (int i = 0; i <= 60; ++i)
        {
            const float t = (float) i / 60.0f;
            const float x = 148.0f - 132.0f * t, y = 60.0f + 120.0f * t;
            const float amp = 4.0f + 14.0f * t;
            const Point<float> p (x + amp * 0.6f * std::sin (t * 14.0f + phase), y + amp * std::cos (t * 14.0f + phase) * 0.5f);
            if (i == 0) trail.startNewSubPath (p); else trail.lineTo (p);
        }
        d.fills.push_back (stroke (trail, 4.5f - 1.5f * (float) strand));
    }
    return d;
}

Artwork::Drawing Artwork::vintageMic()
{
    Drawing d;

    // testa a capsula, con la griglia in negativo e la fascia centrale
    d.fills.push_back (box (70.0f, 18.0f, 60.0f, 104.0f, 30.0f));
    for (float y = 34.0f; y < 112.0f; y += 9.0f)
        if (std::abs (y - 70.0f) > 6.0f)
            d.cuts.push_back (stroke (line ({ { 78.0f, y }, { 122.0f, y } }), 3.0f));
    d.overs.push_back (box (66.0f, 64.0f, 68.0f, 12.0f, 3.0f));
    d.overCuts.push_back (circle (100.0f, 70.0f, 2.6f));

    // forcella che tiene la capsula, asta e base
    {
        Path yoke;
        yoke.addCentredArc (100.0f, 82.0f, 44.0f, 50.0f, 0.0f, pi * 0.5f, pi * 1.5f, true);
        d.fills.push_back (stroke (yoke, 5.0f));
        d.fills.push_back (circle (56.0f, 82.0f, 5.0f));
        d.fills.push_back (circle (144.0f, 82.0f, 5.0f));
    }
    d.fills.push_back (box (96.0f, 130.0f, 8.0f, 36.0f, 2.0f));
    d.fills.push_back (box (66.0f, 164.0f, 68.0f, 12.0f, 6.0f));

    // la voce: archi ai due lati
    for (int i = 0; i < 3; ++i)
    {
        const float rr = 62.0f + 12.0f * (float) i;
        for (const float side : { 0.0f, pi })
        {
            Path arc;
            arc.addCentredArc (100.0f, 70.0f, rr, rr, 0.0f, side + pi * 0.36f, side + pi * 0.64f, true);
            d.fills.push_back (stroke (arc, 3.6f - 0.7f * (float) i));
        }
    }
    return d;
}

Artwork::Drawing Artwork::starWall()
{
    Drawing d;
    // il colore dell'inchiostro del pedale (crema): gli echi sono lo stesso inchiostro sempre più trasparente
    const Colour ink (0xfff4ead8);
    // disegno largo (circa 200 x 120): il riquadro dell'emblema è basso e fino a 1,6 volte più largo che alto

    // muro pieno in basso: tre file di mattoni sfalsati, i giunti sono lo spazio tra un mattone e l'altro
    const float left = 26.0f, right = 174.0f, brickH = 15.0f, gap = 3.6f, brickW = 34.0f, top = 104.0f;
    for (int row = 0; row < 3; ++row)
    {
        const float y = top + (brickH + gap) * (float) row;
        float x = left - (row % 2 == 1 ? brickW * 0.5f : 0.0f);
        while (x < right)
        {
            const float x0 = jmax (left, x), x1 = jmin (right, x + brickW);
            if (x1 - x0 > 4.0f)
            {
                d.fills.push_back (box (x0, y, x1 - x0, brickH, 1.4f));
                d.fillColours.push_back (ink);
            }
            x += brickW + gap;
        }
    }

    // echi del muro che salgono nell'aria: copie della fila di mattoni più alta, sempre più in alto, più
    // larghe e curvate ad arco come un fronte d'onda che si allarga; mattoni più sottili, qualcuno perso,
    // inchiostro che sfuma
    const int echoes = 4;
    for (int e = 1; e <= echoes; ++e)
    {
        const float t = (float) e / (float) echoes;
        const float spread = 1.0f + 0.12f * (float) e;
        const float baseY = top - 21.0f * (float) e;
        const float bulge = 5.5f * (float) e;
        const float h = brickH * (1.0f - 0.4f * t);
        const float w = brickW * (1.0f - 0.2f * t);
        const float pitch = (brickW + gap) * (1.0f + 0.1f * t);
        const float alpha = 0.62f * (1.0f - t) + 0.3f;
        const float half = 74.0f * spread;
        const float offset = (e % 2 == 1 ? 0.5f : 0.0f) * pitch;
        int n = 0;
        for (float u = -74.0f - offset; u < 74.0f; u += pitch, ++n)
        {
            const float xc = 100.0f + (u + 0.5f * w) * spread;
            if (std::abs (xc - 100.0f) > half - 6.0f)
                continue;
            if (e >= 3 && (n * 5 + e) % (e == 4 ? 3 : 4) == 0)   // salendo si perde qualche mattone (sempre gli stessi)
                continue;
            const float q = (xc - 100.0f) / half;
            const float yc = baseY + 0.5f * h - bulge * (1.0f - q * q);
            const float slope = 2.0f * bulge * q / half;
            const float bw = w * spread * 0.9f;
            Path brick = box (-0.5f * bw, -0.5f * h, bw, h, 1.2f);
            brick.applyTransform (AffineTransform::rotation (std::atan (slope)).translated (xc, yc));
            d.fills.push_back (brick);
            d.fillColours.push_back (ink.withAlpha (alpha));
        }
    }

    // stella a cinque punte nel muro pieno, in un tondo scavato nei mattoni
    const float cx = 100.0f, cy = top + 1.5f * (brickH + gap) - 1.6f, outer = 23.0f, inner = 9.4f;
    Path star;
    for (int k = 0; k < 10; ++k)
    {
        const float a = -pi * 0.5f + pi * 0.2f * (float) k;
        const float rr = k % 2 == 0 ? outer : inner;
        if (k == 0) star.startNewSubPath (cx + rr * std::cos (a), cy + rr * std::sin (a));
        else        star.lineTo (cx + rr * std::cos (a), cy + rr * std::sin (a));
    }
    star.closeSubPath();
    Path halo;
    halo.addEllipse (cx - 29.0f, cy - 29.0f, 58.0f, 58.0f);
    d.cuts.push_back (halo);
    d.overs.push_back (star);
    return d;
}

Artwork::Drawing Artwork::harmonyStack()
{
    Drawing d;

    // pentagramma: cinque righe sottili, interrotte dove stanno le note (scavate attorno alle teste)
    for (int i = 0; i < 5; ++i)
        d.fills.push_back (box (22.0f, 62.0f + 18.0f * (float) i, 156.0f, 2.6f, 1.0f));

    // quattro teste impilate a terze, alternate a destra e sinistra del gambo come in un accordo stretto
    const float xs[4] = { 92.0f, 112.0f, 92.0f, 112.0f };
    const float ys[4] = { 134.0f, 116.0f, 98.0f, 80.0f };
    for (int i = 0; i < 4; ++i)
    {
        Path head;
        head.addEllipse (-15.0f, -10.0f, 30.0f, 20.0f);
        head.applyTransform (AffineTransform::rotation (-0.38f).translated (xs[i], ys[i]));
        d.cuts.push_back (stroke (head, 7.0f));
        d.overs.push_back (head);
    }
    d.overs.push_back (box (101.0f, 30.0f, 5.5f, 104.0f, 2.0f));   // gambo comune
    {
        Path flag;
        flag.startNewSubPath (104.0f, 30.0f);
        flag.cubicTo (110.0f, 54.0f, 138.0f, 58.0f, 130.0f, 88.0f);
        d.overs.push_back (stroke (flag, 6.5f));
    }

    // le onde delle voci, a sinistra e a destra
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < 2; ++i)
        {
            const float rr = 30.0f + 13.0f * (float) i;
            const float cx = side == 0 ? 58.0f : 150.0f;
            Path arc;
            if (side == 0)
                arc.addCentredArc (cx, 160.0f, rr, rr, 0.0f, pi * 1.2f, pi * 1.8f, true);
            else
                arc.addCentredArc (cx, 160.0f, rr, rr, 0.0f, pi * 0.2f, pi * 0.8f, true);
            d.fills.push_back (stroke (arc, 3.4f - 0.8f * (float) i));
        }
    return d;
}

Artwork::Drawing Artwork::twinNotes()
{
    Drawing d;

    // una croma: testa ovale inclinata, gambo e coda ricurva; (cx, cy) = centro della testa
    const auto note = [] (float cx, float cy)
    {
        std::vector<Path> parts;
        Path head;
        head.addEllipse (-17.0f, -12.0f, 34.0f, 24.0f);
        head.applyTransform (AffineTransform::rotation (-0.38f).translated (cx, cy));
        parts.push_back (head);
        parts.push_back (box (cx + 11.0f, cy - 92.0f, 6.0f, 90.0f, 2.0f));
        Path flag;
        flag.startNewSubPath (cx + 14.0f, cy - 92.0f);
        flag.cubicTo (cx + 20.0f, cy - 66.0f, cx + 50.0f, cy - 62.0f, cx + 40.0f, cy - 30.0f);
        parts.push_back (stroke (flag, 7.0f));
        return parts;
    };

    // la copia dietro, spostata in alto a sinistra; davanti la voce, con un margine scavato attorno
    for (auto& p : note (74.0f, 136.0f))
        d.fills.push_back (p);
    for (auto& p : note (104.0f, 158.0f))
    {
        d.cuts.push_back (stroke (p, 9.0f));
        d.overs.push_back (p);
    }

    // le onde della voce a destra
    for (int i = 0; i < 2; ++i)
    {
        const float rr = 26.0f + 12.0f * (float) i;
        Path arc;
        arc.addCentredArc (150.0f, 96.0f, rr, rr, 0.0f, pi * 0.2f, pi * 0.8f, true);
        d.fills.push_back (stroke (arc, 3.4f - 0.8f * (float) i));
    }
    return d;
}

Artwork::Drawing Artwork::tunedWave()
{
    Drawing d;

    // diapason: due rebbi, la curva in basso, il gambo
    d.fills.push_back (box (36.0f, 40.0f, 9.0f, 82.0f, 3.0f));
    d.fills.push_back (box (65.0f, 40.0f, 9.0f, 82.0f, 3.0f));
    {
        Path u;
        u.addCentredArc (55.0f, 120.0f, 14.5f, 14.5f, 0.0f, pi * 0.5f, pi * 1.5f, true);
        d.fills.push_back (stroke (u, 9.0f, false));
    }
    d.fills.push_back (box (51.0f, 132.0f, 8.0f, 40.0f, 3.0f));
    d.fills.push_back (circle (55.0f, 174.0f, 6.0f));

    // la voce: un'onda che oscilla attorno alla nota e si raddrizza sulla riga
    d.fills.push_back (stroke (curve ([] (float t)
    {
        const float x = 92.0f + 84.0f * t;
        const float wobble = 18.0f * std::exp (-3.5f * t) * std::sin (twoPi * 3.2f * t + 0.6f);
        return Point<float> (x, 96.0f + wobble);
    }, 140), 4.5f));
    d.fills.push_back (stroke (line ({ { 92.0f, 96.0f }, { 176.0f, 96.0f } }), 1.4f));
    for (const float y : { 60.0f, 132.0f })   // righe del pentagramma sopra e sotto, leggere
        d.fills.push_back (stroke (line ({ { 112.0f, y }, { 176.0f, y } }), 1.2f));
    return d;
}

Artwork::Drawing Artwork::octaveAurora()
{
    Drawing d;

    // tre onde una sopra l'altra: ogni onda ha il doppio dei cicli di quella sotto (un'ottava sopra)
    // ed è più sottile e più chiara, come gli echi dello shimmer che salgono e sfumano
    struct Band { float y, cycles, amplitude, width; };
    for (const auto b : { Band { 160.0f, 1.0f, 20.0f, 9.0f }, Band { 112.0f, 2.0f, 14.0f, 6.0f }, Band { 72.0f, 4.0f, 9.0f, 3.5f } })
    {
        d.fills.push_back (stroke (curve ([b] (float t)
        {
            const float x = 16.0f + 168.0f * t;
            const float fade = std::sin (pi * t);   // le estremità si assottigliano verso l'asse
            return Point<float> (x, b.y - b.amplitude * fade * std::sin (twoPi * b.cycles * t));
        }, 160), b.width));
    }

    // scintille sempre più piccole verso l'alto
    for (auto [x, y, r] : { std::tuple { 100.0f, 34.0f, 13.0f }, { 60.0f, 22.0f, 7.0f }, { 146.0f, 18.0f, 6.0f },
                            { 28.0f, 48.0f, 5.0f }, { 178.0f, 46.0f, 5.0f }, { 122.0f, 6.0f, 3.5f }, { 82.0f, 6.0f, 3.0f } })
        d.fills.push_back (sparkle (x, y, r));
    return d;
}

Artwork::Drawing Artwork::pixelRainbow()
{
    Drawing d;

    // sei fasce dell'arcobaleno in colori pastello, fatte di quadretti lungo l'arco; alcuni quadretti (scelti a
    // mano, sempre gli stessi) sono spostati di lato o mancano, come un'immagine digitale che si rompe
    const Colour pastels[] { Colour (0xfff2a0b4), Colour (0xfff7bf94), Colour (0xfff1dc8c),
                             Colour (0xffa9dcb6), Colour (0xff9ec8ea), Colour (0xffc2aee6) };
    const float cx = 100.0f, cy = 150.0f;
    for (int band = 0; band < 6; ++band)
    {
        const float r = 90.0f - 11.0f * (float) band;
        const float cell = 9.0f - 0.6f * (float) band;
        const int count = (int) std::round (pi * r / (cell + 2.0f));
        for (int k = 0; k <= count; ++k)
        {
            const float a = pi * (float) k / (float) count;   // da destra (0) a sinistra (pi)
            float x = cx + r * std::cos (a), y = cy - r * std::sin (a);
            const int key = band * 31 + k;
            if (key % 13 == 3) continue;                                            // quadretto mancante
            if (key % 9 == 5) { x += (key % 2 == 0 ? 6.0f : -6.0f); y -= 3.0f; }   // spostato di lato
            d.fills.push_back (box (x - cell * 0.5f, y - cell * 0.5f, cell, cell, 1.2f));
            d.fillColours.push_back (pastels[band]);
        }
    }

    // righe spezzate sotto, come una scansione che salta, una per colore
    int c = 0;
    for (auto [x, y, w] : { std::tuple { 18.0f, 164.0f, 52.0f }, { 82.0f, 164.0f, 30.0f }, { 126.0f, 164.0f, 58.0f },
                            { 34.0f, 176.0f, 40.0f }, { 96.0f, 176.0f, 70.0f }, { 60.0f, 188.0f, 82.0f } })
    {
        d.fills.push_back (box (x, y, w, 4.0f, 2.0f));
        d.fillColours.push_back (pastels[(size_t) (c++ % 6)]);
    }
    return d;
}

Artwork::Drawing Artwork::bullhorn()
{
    Drawing d;
    // disegno largo (circa 190 x 130): il riquadro dell'emblema è basso

    // tromba conica verso destra, con il fondo del driver dietro
    d.fills.push_back (box (24.0f, 58.0f, 26.0f, 34.0f, 6.0f));
    d.fills.push_back (polygon ({ { 46.0f, 62.0f }, { 128.0f, 28.0f }, { 128.0f, 122.0f }, { 46.0f, 88.0f } }));
    d.fills.push_back (ellipse (118.0f, 26.0f, 22.0f, 98.0f));
    // bocca della tromba (in negativo) e due fasce sul cono
    d.cuts.push_back (ellipse (123.0f, 34.0f, 12.0f, 82.0f));
    d.cuts.push_back (stroke (line ({ { 74.0f, 52.0f }, { 74.0f, 98.0f } }), 3.0f));
    d.cuts.push_back (stroke (line ({ { 100.0f, 41.0f }, { 100.0f, 109.0f } }), 3.0f));
    d.cuts.push_back (stroke (line ({ { 31.0f, 66.0f }, { 31.0f, 84.0f } }), 2.4f));

    // impugnatura e grilletto sotto il cono
    d.overs.push_back (polygon ({ { 54.0f, 84.0f }, { 72.0f, 86.0f }, { 76.0f, 132.0f }, { 58.0f, 132.0f } }));
    d.overs.push_back (box (55.0f, 126.0f, 24.0f, 9.0f, 4.0f));
    {
        Path trigger;
        trigger.addCentredArc (82.0f, 102.0f, 9.0f, 11.0f, 0.0f, pi * 0.95f, pi * 1.75f, true);
        d.overs.push_back (stroke (trigger, 4.0f));
    }
    for (float y = 96.0f; y < 126.0f; y += 7.0f)
        d.overCuts.push_back (stroke (line ({ { 60.0f, y }, { 70.0f, y + 0.6f } }), 2.0f));

    // la voce: archi a scatti che escono dalla bocca
    for (int i = 0; i < 3; ++i)
    {
        const float r = 20.0f + 15.0f * (float) i;
        const float half = 0.30f - 0.05f * (float) i;            // metà dell'apertura (frazioni di pi)
        for (const float from : { -half, 0.08f * half })
        {
            Path arc;
            arc.addCentredArc (140.0f, 75.0f, r, r, 0.0f, pi * (0.5f + from), pi * (0.5f + from + 0.92f * half), true);
            d.fills.push_back (stroke (arc, 5.0f - 0.8f * (float) i));
        }
    }
    return d;
}

Artwork::Drawing Artwork::robotChoir()
{
    Drawing d;
    // disegno largo (circa 180 x 140): il riquadro dell'emblema è basso

    // testa con le orecchie a bullone e l'antenna che riceve (tre archi)
    d.fills.push_back (box (52.0f, 40.0f, 96.0f, 94.0f, 16.0f));
    d.fills.push_back (box (40.0f, 72.0f, 14.0f, 30.0f, 5.0f));
    d.fills.push_back (box (146.0f, 72.0f, 14.0f, 30.0f, 5.0f));
    d.fills.push_back (box (97.0f, 18.0f, 6.0f, 24.0f, 2.0f));
    d.fills.push_back (circle (100.0f, 16.0f, 6.0f));
    for (int i = 0; i < 2; ++i)
    {
        const float r = 13.0f + 9.0f * (float) i;
        for (const float side : { 0.0f, pi })
        {
            Path arc;
            arc.addCentredArc (100.0f, 16.0f, r, r, 0.0f, side + pi * 0.32f, side + pi * 0.68f, true);
            d.fills.push_back (stroke (arc, 3.4f - 0.8f * (float) i));
        }
    }

    // occhi rotondi in negativo, con la pupilla
    d.cuts.push_back (circle (80.0f, 70.0f, 11.0f));
    d.cuts.push_back (circle (120.0f, 70.0f, 11.0f));
    d.overs.push_back (circle (82.0f, 70.0f, 4.5f));
    d.overs.push_back (circle (122.0f, 70.0f, 4.5f));

    // bocca: lo spettro delle bande, barre di altezze diverse in un riquadro scavato
    d.cuts.push_back (box (66.0f, 92.0f, 68.0f, 32.0f, 5.0f));
    const float heights[] = { 10.0f, 18.0f, 26.0f, 20.0f, 13.0f, 22.0f, 16.0f, 8.0f };
    for (int i = 0; i < 8; ++i)
    {
        const float h = heights[i];
        d.overs.push_back (box (70.0f + 7.8f * (float) i, 108.0f - h * 0.5f, 5.0f, h, 1.5f));
    }
    return d;
}

Artwork::Drawing Artwork::glowingBulb()
{
    Drawing d;

    // lampadina: bulbo di vetro, collo e attacco a vite, filamento a zig-zag scavato
    constexpr float cx = 100.0f, cy = 62.0f, r = 34.0f;
    d.fills.push_back (circle (cx, cy, r));
    d.fills.push_back (polygon ({ { cx - 20.0f, cy + 26.0f }, { cx + 20.0f, cy + 26.0f }, { cx + 13.0f, cy + 46.0f }, { cx - 13.0f, cy + 46.0f } }));
    for (int i = 0; i < 3; ++i)
        d.fills.push_back (box (cx - 14.0f, cy + 48.0f + 7.0f * (float) i, 28.0f, 5.0f, 2.0f));
    d.fills.push_back (polygon ({ { cx - 8.0f, cy + 69.0f }, { cx + 8.0f, cy + 69.0f }, { cx + 3.0f, cy + 75.0f }, { cx - 3.0f, cy + 75.0f } }));
    d.cuts.push_back (stroke (line ({ { cx - 7.0f, cy + 40.0f }, { cx - 7.0f, cy + 6.0f } }), 3.0f));
    d.cuts.push_back (stroke (line ({ { cx + 7.0f, cy + 40.0f }, { cx + 7.0f, cy + 6.0f } }), 3.0f));
    d.cuts.push_back (stroke (line ({ { cx - 16.0f, cy + 4.0f }, { cx - 11.0f, cy - 6.0f }, { cx - 5.0f, cy + 4.0f }, { cx + 0.0f, cy - 6.0f },
                                      { cx + 5.0f, cy + 4.0f }, { cx + 11.0f, cy - 6.0f }, { cx + 16.0f, cy + 4.0f } }), 3.0f));
    d.cuts.push_back (stroke (curve ([=] (float t)
    {
        const float a = pi * (1.15f + 0.45f * t);
        return Point<float> (cx + (r - 8.0f) * std::cos (a), cy + (r - 8.0f) * std::sin (a));
    }, 30), 3.0f));

    // raggi ondulati ai lati, che pulsano
    for (const float side : { -1.0f, 1.0f })
        for (int k = 0; k < 3; ++k)
        {
            const float a = (-0.55f + 0.55f * (float) k) * 0.8f;
            d.fills.push_back (stroke (curve ([=] (float t)
            {
                const float rr = r + 8.0f + 26.0f * t;
                const float w = 3.0f * std::sin (twoPi * 2.0f * t);
                const float ang = a + w / rr;
                return Point<float> (cx + side * rr * std::cos (ang), cy + rr * std::sin (ang));
            }, 40), 3.5f));
        }

    // quattro fotoresistenze in fila: dischi con la pista a serpentina scavata
    for (int i = 0; i < 4; ++i)
    {
        const float x = 34.0f + 44.0f * (float) i, y = 172.0f;
        d.fills.push_back (circle (x, y, 15.0f));
        d.cuts.push_back (stroke (line ({ { x - 8.0f, y - 8.0f }, { x + 8.0f, y - 8.0f }, { x + 8.0f, y - 3.0f }, { x - 8.0f, y - 3.0f },
                                          { x - 8.0f, y + 2.0f }, { x + 8.0f, y + 2.0f }, { x + 8.0f, y + 7.0f }, { x - 8.0f, y + 7.0f } }), 2.2f, false));
    }
    return d;
}

Artwork::Drawing Artwork::frozenNote()
{
    Drawing d;

    // fiocco di neve: sei bracci con due coppie di rami, esagono al centro scavato
    constexpr float cx = 100.0f, cy = 80.0f, arm = 62.0f;
    for (int i = 0; i < 6; ++i)
    {
        const float a = pi / 3.0f * (float) i - pi / 2.0f;
        const Point<float> dir (std::cos (a), std::sin (a));
        const Point<float> c (cx, cy);
        d.fills.push_back (stroke (line ({ c, c + dir * arm }), 6.0f));
        for (const auto [at, len] : { std::pair { 0.42f, 22.0f }, { 0.72f, 14.0f } })
            for (const float side : { -1.0f, 1.0f })
            {
                const float b = a + side * pi / 3.0f;
                const Point<float> from = c + dir * (arm * at);
                d.fills.push_back (stroke (line ({ from, from + Point<float> (std::cos (b), std::sin (b)) * len }), 4.0f));
            }
        d.fills.push_back (circle (cx + dir.x * (arm + 3.0f), cy + dir.y * (arm + 3.0f), 4.5f));
    }
    {
        Path hex;
        for (int i = 0; i < 6; ++i)
        {
            const float a = pi / 3.0f * (float) i;
            const Point<float> p (cx + 17.0f * std::cos (a), cy + 17.0f * std::sin (a));
            if (i == 0) hex.startNewSubPath (p); else hex.lineTo (p);
        }
        hex.closeSubPath();
        d.fills.push_back (hex);
        d.cuts.push_back (circle (cx, cy, 7.0f));
    }

    // sotto, la nota che resta: un'onda lunga e regolare che esce dal riquadro da entrambe le parti
    d.fills.push_back (stroke (curve ([] (float t)
    {
        return Point<float> (14.0f + 172.0f * t, 172.0f + 7.0f * std::sin (twoPi * 5.0f * t));
    }, 200), 4.0f));
    return d;
}

Artwork::Drawing Artwork::dandelionPuff()
{
    Drawing d;

    // soffione: stelo curvo con due foglie dentate, testa di semi a raggiera (gambi sottili con il
    // pappo in cima), alcuni semi staccati che volano a destra
    constexpr float cx = 82.0f, cy = 78.0f;
    d.fills.push_back (stroke (curve ([=] (float t)
    {
        return Point<float> (cx + 14.0f * t * t, cy + 12.0f + 118.0f * t);
    }, 30), 4.0f));
    for (const float side : { -1.0f, 1.0f })
        d.fills.push_back (polygon ({ { cx + 8.0f, cy + 118.0f }, { cx + 8.0f + side * 22.0f, cy + 96.0f },
                                      { cx + 8.0f + side * 18.0f, cy + 104.0f }, { cx + 8.0f + side * 38.0f, cy + 84.0f },
                                      { cx + 8.0f + side * 30.0f, cy + 100.0f }, { cx + 8.0f + side * 44.0f, cy + 96.0f },
                                      { cx + 8.0f + side * 14.0f, cy + 122.0f } }));
    d.fills.push_back (circle (cx, cy, 8.0f));

    // testa: 26 semi, con il buco dove ne mancano (a destra, dove il vento li ha portati via)
    for (int i = 0; i < 26; ++i)
    {
        const float a = twoPi * (float) i / 26.0f;
        if (std::cos (a) > 0.55f && std::sin (a) < 0.2f && std::sin (a) > -0.7f)
            continue;
        const float r0 = 9.0f, r1 = 40.0f;
        const Point<float> tip (cx + r1 * std::cos (a), cy + r1 * std::sin (a));
        d.fills.push_back (stroke (line ({ { cx + r0 * std::cos (a), cy + r0 * std::sin (a) }, tip }), 1.6f));
        // pappo: ventaglio di cinque filamenti
        for (int j = -2; j <= 2; ++j)
        {
            const float b = a + 0.28f * (float) j;
            d.fills.push_back (stroke (line ({ tip, { tip.x + 9.0f * std::cos (b), tip.y + 9.0f * std::sin (b) } }), 1.2f));
        }
    }

    // semi in volo: gambo, pappo, scia ondulata
    const Point<float> seeds[] { { 150.0f, 40.0f }, { 172.0f, 66.0f }, { 158.0f, 98.0f }, { 186.0f, 30.0f } };
    for (size_t s = 0; s < 4; ++s)
    {
        const auto q = seeds[s];
        const float a = -0.9f + 0.25f * (float) s;
        const Point<float> base (q.x - 12.0f * std::cos (a), q.y - 12.0f * std::sin (a));
        d.fills.push_back (stroke (line ({ base, q }), 1.6f));
        d.fills.push_back (circle (base.x, base.y, 2.2f));
        for (int j = -2; j <= 2; ++j)
        {
            const float b = a + 0.3f * (float) j;
            d.fills.push_back (stroke (line ({ q, { q.x + 8.0f * std::cos (b), q.y + 8.0f * std::sin (b) } }), 1.2f));
        }
        d.overs.push_back (stroke (curve ([=] (float t)
        {
            return Point<float> (base.x - 30.0f * t, base.y + 6.0f * std::sin (twoPi * 1.5f * t) + 10.0f * t);
        }, 24), 1.0f));
    }
    return d;
}

Artwork::Drawing Artwork::steeringNote()
{
    Drawing d;

    // volante d'epoca: corona spessa con le prese per le dita, tre razze, mozzo; al centro una croma in
    // negativo; a sinistra le linee del movimento (overdrive "driver")
    constexpr float cx = 104.0f, cy = 80.0f, rOut = 58.0f, rIn = 47.0f;
    Path ring;
    ring.addEllipse (cx - rOut, cy - rOut, 2.0f * rOut, 2.0f * rOut);
    ring.addEllipse (cx - rIn, cy - rIn, 2.0f * rIn, 2.0f * rIn);
    ring.setUsingNonZeroWinding (false);
    d.fills.push_back (ring);

    // prese per le dita sul bordo interno
    for (int i = 0; i < 18; ++i)
    {
        const float a = twoPi * (float) i / 18.0f;
        d.fills.push_back (circle (cx + (rIn + 0.5f) * std::cos (a), cy + (rIn + 0.5f) * std::sin (a), 3.2f));
    }

    // razze: verso sinistra, destra e in basso, più larghe verso la corona
    for (const float a : { MathConstants<float>::pi, 0.0f, MathConstants<float>::halfPi })
    {
        const Point<float> u (std::cos (a), std::sin (a)), n (-u.y, u.x);
        d.fills.push_back (polygon ({ { cx + u.x * 14.0f + n.x * 6.0f,  cy + u.y * 14.0f + n.y * 6.0f },
                                      { cx + u.x * 50.0f + n.x * 11.0f, cy + u.y * 50.0f + n.y * 11.0f },
                                      { cx + u.x * 50.0f - n.x * 11.0f, cy + u.y * 50.0f - n.y * 11.0f },
                                      { cx + u.x * 14.0f - n.x * 6.0f,  cy + u.y * 14.0f - n.y * 6.0f } }));
    }
    d.fills.push_back (circle (cx, cy, 21.0f));

    // croma nel mozzo (in negativo): testa inclinata, gambo, bandiera
    Path head;
    head.addEllipse (-7.0f, -5.0f, 14.0f, 10.0f);
    head.applyTransform (AffineTransform::rotation (-0.45f).translated (cx - 4.0f, cy + 9.0f));
    d.cuts.push_back (head);
    d.cuts.push_back (polygon ({ { cx + 1.5f, cy + 8.0f }, { cx + 1.5f, cy - 15.0f }, { cx + 4.5f, cy - 15.0f }, { cx + 4.5f, cy + 7.0f } }));
    d.cuts.push_back (stroke (curve ([=] (float t)
    {
        return Point<float> (cx + 3.0f + 9.0f * t, cy - 14.0f + 7.0f * t + 4.0f * std::sin (MathConstants<float>::pi * t));
    }, 16), 3.0f));

    // linee del movimento a sinistra, di lunghezze diverse
    const float ys[] { -36.0f, -16.0f, 6.0f, 28.0f };
    const float lens[] { 26.0f, 38.0f, 32.0f, 20.0f };
    for (int i = 0; i < 4; ++i)
    {
        const float y = cy + ys[i], x1 = cx - rOut - 8.0f - 2.0f * (float) (i % 2);
        d.fills.push_back (stroke (line ({ { x1 - lens[i], y }, { x1, y } }), 3.0f));
    }
    return d;
}

Artwork::Drawing Artwork::soundholeRosette()
{
    Drawing d;
    const float cx = 100.0f, cy = 96.0f;

    // battipenna a goccia sotto la buca, a destra (dietro la rosetta)
    {
        Path guard;
        guard.startNewSubPath (cx + 30.0f, cy + 22.0f);
        guard.cubicTo (cx + 62.0f, cy + 2.0f, cx + 84.0f, cy + 30.0f, cx + 74.0f, cy + 56.0f);
        guard.cubicTo (cx + 66.0f, cy + 76.0f, cx + 38.0f, cy + 78.0f, cx + 28.0f, cy + 62.0f);
        guard.closeSubPath();
        d.fills.push_back (guard);
        d.cuts.push_back (circle (cx, cy, 64.0f));   // il legno attorno alla rosetta stacca il battipenna
    }

    // rosetta: due anelli pieni e in mezzo un anello di tessere
    for (const float r : { 47.0f, 59.0f })
    {
        Path ring;
        ring.addEllipse (cx - r, cy - r, 2.0f * r, 2.0f * r);
        d.overs.push_back (stroke (ring, 3.2f));
    }
    for (int i = 0; i < 36; ++i)
    {
        const float a = twoPi * (float) i / 36.0f;
        d.overs.push_back (circle (cx + 53.0f * std::cos (a), cy + 53.0f * std::sin (a), 2.1f));
    }

    // sei corde che passano sopra la buca fino al ponte
    for (int s = 0; s < 6; ++s)
    {
        const float x = cx - 20.0f + 8.0f * (float) s;
        d.overs.push_back (stroke (line ({ { x, cy - 82.0f }, { x, cy + 86.0f } }), 1.2f + 0.25f * (float) (5 - s)));
    }

    // ponte con i piroli
    d.overs.push_back (box (cx - 32.0f, cy + 82.0f, 64.0f, 14.0f, 4.0f));
    for (int s = 0; s < 6; ++s)
        d.overCuts.push_back (circle (cx - 20.0f + 8.0f * (float) s, cy + 89.0f, 2.2f));
    return d;
}
