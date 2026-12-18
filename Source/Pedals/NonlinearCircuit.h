#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <cmath>
#include <vector>

//==============================================================================
/** Circuito a nodi (metodo nodale DK, regola del trapezio: Yeh, Abel, Smith 2010; Holters, Zölzer
    2015) con NP porte non lineari accoppiate: coppie di diodi (una porta), transistor NPN di
    Ebers-Moll (due porte: vbe e vbc) e JFET a canale N con la legge quadratica (due porte: vgs e vds). Accanto a CircuitModel, che resta com'è (una porta sola e
    il suo solutore a intervallo); qui Newton a più dimensioni con la limitazione delle giunzioni
    di SPICE (pnjlim).

    NC elementi reattivi (condensatori e induttanze, nell'ordine in cui si aggiungono), NU ingressi (sorgenti di tensione ideali verso massa: anche l'alimentazione,
    come ingresso costante), NY uscite (tensioni di nodo), NP porte. Il nodo 0 è la massa vera.

    Convenzione delle porte: la porta j va dal nodo a al nodo b, v_j = v(a) - v(b), e la corrente
    i_j scorre dentro il componente da a verso b. Per l'NPN: porta be (base -> emettitore, i = IE)
    e porta bc (base -> collettore, i = -IC); IB = i_be + i_bc.

    Uso: si descrive il circuito, prepare() alloca e calcola le matrici, setOperatingPoint() risolve
    il punto di lavoro in continua (condensatori aperti) e ci mette gli stati, così il primo campione
    parte a regime (niente colpo all'accensione). Dopo prepare() le resistenze si cambiano con
    setResistance() + update(), senza allocare. */
template <int NC, int NU, int NY, int NP>
class NonlinearCircuit
{
public:
    static constexpr double thermalVoltage = 0.02585;

    //==============================================================================
    int addNode()                                       { return ++numNodes; }
    int addResistor (int a, int b, double ohms)         { resistors.push_back ({ a, b, ohms }); return (int) resistors.size() - 1; }
    void addCapacitor (int a, int b, double farads)     { capacitors.push_back ({ a, b, farads, false }); }

    /** Induttanza ideale tra a e b (la resistenza in serie va aggiunta a parte). Stesso compagno del
        condensatore (i = g v - h) con g = T / 2L, ma lo stato si aggiorna con h' = h - 2 g v. In
        continua è un corto (conduttanza gShort). */
    void addInductor (int a, int b, double henries)     { capacitors.push_back ({ a, b, henries, true }); }
    void addInput (int node)                            { inputs.push_back (node); }
    void addOutput (int node)                           { outputs.push_back (node); }

    /** Due diodi uguali antiparalleli tra a e b: i = 2 Is sinh (v / n Vt). */
    void addDiodePair (int a, int b, double saturationCurrent, double emission)
    {
        Device d;
        d.kind = Device::diodePair;
        d.port = addPort (a, b);
        d.is = saturationCurrent;
        d.vt = emission * thermalVoltage;
        d.vcrit = d.vt * std::log (d.vt / (1.41421356 * d.is));
        jassert (numDevices < NP);
        devices[(size_t) numDevices++] = d;
    }

    /** NPN di Ebers-Moll (modello di trasporto, senza Early e resistenze di contatto). */
    void addNpn (int base, int collector, int emitter, double saturationCurrent, double betaF, double betaR)
    {
        Device d;
        d.kind = Device::npn;
        d.port = addPort (base, emitter);
        d.port2 = addPort (base, collector);
        d.is = saturationCurrent;
        d.vt = thermalVoltage;
        d.bf = betaF;
        d.br = betaR;
        d.vcrit = d.vt * std::log (d.vt / (1.41421356 * d.is));
        jassert (numDevices < NP);
        devices[(size_t) numDevices++] = d;
    }

