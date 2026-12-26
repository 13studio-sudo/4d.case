// part of Sheet.cpp: dimensions, tolerances, balloons, tables, frame, title block
void gdt(Sheet& s, const std::string& k, double x, double y, double h) {   // symbols of geometrical tolerances (ISO 1101), drawn with lines
    double r = h * .36; auto L = [&](double a, double b, double c, double d) { top(s, x + a * h, y + b * h, x + c * h, y + d * h); };
    auto C = [&](double cy, double q, double a0 = 0, double a1 = 2 * PI) { s.over.push_back(arcLine(x, y + cy, q, DIM, a0, a1)); };
    auto run = [&](double o) { L(o - .32, -.4, o + .3, .4); arrow(s, {x + (o + .3) * h, y + .4 * h}, {x + (o - .32) * h, y - .4 * h}, h * .4); };
    if (k == "position") { C(0, r); L(-.52, 0, .52, 0); L(0, -.52, 0, .52); }
    else if (k == "concentricity") { C(0, r); C(0, r * .5); }
    else if (k == "perpendicularity") { L(-.42, -.4, .42, -.4); L(0, -.4, 0, .45); }
    else if (k == "parallelism") { L(-.35, -.42, .05, .42); L(-.05, -.42, .35, .42); }
    else if (k == "flatness") { L(-.5, -.3, .2, -.3); L(.2, -.3, .5, .3); L(.5, .3, -.2, .3); L(-.2, .3, -.5, -.3); }
    else if (k == "cylindricity") { C(0, r * .7); L(-.55, -.42, -.2, .42); L(.2, -.42, .55, .42); }
    else if (k == "roundness") C(0, r);
    else if (k == "runout") run(0);
    else if (k == "totalrunout") { run(-.15); run(.2); L(-.47, -.4, -.12, -.4); }
    else if (k == "profile") { C(-r * .4, r, 0, PI); L(-.36, -.145, .36, -.145); }
    else throw std::runtime_error("unknown tolerance symbol: " + k);
}

struct Notes {
    Ctx& c; Sheet& sh; View& v; double th, ar; int dec; json& rep;
    double W(const std::string& s, double h) const { return textWidth(c.mono, s, h); }
    void text(double x, double y, double h, const std::string& s, int anchor = 0, double rot = 0, bool title = false) { sh.texts.push_back({x, y, h, s, anchor, rot, title}); }
    // dimension points go to the nearest drawn corner, so the value comes from the model and not from the typed number
    P2 snap(const json& j, double& d) const { P2 p = v.proj(v3(j)), b = p; double m = .3; bool hit = false; for (auto& q : v.snap) { double e = dist(q, p); if (e < m) { m = e; b = q; hit = true; } } double x = hit ? m + .12 : 1.2; for (auto& q : v.exact) { double e = dist(q, p); if (e <= x) { x = e; b = q; m = hit ? std::min(m, e) : e; hit = true; } } d = !hit ? -1 : m / v.s; return b; }
    void value(const std::string& t, const json& tol, double x, double y, double rot, int anchor) {
        std::string a, b; if (tol.is_string()) a = tol.get<std::string>(); else if (tol.is_array() && tol.size() == 2) { a = tol[0].get<std::string>(); b = tol[1].get<std::string>(); }
        double w = W(t, th), h2 = b.empty() ? th : th * .68, tw = a.empty() ? 0 : std::max(W(a, h2), W(b, h2)) + th * .35, cs = std::cos(rot), sn = std::sin(rot), s0 = anchor == 1 ? -(w + tw) / 2 : anchor == 2 ? -(w + tw) : 0;
        auto at = [&](double u, double q) { return P2{x + u * cs - q * sn, y + u * sn + q * cs}; };
        double pad = .3, b0 = b.empty() ? 0 : -th * .42, b1 = b.empty() ? th : th * 1.35;
        sh.fills.push_back({{at(s0 - pad, b0 - pad), at(s0 + w + tw + pad, b0 - pad), at(s0 + w + tw + pad, b1 + pad), at(s0 - pad, b1 + pad)}, false});
        auto put = [&](double u, double q, const std::string& s, double h) { P2 p = at(u, q); text(p.x, p.y, h, s, 0, rot); };
        put(s0, 0, t, th); double u = s0 + w + th * .35;
        if (b.empty()) { if (!a.empty()) put(u, 0, a, th); } else { put(u, th * .62, a, h2); put(u, -th * .32, b, h2); }
    }
    std::string label(const json& j, double val, const char* pre, const char* suf = "") const { return gets(j, "pre") + (j.contains("text") ? j["text"].get<std::string>() : std::string(pre) + num(val, get(j, "dec", dec)) + suf) + gets(j, "suf"); }