    /** PNP di Ebers-Moll: le stesse equazioni dell'NPN con tensioni e correnti cambiate di segno, cioè
        le porte prese al contrario: porta eb (emettitore -> base, i = IE entrante nell'emettitore) e
        porta cb (collettore -> base, i = IC uscente dal collettore). */
    void addPnp (int base, int collector, int emitter, double saturationCurrent, double betaF, double betaR)
    {
        Device d;
        d.kind = Device::npn;
        d.port = addPort (emitter, base);
        d.port2 = addPort (collector, base);
        d.is = saturationCurrent;
        d.vt = thermalVoltage;
        d.bf = betaF;
        d.br = betaR;
        d.vcrit = d.vt * std::log (d.vt / (1.41421356 * d.is));
        jassert (numDevices < NP);
        devices[(size_t) numDevices++] = d;
    }

    /** JFET a canale N, modello di Shichman-Hodges: in saturazione id = beta (vgs - vp)^2 (1 + lambda vds),
        in zona lineare id = beta (2 (vgs - vp) vds - vds^2) (1 + lambda vds), con beta = Idss / vp^2
        (vp < 0). Simmetrico (con vds < 0 drain e source si scambiano). Diodo di gate verso il source
        (saturationCurrent, emissione 1): conduce se il gate sale sopra il source. */
    void addNjfet (int gate, int drain, int source, double idss, double pinchOff, double lambda,
                   double gateSaturationCurrent = 1.0e-14)
    {
        Device d;
        d.kind = Device::njfet;
        d.port = addPort (gate, source);
        d.port2 = addPort (drain, source);
        d.is = gateSaturationCurrent;
        d.vt = thermalVoltage;
        d.vp = pinchOff;
        d.beta = idss / (pinchOff * pinchOff);
        d.lambda = lambda;
        d.vcrit = d.vt * std::log (d.vt / (1.41421356 * d.is));
        jassert (numDevices < NP);
        devices[(size_t) numDevices++] = d;
    }

    /** JFET a canale N sempre in saturazione, con una porta sola: tensione gate -> source, corrente
        id = beta (vgs - vp)^2 iniettata da drain a source (0 sotto il pinch-off), senza lambda e senza
        corrente di gate. Vale solo dove vds resta sopra vgs - vp (es. le coppie differenziali con il
        drain verso l'alimentazione o su un carico piccolo): metà delle porte del modello completo. */
    void addNjfetSaturated (int gate, int drain, int source, double idss, double pinchOff)
    {
        Device d;
        d.kind = Device::njfetSaturated;
        d.port = addPort (gate, source, drain, source);
        d.vp = pinchOff;
        d.beta = idss / (pinchOff * pinchOff);
        jassert (numDevices < NP);
        devices[(size_t) numDevices++] = d;
    }

    //==============================================================================
    void prepare (double sampleRate)
    {
        jassert ((int) capacitors.size() == NC && (int) inputs.size() == NU && (int) outputs.size() == NY
                 && (int) ports.size() == NP);

        size = numNodes + NU;
        S.assign ((size_t) (size * size), 0.0);
        P.assign ((size_t) (size * size), 0.0);
        for (int c = 0; c < NC; ++c)
        {
            const auto& cc = capacitors[(size_t) c];
            gc[(size_t) c] = cc.inductor ? 1.0 / (2.0 * cc.farads * sampleRate) : 2.0 * cc.farads * sampleRate;
        }

        dirty = true;
        update();
        h.fill (0.0);
        v.fill (0.0);
        havePrevious = false;
    }

    void setResistance (int index, double ohms)
    {
        auto& r = resistors[(size_t) index];
        if (! juce::exactlyEqual (r.ohms, ohms))
        {
            r.ohms = ohms;
            dirty = true;
        }
    }