    void linear(const json& j, const std::string& type) {
        double da, db; P2 a = snap(j.at("a"), da), b = snap(j.at("b"), db); double off = get(j, "off", 8.); std::string o = lower(gets(j, "dir", type.c_str())); P2 u, n;
        if (o == "h") u = {1, 0}; else if (o == "v") u = {0, 1}; else { double l = dist(a, b); if (l < 1e-6) throw std::runtime_error("dimension of zero length: " + j.dump()); u = {(b.x - a.x) / l, (b.y - a.y) / l}; }
        n = {-u.y, u.x}; if (o == "v") n = {1, 0};
        double ta = a.x * u.x + a.y * u.y, tb = b.x * u.x + b.y * u.y; if (ta > tb) { std::swap(a, b); std::swap(ta, tb); std::swap(da, db); }
        double na = a.x * n.x + a.y * n.y, nb = b.x * n.x + b.y * n.y, nl = (off >= 0 ? std::max(na, nb) : std::min(na, nb)) + off;
        if (j.contains("line")) { P2 q = v.proj(v3(j["line"])); nl = q.x * n.x + q.y * n.y + off; }
        if (j.contains("sheet")) nl = j["sheet"].get<double>();   // absolute sheet position of the dimension line (h: y, v: x): rows line up
        auto at = [&](double t, double w) { return P2{u.x * t + n.x * w, u.y * t + n.y * w}; };
        double val = (tb - ta) / v.s; if (val < 1e-9) throw std::runtime_error("dimension of zero length: " + j.dump());
        for (auto q : {std::make_pair(ta, na), std::make_pair(tb, nb)}) { double s = nl > q.second ? 1 : -1; if (std::abs(nl - q.second) > 1.2) { P2 e = at(q.first, q.second + s * .8), f = at(q.first, nl + s * 1.6); seg(sh, e.x, e.y, f.x, f.y, DIM); } }
        std::string t = label(j, val, type == "dia" ? "\xC3\x98" : ""); json tol = j.contains("tol") ? j["tol"] : json();
        double tw = W(t, th); if (tol.is_string()) tw += W(tol.get<std::string>(), th) + th * .35; else if (tol.is_array()) tw += th * 2.6;
        double L = tb - ta; P2 A = at(ta, nl), E = at(tb, nl); bool out = L < 2.6 * ar;
        if (!out) { seg(sh, A.x, A.y, E.x, E.y, DIM); arrow(sh, A, E, ar); arrow(sh, E, A, ar); }
        else { P2 A2 = at(ta - 2.4 * ar, nl), E2 = at(tb + 2.4 * ar, nl); seg(sh, A2.x, A2.y, E2.x, E2.y, DIM); arrow(sh, A, A2, ar); arrow(sh, E, E2, ar); }
        for (P2 q : {A, E}) { v.lo = {std::min(v.lo.x, q.x - th), std::min(v.lo.y, q.y - th)}; v.hi = {std::max(v.hi.x, q.x + th), std::max(v.hi.y, q.y + th)}; }   // what comes later keeps clear of it
        double rot = std::atan2(u.y, u.x); if (rot > PI / 2 + 1e-6) rot -= PI; if (rot < -PI / 2 + 1e-6) rot += PI;
        P2 tn{-std::sin(rot), std::cos(rot)}; double tm = (ta + tb) / 2 + get(j, "shift", 0.);
        if (tw > L - (out ? 0 : 2.2 * ar) && !j.contains("shift")) tm = get(j, "side", 1) > 0 ? tb + 2.4 * ar + tw / 2 + .6 : ta - 2.4 * ar - tw / 2 - .6;
        P2 c0 = at(tm, nl); if (tm + tw / 2 > tb) { P2 e = at(tm + tw / 2, nl); seg(sh, E.x, E.y, e.x, e.y, DIM); } else if (tm - tw / 2 < ta) { P2 e = at(tm - tw / 2, nl); seg(sh, A.x, A.y, e.x, e.y, DIM); }
        value(t, tol, c0.x + tn.x * .9, c0.y + tn.y * .9, rot, 1);
        json r = {{"view", v.id}, {"type", type}, {"value", std::round(val * 1e4) / 1e4}, {"text", t}};
        if (da < 0 || db < 0) { r["free"] = true; c.warn.push_back("view " + v.id + ": dimension " + t + " does not touch a drawn corner, check its points"); }
        rep.push_back(r);
    }
    void leader(P2 p, P2 e, double w, bool dot) {   // line with a shelf of length w at e
        double sd = e.x >= p.x ? 1 : -1; sh.leads.push_back({p, e}); seg(sh, p.x, p.y, e.x, e.y, DIM); if (w > 0) seg(sh, e.x, e.y, e.x + sd * w, e.y, DIM);
        if (dot) { Fill f; for (int i = 0; i < 16; i++) f.p.push_back({p.x + .45 * std::cos(i * PI / 8), p.y + .45 * std::sin(i * PI / 8)}); sh.fills.push_back(f); } else arrow(sh, p, e, ar);
    }
    void one(const json& j) {
        std::string t = lower(gets(j, "type", "aligned"));
        if (t == "h" || t == "v" || t == "aligned" || t == "dia") return linear(j, t);
        if (t == "radius" || t == "diameter") {
            P2 o = v.proj(v3(j.at("c"))), p = v.proj(v3(j.at("p"))); double r = dist(o, p), L = get(j, "off", 8.); if (r < 1e-9) throw std::runtime_error("radius of zero");
            P2 e{p.x + (p.x - o.x) / r * L, p.y + (p.y - o.y) / r * L}; double val = (t == "radius" ? 1 : 2) * r / v.s, sd = e.x >= p.x ? 1 : -1; std::string s = label(j, val, t == "radius" ? "R" : "\xC3\x98");
            leader(p, e, W(s, th) + 1, false); value(s, j.contains("tol") ? j["tol"] : json(), e.x + sd * .5, e.y + .9, 0, sd > 0 ? 0 : 2); rep.push_back({{"view", v.id}, {"type", t}, {"value", val}, {"text", s}}); return;
        }
        if (t == "angle") {
            P2 o = v.proj(v3(j.at("v"))), a = v.proj(v3(j.at("a"))), b = v.proj(v3(j.at("b"))); double x = std::atan2(a.y - o.y, a.x - o.x), y = std::atan2(b.y - o.y, b.x - o.x); while (y < x) y += 2 * PI;
            if (y - x > PI) { std::swap(x, y); std::swap(a, b); while (y < x) y += 2 * PI; }
            double r = get(j, "r", 18.), val = (y - x) * 180 / PI; std::string s = label(j, val, "", "\xC2\xB0"); sh.lines.push_back(arcLine(o.x, o.y, r, DIM, x, y));
            for (int k = 0; k < 2; k++) { double q = k ? y : x, l = dist(k ? b : a, o), g = (k ? -1 : 1) * ar / r; if (l < r) seg(sh, o.x + std::cos(q) * (l + .8), o.y + std::sin(q) * (l + .8), o.x + std::cos(q) * (r + 1.6), o.y + std::sin(q) * (r + 1.6), DIM); arrow(sh, {o.x + r * std::cos(q), o.y + r * std::sin(q)}, {o.x + r * std::cos(q + g), o.y + r * std::sin(q + g)}, ar); }
            double m = (x + y) / 2; value(s, json(), o.x + (r + 1.2) * std::cos(m), o.y + (r + 1.2) * std::sin(m) - th / 2 + th * .5 * std::sin(m), 0, std::cos(m) > .35 ? 0 : std::cos(m) < -.35 ? 2 : 1); rep.push_back({{"view", v.id}, {"type", t}, {"value", val}, {"text", s}}); return;
        }
        P2 p = v.proj(v3(j.at("p"))), e = j.contains("at") ? p2(j["at"]) : P2{p.x + get(j, "dx", 12.), p.y + get(j, "dy", 10.)}; double sd = e.x >= p.x ? 1 : -1;
        if (t == "note") {
            auto L = split(j.at("text").get<std::string>(), '\n'); double w = 0; for (auto& s : L) w = std::max(w, W(s, th));
            leader(p, e, w + 1, get(j, "dot", false)); clearBox(sh, sd > 0 ? e.x + .3 : e.x - w - .9, e.y + .5, w + .6, th + .8);
            for (size_t i = 0; i < L.size(); i++) text(e.x + sd * .5, i == 0 ? e.y + .9 : e.y - (double)i * th * 1.6, th, L[i], sd > 0 ? 0 : 2);
        } else if (t == "finish") {   // surface texture (ISO 21920-1)
            double h = th * 1.4; P2 q{p.x + get(j, "dx", 0.), p.y + get(j, "dy", 0.)}; std::string s = gets(j, "text", "Ra 3.2"); clearBox(sh, q.x - h * .6, q.y + .2, h * 1.9 + W(s, th), 2 * h);
            top(sh, q.x, q.y, q.x - h * .58, q.y + h); top(sh, q.x - h * .58, q.y + h, q.x + h * .58, q.y + h); top(sh, q.x, q.y, q.x + h * 1.15, q.y + 2 * h); top(sh, q.x + h * 1.15, q.y + 2 * h, q.x + h * 1.15 + W(s, th) + .8, q.y + 2 * h); text(q.x + h * 1.15 + .4, q.y + 2 * h - th * 1.35, th, s);
        } else if (t == "datum") {
            double dx = get(j, "dx", 0.), dy = get(j, "dy", -8.), l = std::max(1e-6, std::hypot(dx, dy)), b = th * 1.9, k = th * .8; P2 q{p.x + dx, p.y + dy}, u{dx / l, dy / l}; seg(sh, p.x, p.y, q.x, q.y, DIM);
            sh.fills.push_back({{{p.x - u.y * k * .7, p.y + u.x * k * .7}, {p.x + u.y * k * .7, p.y - u.x * k * .7}, {p.x + u.x * k * 1.2, p.y + u.y * k * 1.2}}});
            double cx = q.x + u.x * b / 2, cy = q.y + u.y * b / 2; clearBox(sh, cx - b / 2, cy - b / 2, b, b); frame(cx - b / 2, cy - b / 2, b, b); text(cx, cy - th / 2, th, gets(j, "letter", "A"), 1);
        } else if (t == "tolerance") {
            double h = th * 2; std::vector<std::string> cell{gets(j, "value", "0.05")}; if (j.contains("datums")) for (auto& d : j["datums"]) cell.push_back(d.get<std::string>());
            double w = h; for (auto& s : cell) w += W(s, th) + th; double x = sd > 0 ? e.x : e.x - w; leader(p, e, 0, false); clearBox(sh, x, e.y - h / 2, w, h); frame(x, e.y - h / 2, h, h); gdt(sh, lower(j.at("symbol").get<std::string>()), x + h / 2, e.y, th * 1.15); x += h;
            for (auto& s : cell) { double q = W(s, th) + th; frame(x, e.y - h / 2, q, h); text(x + q / 2, e.y - th / 2, th, s, 1); x += q; }
        } else throw std::runtime_error("unknown dimension type: " + t);
    }
    void frame(double x, double y, double w, double h) { top(sh, x, y, x + w, y); top(sh, x + w, y, x + w, y + h); top(sh, x + w, y + h, x, y + h); top(sh, x, y + h, x, y); }