    /** Ricalcola le matrici se qualche resistenza è cambiata. Senza allocazioni. */
    void update()
    {
        if (! dirty || size == 0)
            return;
        dirty = false;

        buildMatrix (true);
        invert();

        const auto pv = [this] (int rowNode, int col) { return rowNode > 0 ? at (P, rowNode - 1, col) : 0.0; };
        const auto pairCol = [&] (int a, int b, int col) { return pv (a, col) - pv (b, col); };
        // e_ab^T P e_cd: tra due coppie di nodi
        const auto pairPair = [&] (int a, int b, int c, int d)
        {
            return (c > 0 ? pairCol (a, b, c - 1) : 0.0) - (d > 0 ? pairCol (a, b, d - 1) : 0.0);
        };

        for (int c = 0; c < NC; ++c)
        {
            // condensatore: h' = 2 g v - h; induttanza: h' = h - 2 g v (la stessa riga col segno cambiato)
            const auto& cc = capacitors[(size_t) c];
            const double sign = cc.inductor ? -1.0 : 1.0;
            const double scale = 2.0 * gc[(size_t) c];
            for (int d = 0; d < NC; ++d)
            {
                const auto& cd = capacitors[(size_t) d];
                Mxx[(size_t) c][(size_t) d] = sign * (scale * pairPair (cc.a, cc.b, cd.a, cd.b) - (c == d ? 1.0 : 0.0));
            }
            for (int u = 0; u < NU; ++u)
                Mxu[(size_t) c][(size_t) u] = sign * scale * pairCol (cc.a, cc.b, numNodes + u);
            for (int j = 0; j < NP; ++j)
                Mxn[(size_t) c][(size_t) j] = -sign * scale * pairPair (cc.a, cc.b, ports[(size_t) j].ca, ports[(size_t) j].cb);
        }

        for (int j = 0; j < NP; ++j)
        {
            const auto& pj = ports[(size_t) j];
            for (int d = 0; d < NC; ++d)
                Mnx[(size_t) j][(size_t) d] = pairPair (pj.a, pj.b, capacitors[(size_t) d].a, capacitors[(size_t) d].b);
            for (int u = 0; u < NU; ++u)
                Mnu[(size_t) j][(size_t) u] = pairCol (pj.a, pj.b, numNodes + u);
            for (int k = 0; k < NP; ++k)
                K[(size_t) j][(size_t) k] = pairPair (pj.a, pj.b, ports[(size_t) k].ca, ports[(size_t) k].cb);
        }

        for (int y = 0; y < NY; ++y)
        {
            const int node = outputs[(size_t) y];
            for (int d = 0; d < NC; ++d)
                Myx[(size_t) y][(size_t) d] = pairPair (node, 0, capacitors[(size_t) d].a, capacitors[(size_t) d].b);
            for (int u = 0; u < NU; ++u)
                Myu[(size_t) y][(size_t) u] = pv (node, numNodes + u);
            for (int j = 0; j < NP; ++j)
                Myn[(size_t) y][(size_t) j] = -pairPair (node, 0, ports[(size_t) j].ca, ports[(size_t) j].cb);
        }
    }

    //==============================================================================
    /** Punto di lavoro in continua con gli ingressi `in` (condensatori aperti, GMIN su ogni nodo
        perché i nodi tra un condensatore e un diodo non restano appesi), poi stati dei condensatori
        a regime. Thread dell'interfaccia o prepareToPlay: alloca. Restituisce false se Newton non
        converge nemmeno alzando l'alimentazione a passi. */
    bool setOperatingPoint (const double* in)
    {
        update();
        buildMatrix (false);
        invert();

        // senza condensatori: v = Edc u - Kdc i(v)
        std::array<std::array<double, NP>, NP> Kdc {};
        std::array<double, NP> pdc {};
        const auto pv = [this] (int rowNode, int col) { return rowNode > 0 ? at (P, rowNode - 1, col) : 0.0; };
        const auto pairCol = [&] (int a, int b, int col) { return pv (a, col) - pv (b, col); };

        bool ok = false;
        v.fill (0.0);
        havePrevious = false;
        for (int step = 1; step <= 20; ++step)   // alimentazione a passi: 5%, 10% ... 100%
        {
            const double frac = step / 20.0;
            for (int j = 0; j < NP; ++j)
            {
                const auto& pj = ports[(size_t) j];
                double p = 0.0;
                for (int u = 0; u < NU; ++u)
                    p += pairCol (pj.a, pj.b, numNodes + u) * in[u] * frac;
                pdc[(size_t) j] = p;
                for (int k = 0; k < NP; ++k)
                {
                    const auto& pk = ports[(size_t) k];
                    Kdc[(size_t) j][(size_t) k] = (pk.ca > 0 ? pairCol (pj.a, pj.b, pk.ca - 1) : 0.0)
                                                - (pk.cb > 0 ? pairCol (pj.a, pj.b, pk.cb - 1) : 0.0);
                }
            }
            ok = newton (pdc, Kdc, 200) < 200;
        }

        // tensioni dei nodi in continua -> stati: corrente nulla nei condensatori (i = gc v - h), h = gc v_c,
        // che è anche il punto fisso di h' = 2 gc v - h
        std::array<double, NP> idc {};
        currents (v, idc);
        std::vector<double> x ((size_t) numNodes, 0.0);
        for (int n = 1; n <= numNodes; ++n)
        {
            double s = 0.0;
            for (int u = 0; u < NU; ++u)
                s += at (P, n - 1, numNodes + u) * in[u];
            for (int j = 0; j < NP; ++j)
            {
                const auto& pj = ports[(size_t) j];
                s -= ((pj.ca > 0 ? at (P, n - 1, pj.ca - 1) : 0.0) - (pj.cb > 0 ? at (P, n - 1, pj.cb - 1) : 0.0)) * idc[(size_t) j];
            }
            x[(size_t) (n - 1)] = s;
        }
        dcNodes = x;
        const auto nodeV = [&] (int n) { return n > 0 ? x[(size_t) (n - 1)] : 0.0; };
        for (int c = 0; c < NC; ++c)
        {
            // corrente nulla nei condensatori (h = g v); nell'induttanza la corrente del corto: h = g v - i
            const auto& cc = capacitors[(size_t) c];
            const double vc = nodeV (cc.a) - nodeV (cc.b);
            h[(size_t) c] = cc.inductor ? (gc[(size_t) c] - gShort) * vc : gc[(size_t) c] * vc;
        }

        dirty = true;   // la matrice ora è quella senza condensatori: ricostruisce quella vera
        update();
        return ok;
    }

    /** Tensione di un nodo nel punto di lavoro (dopo setOperatingPoint): per le verifiche. */
    double getOperatingVoltage (int node) const
    {
        return node > 0 && node <= (int) dcNodes.size() ? dcNodes[(size_t) (node - 1)] : 0.0;
    }

    //==============================================================================
    /** Un campione: in = tensioni degli ingressi, out = tensioni delle uscite. Thread audio. */
    void process (const double* in, double* out) noexcept
    {
        std::array<double, NP> p {};
        for (size_t j = 0; j < NP; ++j)
        {
            double s = 0.0;
            for (size_t d = 0; d < NC; ++d) s += Mnx[j][d] * h[d];
            for (size_t u = 0; u < NU; ++u) s += Mnu[j][u] * in[u];
            p[j] = s;
        }

        // predittore: v si sposta lungo dv/dp = J^-1 del campione prima (9,8 -> 6,2 iterazioni per
        // campione nei quattro blocchi; l'estrapolazione lineare di v ne dava 8,4)
        if (havePrevious)
        {
            std::array<double, NP> dp {}, dv {};
            auto J = lastJ;
            for (size_t j = 0; j < NP; ++j)
                dp[j] = p[j] - lastP[j];
            solve (J, dp, dv);
            for (size_t j = 0; j < NP; ++j)
                v[j] += juce::jlimit (-0.1, 0.1, dv[j]);   // mai più di 100 mV alla volta
        }
        lastP = p;
        havePrevious = true;

        lastIterations = newton (p, K, maxIterations);
        const auto& i = lastI;

        for (size_t y = 0; y < NY; ++y)
        {
            double s = 0.0;
            for (size_t j = 0; j < NP; ++j) s += Myn[y][j] * i[j];
            for (size_t d = 0; d < NC; ++d) s += Myx[y][d] * h[d];
            for (size_t u = 0; u < NU; ++u) s += Myu[y][u] * in[u];
            out[y] = s;
        }

        std::array<double, NC> next;
        for (size_t c = 0; c < NC; ++c)
        {
            double s = 0.0;
            for (size_t j = 0; j < NP; ++j) s += Mxn[c][j] * i[j];
            for (size_t d = 0; d < NC; ++d) s += Mxx[c][d] * h[d];
            for (size_t u = 0; u < NU; ++u) s += Mxu[c][u] * in[u];
            next[c] = s;
        }
        h = next;
    }