    // a point inside the visible part of a body: the middle of its widest free area
    bool target(const std::set<int>& bodies, P2& out) const {
        double best = 0;
        for (int y = 2; y < v.H; y += 3) for (int x = 0; x < v.W;) {
            int b = v.id2[(size_t)y * v.W + x]; if (b < 0 || !bodies.count(b)) { x++; continue; }
            int e = x; while (e < v.W && v.id2[(size_t)y * v.W + e] == b) e++;
            int m = (x + e) / 2, a = 0, d = 0; while (a < 400 && y + a < v.H && v.id2[(size_t)(y + a) * v.W + m] == b) a++; while (d < 400 && y - d >= 0 && v.id2[(size_t)(y - d) * v.W + m] == b) d++;
            double s = std::min(e - x, 2 * std::min(a, d)) + .02 * (e - x) + .003 * y; if (s > best) { best = s; out = {v.ox + (m + .5) / v.res, v.oy + (y + .5) / v.res}; } x = e;
        }
        return best > 0;
    }
#include "SheetPlace.inl"
    void balloons(const json& j) {
        const json& list = j.is_object() ? j.at("items") : j; json o = j.is_object() ? j : json::object(); double r = get(o, "r", th * 1.55), m = get(o, "margin", 12.); std::string lay = gets(o, "layout", "rows"); struct T { P2 p, q; std::string n; }; std::vector<T> L;
        for (auto& b : list) {
            T t; t.n = b.at("n").is_string() ? b["n"].get<std::string>() : std::to_string(b["n"].get<int>());
            if (b.contains("p")) t.p = v.proj(v3(b["p"]));
            else { std::set<int> S; for (int i : v.body) if (listed(b, "body", (*c.bodies)[i].name)) S.insert(i); if (!target(S, t.p)) { c.warn.push_back("view " + v.id + ": balloon " + t.n + " has no visible part (" + b.value("body", json()).dump() + ")"); continue; } }
            if (b.contains("at")) t.q = p2(b["at"]); else t.q = {1e9, 0};
            L.push_back(t);
        }
        std::vector<T*> F; for (auto& t : L) if (t.q.x > 1e8) F.push_back(&t);
        double x0 = v.lo.x, x1 = v.hi.x, y0 = v.lo.y - m, y1 = v.hi.y + m, my = (v.lo.y + v.hi.y) / 2;
        if (lay == "columns") {   // left and right of the view
            std::vector<T*> S[2]; for (auto t : F) S[t->p.x > (x0 + x1) / 2].push_back(t);
            for (int k = 0; k < 2; k++) { std::sort(S[k].begin(), S[k].end(), [](T* a, T* b) { return a->p.y < b->p.y; }); spread(S[k].size(), [&](size_t i) -> double& { return S[k][i]->q.y; }, [&](size_t i) { return S[k][i]->p.y; }, r * 2.5); for (auto t : S[k]) t->q.x = k ? x1 + m : x0 - m; }
        } else {                  // rows above and below, sorted: the leaders do not cross
            std::vector<T*> S[2]; for (auto t : F) { double up = t->p.y - my; int k = lay == "top" ? 1 : lay == "bottom" ? 0 : up > 0; S[k].push_back(t); }
            while (lay == "rows" && std::abs((int)S[0].size() - (int)S[1].size()) > 1) { int k = S[1].size() > S[0].size(); auto i = std::min_element(S[k].begin(), S[k].end(), [&](T* a, T* b) { return std::abs(a->p.y - my) < std::abs(b->p.y - my); }); S[1 - k].push_back(*i); S[k].erase(i); }
            for (int k = 0; k < 2; k++) { std::sort(S[k].begin(), S[k].end(), [](T* a, T* b) { return a->p.x < b->p.x; }); spread(S[k].size(), [&](size_t i) -> double& { return S[k][i]->q.x; }, [&](size_t i) { return S[k][i]->p.x + (S[k][i]->p.x - (x0 + x1) / 2) * .06; }, r * 2.5); for (auto t : S[k]) t->q.y = k ? y1 : y0; }
        }
        for (auto& t : L) {
            double l = dist(t.p, t.q); if (l > r) leader(t.p, {t.q.x + (t.p.x - t.q.x) / l * r, t.q.y + (t.p.y - t.q.y) / l * r}, 0, true);
            Fill f; f.ink = false; for (int i = 0; i < 40; i++) f.p.push_back({t.q.x + r * std::cos(i * PI / 20), t.q.y + r * std::sin(i * PI / 20)}); sh.fills.push_back(f); sh.over.push_back(arcLine(t.q.x, t.q.y, r, DIM)); text(t.q.x, t.q.y - th / 2, th, t.n, 1);
            v.lo = {std::min(v.lo.x, t.q.x - r), std::min(v.lo.y, t.q.y - r)}; v.hi = {std::max(v.hi.x, t.q.x + r), std::max(v.hi.y, t.q.y + r)};
        }
    }
    template <class Q, class G> static void spread(size_t n, Q q, G want, double gap) {   // keep the order, at least gap apart, close to the wanted place
        struct Bl { double pos; int n; }; std::vector<Bl> B; for (size_t i = 0; i < n; i++) { B.push_back({want(i) - i * gap, 1}); while (B.size() > 1 && B[B.size() - 2].pos > B.back().pos) { Bl b = B.back(); B.pop_back(); auto& a = B.back(); a.pos = (a.pos * a.n + b.pos * b.n) / (a.n + b.n); a.n += b.n; } }
        size_t i = 0; for (auto& b : B) for (int k = 0; k < b.n; k++, i++) q(i) = b.pos + i * gap;
    }
    void mark(const json& j) {
        std::string t = lower(gets(j, "type", "cut")), L = gets(j, "letter", "A");
        if (t == "detail") { P2 p = v.proj(v3(j.at("c"))); double r = j.at("r").get<double>() * v.s, a = get(j, "angle", 45.) * PI / 180; sh.over.push_back(arcLine(p.x, p.y, r, DIM)); P2 q{p.x + (r + th) * std::cos(a), p.y + (r + th) * std::sin(a)}; clearBox(sh, q.x - th * .7, q.y - th * .8, th * 1.4, th * 1.6); text(q.x, q.y - th * .6, th * 1.3, L, 1, 0, true); return; }
        P2 a = v.proj(v3(j.at("a"))), b = v.proj(v3(j.at("b"))); double l = dist(a, b), dx = (b.x - a.x) / l, dy = (b.y - a.y) / l, ext = get(j, "ext", 6.); a = {a.x - dx * ext, a.y - dy * ext}; b = {b.x + dx * ext, b.y + dy * ext};
        double s = get(j, "flip", false) ? -1 : 1, nx = -dy * s, ny = dx * s; if (get(j, "line", true)) seg(sh, a.x, a.y, b.x, b.y, CENTER);
        for (P2 p : {a, b}) { v.lo = {std::min(v.lo.x, p.x), std::min(v.lo.y, p.y - th)}; v.hi = {std::max(v.hi.x, p.x), std::max(v.hi.y, p.y + th)}; }
        for (int k = 0; k < 2; k++) { P2 p = k ? b : a; double q = k ? -1 : 1; seg(sh, p.x, p.y, p.x + q * dx * 5, p.y + q * dy * 5, CUT); P2 tip{p.x + nx * 1, p.y + ny * 1}, tail{p.x + nx * 9, p.y + ny * 9}; (void)tip; seg(sh, p.x, p.y, tail.x, tail.y, DIM); arrow(sh, tail, p, ar * 1.5); double ox = tail.x + nx * (th + .8) - q * dx * 0, oy = tail.y + ny * (th + .8); text(ox, oy - th * .65, th * 1.3, L, 1, 0, true); }   // the arrows show the direction of view
    }
    void caption(const json& j, double sheetScale, double mid) {
        std::string a = gets(j, "label"), b = get(j, "showscale", !a.empty() || std::abs(v.s - sheetScale) > 1e-9) ? "SCALE " + scaleText(v.s) : ""; if (a.empty() && b.empty()) return;
        P2 p{mid, v.lo.y - th * 2.6}; if (gets(j, "labelpos") == "above") p.y = v.hi.y + th * 3.4; if (j.contains("labelat")) p = p2(j["labelat"]);
        if (!a.empty()) text(p.x, p.y, th * 1.15, a, 1, 0, true);
        if (!b.empty()) text(p.x, p.y - (a.empty() ? 0 : th * 1.9), th, b, 1);
    }
};

// ---------------------------------------------------------------- tables, frame, title block
void table(Ctx& c, Sheet& sh, const json& j, double th) {
    P2 p = p2(j.at("at")); auto& rows = j.at("rows"); std::vector<double> w; if (j.contains("widths")) w = j["widths"].get<std::vector<double>>(); double rh = get(j, "rowh", th * 2.1); size_t per = (size_t)get(j, "split", 1000), nr = rows.size();
    auto str = [](const json& v) { return v.is_string() ? v.get<std::string>() : v.is_number_float() ? num(v.get<double>(), 3) : v.is_null() ? std::string() : v.dump(); };
    if (w.empty()) { size_t n = rows.empty() ? 0 : rows[0].size(); w.assign(n, 0); auto fit = [&](const json& r) { for (size_t i = 0; i < n && i < r.size(); i++) w[i] = std::max(w[i], textWidth(c.mono, str(r[i]), th) + 2.6); }; for (auto& r : rows) fit(r); if (j.contains("head")) fit(j["head"]); }
    double tw = 0; for (double q : w) tw += q; std::string title = gets(j, "title"); std::string al = gets(j, "align"); bool plain = get(j, "plain", false);   // align: one letter per column, l c r
    if (!title.empty()) { sh.texts.push_back({p.x, p.y + th * .9, th * 1.15, title, 0, 0, true}); }
    for (size_t s = 0; s * per < std::max<size_t>(1, nr); s++) {
        double x0 = p.x + s * (tw + get(j, "gap", 4.)), y = p.y; size_t n = std::min(per, nr - s * per), hd = j.contains("head") ? 1 : 0; clearBox(sh, x0, y - (n + hd) * rh, tw, (n + hd) * rh);
        auto row = [&](const json& r, bool head) { double x = x0; for (size_t i = 0; i < w.size(); i++) { char a = head ? 'c' : i < al.size() ? al[i] : 'l'; std::string t = i < r.size() ? str(r[i]) : ""; double h = th * (head ? .85 : 1), q = textWidth(c.mono, t, h); if (q > w[i] - 1.6) h *= (w[i] - 1.6) / q; sh.texts.push_back({a == 'c' ? x + w[i] / 2 : a == 'r' ? x + w[i] - 1.1 : x + 1.1, y - rh / 2 - h / 2, h, t, a == 'c' ? 1 : a == 'r' ? 2 : 0}); x += w[i]; } y -= rh; if (!plain || head) top(sh, x0, y, x0 + tw, y); };
        if (!plain) top(sh, x0, y, x0 + tw, y); if (hd) row(j["head"], true); for (size_t i = 0; i < n; i++) row(rows[s * per + i], false);
        double x = x0; if (!plain) for (size_t i = 0; i <= w.size(); i++) { top(sh, x, p.y, x, y); if (i < w.size()) x += w[i]; }
    }
}