    int getLastIterations() const noexcept   { return lastIterations; }

    /** Stati dei condensatori e tensioni delle porte: per tenere da parte il punto di lavoro di un circuito
        che non sta suonando e rimetterlo quando torna in uso (thread audio, senza allocare). */
    struct State { std::array<double, NC> h {}; std::array<double, NP> v {}; };
    State getState() const noexcept           { return { h, v }; }
    void setState (const State& s) noexcept   { h = s.h; v = s.v; havePrevious = false; }

    /** Residuo (in volt sulle porte) sotto il quale Newton si ferma. */
    void setTolerance (double volts) noexcept   { tolerance = volts; }
    double getPortVoltage (int j) const noexcept { return v[(size_t) j]; }

private:
    struct Resistor  { int a, b; double ohms; };
    struct Capacitor { int a, b; double farads; bool inductor; };   // farads = henry per le induttanze
    struct Port      { int a, b, ca, cb; };   // tensione tra a e b, corrente iniettata da ca a cb (di solito gli stessi nodi)
    struct Device
    {
        enum Kind { diodePair, npn, njfet, njfetSaturated } kind = diodePair;
        int port = 0, port2 = 0;
        double is = 1e-14, vt = thermalVoltage, bf = 100.0, br = 1.0;
        double vp = -1.0, beta = 1.0e-3, lambda = 0.0;   // JFET
        double vcrit = 0.6;   // tensione critica di pnjlim: vt ln(vt / (sqrt2 Is))
    };

    static constexpr int maxIterations = 30;
    static constexpr double gShort = 1.0e3;   // induttanza in continua: 1 mOhm

    int addPort (int a, int b)   { return addPort (a, b, a, b); }
    int addPort (int a, int b, int ca, int cb)   { ports.push_back ({ a, b, ca, cb }); return (int) ports.size() - 1; }

    double& at (std::vector<double>& m, int r, int c)             { return m[(size_t) (r * size + c)]; }
    double at (const std::vector<double>& m, int r, int c) const  { return m[(size_t) (r * size + c)]; }

    void buildMatrix (bool withCapacitors)
    {
        std::fill (S.begin(), S.end(), 0.0);
        const auto stamp = [this] (int a, int b, double g)
        {
            if (a > 0) at (S, a - 1, a - 1) += g;
            if (b > 0) at (S, b - 1, b - 1) += g;
            if (a > 0 && b > 0) { at (S, a - 1, b - 1) -= g; at (S, b - 1, a - 1) -= g; }
        };

        for (auto& r : resistors)
            stamp (r.a, r.b, 1.0 / r.ohms);
        if (withCapacitors)
            for (int c = 0; c < NC; ++c)
                stamp (capacitors[(size_t) c].a, capacitors[(size_t) c].b, gc[(size_t) c]);
        else
        {
            for (int c = 0; c < NC; ++c)
                if (capacitors[(size_t) c].inductor)
                    stamp (capacitors[(size_t) c].a, capacitors[(size_t) c].b, gShort);
            for (int n = 1; n <= numNodes; ++n)
                at (S, n - 1, n - 1) += 1e-12;   // GMIN
        }

        int k = numNodes;
        for (auto node : inputs)
        {
            at (S, node - 1, k) += 1.0;
            at (S, k, node - 1) += 1.0;
            ++k;
        }
    }