void paper(Sheet& sh, const json& j) {
    std::string s = upper(gets(j, "size", "A3")); static const std::map<std::string, P2> S = {{"A4", {297, 210}}, {"A3", {420, 297}}, {"A2", {594, 420}}, {"A1", {841, 594}}, {"A0", {1189, 841}}};
    auto i = S.find(s); if (j.contains("paper")) { P2 p = p2(j["paper"]); sh.w = p.x; sh.h = p.y; } else if (i == S.end()) throw std::runtime_error("sheet size: A4 A3 A2 A1 A0"); else { sh.w = i->second.x; sh.h = i->second.y; if (s == "A4" && get(j, "portrait", false)) std::swap(sh.w, sh.h); }
    sh.wide = get(j, "wide", sh.w > 800 ? .5 : .35); sh.thin = sh.wide * .5; sh.dark = gets(j, "theme") == "dark"; sh.title = gets(j, "title", "Drawing");
}

void frameAndBlock(Ctx& c, Sheet& sh, const json& j, int no, int of, double scale, double mass) {
    if (!get(j, "frame", true)) return;
    double L = 20, M = 10, x1 = sh.w - M, y1 = sh.h - M, b = 5; box(sh, L, M, x1, y1, FRAME); box(sh, L - b, M - b, x1 + b, y1 + b, GRID);
    int nx = std::max(2, 2 * (int)std::round((x1 - L) / 100)), ny = std::max(2, 2 * (int)std::round((y1 - M) / 100)); double dx = (x1 - L) / nx, dy = (y1 - M) / ny;   // grid reference (ISO 5457)
    for (int i = 0; i < nx; i++) { double x = L + i * dx; if (i) { seg(sh, x, y1, x, y1 + b, GRID); seg(sh, x, M, x, M - b, GRID); } std::string t = std::to_string(i + 1); sh.texts.push_back({x + dx / 2, y1 + 1.25, 2.5, t, 1}); sh.texts.push_back({x + dx / 2, M - b + 1.25, 2.5, t, 1}); }
    for (int i = 0; i < ny; i++) { double y = y1 - i * dy; if (i) { seg(sh, L, y, L - b, y, GRID); seg(sh, x1, y, x1 + b, y, GRID); } std::string t(1, (char)('A' + i + (i > 7))); sh.texts.push_back({L - b / 2, y - dy / 2 - 1.25, 2.5, t, 1}); sh.texts.push_back({x1 + b / 2, y - dy / 2 - 1.25, 2.5, t, 1}); }
    for (P2 p : {P2{(L + x1) / 2, M}, P2{(L + x1) / 2, y1}}) seg(sh, p.x, p.y - 5, p.x, p.y + 5, FRAME);
    seg(sh, L - 5, (M + y1) / 2, L + 5, (M + y1) / 2, FRAME); seg(sh, x1 - 5, (M + y1) / 2, x1 + 5, (M + y1) / 2, FRAME);
    double w = 180, x = x1 - w, r = 8.5, H = 3 * r + 17; clearBox(sh, x, M, w, H); box(sh, x, M, x1, M + H, FRAME);
    auto cell = [&](double cx, double cy, double cw, double ch, const char* name, const std::string& val, double h = 2.5, bool title = false) {
        box(sh, cx, cy, cx + cw, cy + ch, GRID); sh.texts.push_back({cx + 1.2, cy + ch - 2.7, 1.5, name}); double q = textWidth(title ? c.head : c.mono, val, h); if (q > cw - 2.6) h *= (cw - 2.6) / q; sh.texts.push_back({cx + 1.2, cy + 1.5, h, val, 0, 0, title});
    };
    std::string date = timeStamp().substr(0, 10), m = gets(j, "mass"); if (m.empty() || m == "auto") m = mass > 0 ? num(mass, mass < 10 ? 3 : 1) + " kg" : "-";
    cell(x, M, 36, r, "SCALE", gets(j, "scaletext", scaleText(scale).c_str())); cell(x + 36, M, 24, r, "SHEET", gets(j, "sheetno", (std::to_string(no) + " / " + std::to_string(of)).c_str())); cell(x + 60, M, 18, r, "SIZE", upper(gets(j, "size", "A3"))); cell(x + 78, M, 34, r, "DATE", gets(j, "date", date.c_str())); cell(x + 112, M, 18, r, "REV", gets(j, "rev", "A")); cell(x + 130, M, 50, r, "DRAWING NUMBER", gets(j, "number", "-"), 3);
    cell(x, M + r, 78, r, "MATERIAL", gets(j, "material", "-")); cell(x + 78, M + r, 34, r, "MASS", m); cell(x + 112, M + r, 68, r, "GENERAL TOLERANCES", gets(j, "tolerance", "ISO 2768 - mK"));
    cell(x, M + 2 * r, 60, r, "DRAWN", gets(j, "author", "13STUDIO")); cell(x + 60, M + 2 * r, 52, r, "SURFACE, EDGES", gets(j, "finish", "Ra 3.2, break edges 0.3")); cell(x + 112, M + 2 * r, 68, r, "UNITS, PROJECTION", gets(j, "units", "mm"));
    cell(x, M + 3 * r, 60, 17, "COMPANY", gets(j, "company", "13STUDIO"), 4.2, true); cell(x + 60, M + 3 * r, 120, 17, "TITLE", sh.title, 4.2, true); if (j.contains("subtitle")) sh.texts.push_back({x + 61.2, M + 3 * r + 8.2, 2.5, gets(j, "subtitle")});
    // projection symbol: cone seen from the side and from the end
    bool first = gets(j, "projection", "third") == "first"; double cx = x1 - 22, cy = M + 2 * r + r / 2, a = 2.1, e = 1.05, k = 3.2; double ex = first ? cx + 9 : cx - 1, sx = first ? cx - 1 : cx + 9;
    sh.over.push_back(arcLine(ex, cy, a, VISIBLE)); sh.over.push_back(arcLine(ex, cy, e, VISIBLE)); double l = first ? a : e, q = first ? e : a;
    for (auto s : {std::array<double, 4>{-k, -l, -k, l}, {k, -q, k, q}, {-k, l, k, q}, {-k, -l, k, -q}}) sh.over.push_back({{{sx + s[0], cy + s[1]}, {sx + s[2], cy + s[3]}}, VISIBLE});
    seg(sh, ex - a - 1, cy, ex + a + 1, cy, CENTER); seg(sh, ex, cy - a - 1, ex, cy + a + 1, CENTER); seg(sh, sx - k - 1, cy, sx + k + 1, cy, CENTER);
}