    /** P = S^-1 (Gauss-Jordan con pivot parziale). */
    void invert()
    {
        std::fill (P.begin(), P.end(), 0.0);
        for (int r = 0; r < size; ++r)
            at (P, r, r) = 1.0;

        for (int col = 0; col < size; ++col)
        {
            int piv = col;
            for (int r = col + 1; r < size; ++r)
                if (std::abs (at (S, r, col)) > std::abs (at (S, piv, col)))
                    piv = r;
            if (piv != col)
                for (int c = 0; c < size; ++c)
                {
                    std::swap (at (S, col, c), at (S, piv, c));
                    std::swap (at (P, col, c), at (P, piv, c));
                }

            const double d = at (S, col, col);
            jassert (std::abs (d) > 1e-300);
            const double inv = 1.0 / d;
            for (int c = 0; c < size; ++c)
            {
                at (S, col, c) *= inv;
                at (P, col, c) *= inv;
            }
            for (int r = 0; r < size; ++r)
            {
                if (r == col)
                    continue;
                const double f = at (S, r, col);
                if (juce::exactlyEqual (f, 0.0))
                    continue;
                for (int c = 0; c < size; ++c)
                {
                    at (S, r, c) -= f * at (S, col, c);
                    at (P, r, c) -= f * at (P, col, c);
                }
            }
        }
    }

    static double safeExp (double x) noexcept   { return std::exp (std::min (x, 80.0)); }
    /** Giunzione di un transistor: sotto -40 Vt (circa -1 V) la corrente è sotto 1e-17 Is e vale 0.
        Nel funzionamento normale vbc sta intorno a -3,5 V: si salta quasi sempre un'esponenziale. */
    static double junctionExp (double x) noexcept   { return x < -40.0 ? 0.0 : safeExp (x); }

    /** Correnti delle porte e loro derivate (G[j][k] = di_j / dv_k: diverse da zero solo dentro
        lo stesso componente). */
    void currents (const std::array<double, NP>& vp, std::array<double, NP>& ip,
                   std::array<std::array<double, NP>, NP>* G = nullptr) const noexcept
    {
        for (int n = 0; n < numDevices; ++n)
        {
            const auto& d = devices[(size_t) n];
            if (d.kind == Device::diodePair)
            {
                const double e = safeExp (vp[(size_t) d.port] / d.vt), ie = 1.0 / e;
                ip[(size_t) d.port] = d.is * (e - ie);
                if (G != nullptr)
                    (*G)[(size_t) d.port][(size_t) d.port] = d.is * (e + ie) / d.vt;
            }
            else if (d.kind == Device::njfetSaturated)
            {
                const size_t j = (size_t) d.port;
                const double vov = vp[j] - d.vp;
                ip[j] = vov > 0.0 ? d.beta * vov * vov : 0.0;
                if (G != nullptr)
                    (*G)[j][j] = vov > 0.0 ? 2.0 * d.beta * vov : 0.0;
            }
            else if (d.kind == Device::njfet)
            {
                const size_t gs = (size_t) d.port, ds = (size_t) d.port2;
                // diodo di gate
                const double e = junctionExp (vp[gs] / d.vt);
                ip[gs] = d.is * (e - 1.0);
                // canale: con vds < 0 drain e source si scambiano (id = -f (vgd, -vds))
                const bool reverse = vp[ds] < 0.0;
                const double vg = reverse ? vp[gs] - vp[ds] : vp[gs];
                const double vd = std::abs (vp[ds]);
                double f = 0.0, f1 = 0.0, f2 = 0.0;   // f e le derivate rispetto a vg e vd
                const double vov = vg - d.vp;
                if (vov > 0.0)
                {
                    const double cl = 1.0 + d.lambda * vd;
                    if (vd < vov)   // zona lineare
                    {
                        const double q = 2.0 * vov * vd - vd * vd;
                        f = d.beta * q * cl;
                        f1 = 2.0 * d.beta * vd * cl;
                        f2 = d.beta * (2.0 * (vov - vd) * cl + q * d.lambda);
                    }
                    else            // saturazione
                    {
                        f = d.beta * vov * vov * cl;
                        f1 = 2.0 * d.beta * vov * cl;
                        f2 = d.beta * vov * vov * d.lambda;
                    }
                }
                ip[ds] = reverse ? -f : f;
                if (G != nullptr)
                {
                    (*G)[gs][gs] = d.is * e / d.vt;
                    (*G)[gs][ds] = 0.0;
                    if (reverse)   // id = -f (vgs - vds, -vds)
                    {
                        (*G)[ds][gs] = -f1;
                        (*G)[ds][ds] = f1 + f2;
                    }
                    else
                    {
                        (*G)[ds][gs] = f1;
                        (*G)[ds][ds] = f2;
                    }
                }
            }
            else
            {
                const size_t be = (size_t) d.port, bc = (size_t) d.port2;
                const double ef = junctionExp (vp[be] / d.vt), er = junctionExp (vp[bc] / d.vt);
                const double gf = d.is * ef / d.vt, gr = d.is * er / d.vt;
                // IC = Is (ef - er) - Is/br (er - 1); IB = Is/bf (ef - 1) + Is/br (er - 1)
                const double ic = d.is * (ef - er) - d.is / d.br * (er - 1.0);
                const double ib = d.is / d.bf * (ef - 1.0) + d.is / d.br * (er - 1.0);
                ip[bc] = -ic;            // porta bc: da base a collettore
                ip[be] = ib + ic;        // porta be: corrente d'emettitore
                if (G != nullptr)
                {
                    const double dic_dbe = gf, dic_dbc = -gr - gr / d.br;
                    const double dib_dbe = gf / d.bf, dib_dbc = gr / d.br;
                    (*G)[bc][be] = -dic_dbe;
                    (*G)[bc][bc] = -dic_dbc;
                    (*G)[be][be] = dib_dbe + dic_dbe;
                    (*G)[be][bc] = dib_dbc + dic_dbc;
                }
            }
        }
    }

    /** pnjlim di SPICE: limita il passo sull'esponenziale di una giunzione. */
    static double limitJunction (double vnew, double vold, double vt, double vcrit) noexcept
    {
        if (vnew > vcrit && std::abs (vnew - vold) > 2.0 * vt)
        {
            if (vold > 0.0)
            {
                const double arg = 1.0 + (vnew - vold) / vt;
                return arg > 0.0 ? vold + vt * std::log (arg) : vcrit;
            }
            return vt * std::log (vnew / vt);
        }
        return vnew;
    }

    /** v = p - K i(v) con Newton: J = I + K G. Parte da v com'è (soluzione del campione prima,
        già spostata dal predittore). Esce appena il residuo è sotto 1 µV, prima di fare il passo:
        con un buon predittore basta una sola valutazione delle esponenziali. Lascia in lastI le
        correnti e in lastJ lo jacobiano dell'ultima valutazione. */
    int newton (const std::array<double, NP>& p, const std::array<std::array<double, NP>, NP>& Kx, int limit) noexcept
    {
        std::array<double, NP> f {}, step {};
        std::array<std::array<double, NP>, NP> G {}, J {};
        auto& i = lastI;
        int it = 0;
        while (it < limit)
        {
            ++it;
            for (auto& row : G) row.fill (0.0);
            currents (v, i, &G);

            double residual = 0.0;
            for (size_t j = 0; j < NP; ++j)
            {
                double s = v[j] - p[j];
                for (size_t k = 0; k < NP; ++k) s += Kx[j][k] * i[k];
                f[j] = -s;
                residual = std::max (residual, std::abs (s));
                for (size_t k = 0; k < NP; ++k)
                {
                    double t = (j == k ? 1.0 : 0.0);
                    for (size_t m = 0; m < NP; ++m) t += Kx[j][m] * G[m][k];
                    J[j][k] = t;
                }
            }
            lastJ = J;
            if (residual < tolerance)
                break;

            solve (J, f, step);

            double largest = 0.0;
            for (int n = 0; n < numDevices; ++n)
            {
                const auto& d = devices[(size_t) n];
                const auto limitPort = [&] (size_t j, bool symmetric)
                {
                    const double old = v[j];
                    double nv = old + step[j];
                    if (symmetric && nv < 0.0)
                        nv = -limitJunction (-nv, -old, d.vt, d.vcrit);
                    else
                        nv = limitJunction (nv, old, d.vt, d.vcrit);
                    largest = std::max (largest, std::abs (nv - old));
                    v[j] = nv;
                };
                if (d.kind == Device::diodePair)
                    limitPort ((size_t) d.port, true);
                else if (d.kind == Device::njfetSaturated)
                {
                    const size_t j = (size_t) d.port;
                    const double old = v[j];
                    v[j] = old + juce::jlimit (-1.0, 1.0, step[j]);
                    largest = std::max (largest, std::abs (v[j] - old));
                }
                else if (d.kind == Device::njfet)
                {
                    // gate: giunzione (pnjlim) e mai più di 1 V a passo; canale: mai più di 1 V a passo
                    const size_t gs = (size_t) d.port, ds = (size_t) d.port2;
                    const double oldGs = v[gs], oldDs = v[ds];
                    double ng = limitJunction (oldGs + juce::jlimit (-1.0, 1.0, step[gs]), oldGs, d.vt, d.vcrit);
                    double nd = oldDs + juce::jlimit (-1.0, 1.0, step[ds]);
                    largest = std::max (largest, std::max (std::abs (ng - oldGs), std::abs (nd - oldDs)));
                    v[gs] = ng;
                    v[ds] = nd;
                }
                else
                {
                    limitPort ((size_t) d.port, false);
                    limitPort ((size_t) d.port2, false);
                }
            }
            if (largest < 1e-7)   // 0,1 µV: correnti aggiornate al primo ordine, senza altre esponenziali
            {
                for (size_t j = 0; j < NP; ++j)
                    for (size_t k = 0; k < NP; ++k)
                        i[j] += G[j][k] * step[k];
                break;
            }
        }
        return it;
    }

    /** J x = f con eliminazione di Gauss e pivot parziale (NP piccolo, tutto sullo stack). */
    static void solve (std::array<std::array<double, NP>, NP>& J, std::array<double, NP>& f, std::array<double, NP>& x) noexcept
    {
        for (size_t col = 0; col < NP; ++col)
        {
            size_t piv = col;
            for (size_t r = col + 1; r < NP; ++r)
                if (std::abs (J[r][col]) > std::abs (J[piv][col]))
                    piv = r;
            if (piv != col)
            {
                std::swap (J[piv], J[col]);
                std::swap (f[piv], f[col]);
            }
            const double inv = 1.0 / J[col][col];
            for (size_t r = col + 1; r < NP; ++r)
            {
                const double m = J[r][col] * inv;
                if (juce::exactlyEqual (m, 0.0))
                    continue;
                for (size_t c = col; c < NP; ++c)
                    J[r][c] -= m * J[col][c];
                f[r] -= m * f[col];
            }
        }
        for (size_t r = NP; r-- > 0;)
        {
            double s = f[r];
            for (size_t c = r + 1; c < NP; ++c)
                s -= J[r][c] * x[c];
            x[r] = s / J[r][r];
        }
    }

    std::vector<Resistor> resistors;
    std::vector<Capacitor> capacitors;
    std::vector<Port> ports;
    std::array<Device, NP> devices {};   // al massimo una per porta; array fisso: i cicli caldi si srotolano
    int numDevices = 0;
    std::vector<int> inputs, outputs;
    std::vector<double> S, P, dcNodes;
    int numNodes = 0, size = 0;
    bool dirty = true;

    std::array<std::array<double, NC>, NC> Mxx {};
    std::array<std::array<double, NU>, NC> Mxu {};
    std::array<std::array<double, NP>, NC> Mxn {};
    std::array<std::array<double, NC>, NP> Mnx {};
    std::array<std::array<double, NU>, NP> Mnu {};
    std::array<std::array<double, NP>, NP> K {};
    std::array<std::array<double, NC>, NY> Myx {};
    std::array<std::array<double, NU>, NY> Myu {};
    std::array<std::array<double, NP>, NY> Myn {};
    std::array<double, NC> gc {}, h {};
    std::array<double, NP> v {}, lastI {}, lastP {};
    std::array<std::array<double, NP>, NP> lastJ {};
    bool havePrevious = false;
    double tolerance = 1e-6;
    int lastIterations = 0;
};
