// part of struct Notes (SheetNotes.inl): automatic places for numbers and labels, so that a drawing stays easy to read:
// no leader crosses another one, nothing covers a number, a text or a dimension.
//   layout "on"      the number sits on its part; a small part gets a short leader to the nearest free place
//   layout "radial"  the leader runs outward from the middle of the view and ends just outside the parts
struct Spot { P2 p; double clear; };
struct Lab { std::string n; std::vector<Spot> spot; double w = 0; P2 p, q; bool lead = false, dot = true; double cost = 1e9; };   // w: width of the text, 0 = number in a circle
int px(double X, double Y) const { int x = (int)std::floor((X - v.ox) * v.res), y = (int)std::floor((Y - v.oy) * v.res); return x < 0 || y < 0 || x >= v.W || y >= v.H ? -1 : v.id2[(size_t)y * v.W + x]; }
static double segDist(P2 a, P2 b, P2 c) { double dx = b.x - a.x, dy = b.y - a.y, l = dx * dx + dy * dy, t = l > 0 ? std::max(0., std::min(1., ((c.x - a.x) * dx + (c.y - a.y) * dy) / l)) : 0; return std::hypot(a.x + t * dx - c.x, a.y + t * dy - c.y); }
static bool crossing(P2 a, P2 b, P2 c, P2 d) { auto o = [](P2 p, P2 q, P2 r) { return (q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x); }; return o(a, b, c) * o(a, b, d) < 0 && o(c, d, a) * o(c, d, b) < 0; }
struct Box { double x0, y0, x1, y1; };
static bool hit(const Box& a, const Box& b) { return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1; }
static bool through(P2 a, P2 b, const Box& k) { if (std::max(a.x, b.x) < k.x0 || std::min(a.x, b.x) > k.x1 || std::max(a.y, b.y) < k.y0 || std::min(a.y, b.y) > k.y1) return false; for (int i = 0; i <= 24; i++) { double t = i / 24., x = a.x + (b.x - a.x) * t, y = a.y + (b.y - a.y) * t; if (x > k.x0 && x < k.x1 && y > k.y0 && y < k.y1) return true; } return false; }

std::vector<Spot> spots(const std::set<int>& S, double r, size_t most) const {   // points inside the visible part, widest places first
    std::vector<Spot> a, o; int st = std::max(1, (int)(v.res * .7)), R = (int)(v.res * r * 1.5) + 1; auto in = [&](int x, int y) { return x >= 0 && y >= 0 && x < v.W && y < v.H && S.count(v.id2[(size_t)y * v.W + x]) > 0; };
    for (int y = 0; y < v.H; y += st) for (int x = 0; x < v.W; x += st) {
        if (!in(x, y)) continue; int m = R; for (int k = 0; k < 8 && m > 0; k++) { double cx = std::cos(k * PI / 4), cy = std::sin(k * PI / 4); int i = 1; while (i < m && in(x + (int)std::lround(cx * i), y + (int)std::lround(cy * i))) i++; m = std::min(m, i); }
        a.push_back({{v.ox + (x + .5) / v.res, v.oy + (y + .5) / v.res}, m / v.res});
    }
    std::stable_sort(a.begin(), a.end(), [](const Spot& p, const Spot& q) { return p.clear > q.clear; });
    for (double gap : {r * 1.6, r * .5}) { for (auto& p : a) { if (o.size() >= most) break; bool ok = true; for (auto& q : o) if (dist(p.p, q.p) < gap) { ok = false; break; } if (ok) o.push_back(p); } if (o.size() > most / 2) break; }
    return o;
}
Box boxOf(const Lab& t, P2 q, bool right, double r) const { if (t.w <= 0) return {q.x - r, q.y - r, q.x + r, q.y + r}; double w = t.w + 1.5; return {right ? q.x : q.x - w, q.y - .6, right ? q.x + w : q.x, q.y + th + 1.6}; }
void place(const json& j, bool labels) {
    const json& list = j.is_object() ? j.at("items") : j; json o = j.is_object() ? j : json::object(); bool radial = labels || gets(o, "layout") == "radial"; double r = get(o, "r", th * 1.2), away = get(o, "margin", 5.); std::vector<Lab> L;
    for (auto& b : list) {
        Lab t; if (labels) { t.n = b.at("text").get<std::string>(); t.w = W(t.n, th); } else t.n = b.at("n").is_string() ? b["n"].get<std::string>() : std::to_string(b["n"].get<int>());
        if (b.contains("p")) t.spot.push_back({v.proj(v3(b["p"])), r * 1.5});
        else { std::set<int> S; for (int i : v.body) if (listed(b, "body", (*c.bodies)[i].name)) S.insert(i); t.spot = spots(S, r, radial ? 90 : 60); }
        t.dot = get(b, "dot", true);
        if (t.spot.empty()) { c.warn.push_back("view " + v.id + ": " + t.n + " has no visible part (" + b.value("body", json()).dump() + ")"); continue; }
        L.push_back(t);
    }
    if (L.empty()) return;
    std::vector<Box> busy; for (auto& t : sh.texts) { double w = textWidth(t.title ? c.head : c.mono, t.s, t.h), a = std::abs(t.rot) > .8; double x = t.x - (a ? t.h : t.anchor == 1 ? w / 2 : t.anchor == 2 ? w : 0), y = t.y - (a ? (t.anchor == 1 ? w / 2 : 0) : 0); busy.push_back({x - .8, y - .8, x + (a ? t.h * 1.4 : w) + .8, y + (a ? w : t.h) + .8}); }
    std::vector<std::pair<P2, P2>> dimLine; for (auto& l : sh.lines) if (l.layer == DIM && l.p.size() == 2) dimLine.push_back({l.p[0], l.p[1]});
    double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9; for (int y = 0; y < v.H; y += 4) for (int x = 0; x < v.W; x += 4) if (v.id2[(size_t)y * v.W + x] >= 0) { double X = v.ox + x / v.res, Y = v.oy + y / v.res; x0 = std::min(x0, X); x1 = std::max(x1, X); y0 = std::min(y0, Y); y1 = std::max(y1, Y); }
    P2 mid{(x0 + x1) / 2, (y0 + y1) / 2}; if (o.contains("centre")) mid = v.proj(v3(o["centre"])); double reach = std::hypot(x1 - x0, y1 - y0);
    struct Opt { P2 p, q; bool lead, right; double cost; Box b; }; std::vector<std::vector<Opt>> O(L.size());
    for (size_t i = 0; i < L.size(); i++) {
        auto& t = L[i]; auto add = [&](P2 p, P2 q, bool lead, bool right, double cost) {
            Box b = boxOf(t, q, right, r); if (!sh.loose && (b.x0 < 21 || b.y0 < 11 || b.x1 > sh.w - 11 || b.y1 > sh.h - 11)) return;
            for (auto& k : busy) if (hit(b, k)) cost += 60; else if (lead && through(p, q, k)) cost += 60;
            for (auto& d : dimLine) { if (t.w <= 0 ? segDist(d.first, d.second, q) < r + .3 : through(d.first, d.second, b)) cost += 25; else if (lead && crossing(p, q, d.first, d.second)) cost += 12; }
            O[i].push_back({p, q, lead, right, cost, b}); };
        if (!radial) for (auto& s : t.spot) {
            if (s.clear >= r * .72) { add(s.p, s.p, false, true, 3 * std::max(0., 1.15 - s.clear / r)); if (s.clear >= r * 1.2) continue; }
            for (int a = 0; a < 24; a++) for (double d : {1.6, 3., 5., 8., 12., 17., 24., 34.}) {
                double A = a * PI / 12; P2 q{s.p.x + (r + d) * std::cos(A), s.p.y + (r + d) * std::sin(A)}; std::set<int> under; int cut = 0, last = -2; for (int k = 0; k < 12; k++) { int z = px(q.x + r * .8 * std::cos(k * PI / 6), q.y + r * .8 * std::sin(k * PI / 6)); if (last != -2 && z != last) cut++; last = z; under.insert(z); }
                int over = 0; for (double g = 1; g < d; g += 1) { int z = px(s.p.x + g * std::cos(A), s.p.y + g * std::sin(A)), y = px(s.p.x + (g + 1) * std::cos(A), s.p.y + (g + 1) * std::sin(A)); over += z != y; }
                add(s.p, q, true, true, 3.5 + .28 * d + .5 * cut + .25 * over + (under.size() == 1 && *under.begin() < 0 ? -.8 : 0) + .6 * std::max(0., 1 - s.clear / 1.2));
            }
        } else for (auto& s : t.spot) {
            auto full = [&](double X, double Y) { return v.round ? std::hypot(X - v.cc.x, Y - v.cc.y) < v.cr : px(X, Y) >= 0; };   // a detail: the whole circle
            double base = std::atan2(s.p.y - mid.y, (s.p.x - mid.x) * (y1 - y0) / std::max(1., x1 - x0));
            for (int a = -6; a <= 6; a++) {
                double A = base + a * PI / 24, cx = std::cos(A), cy = std::sin(A), in = 0; bool right = cx >= 0; for (double g = 0; g < reach; g += 1) if (full(s.p.x + g * cx, s.p.y + g * cy)) in = g;
                for (double d : {1., 1.6, 2.6, 4., 6., 9.}) {
                    double l = in + away * d; P2 q{s.p.x + l * cx, s.p.y + l * cy}; Box b = boxOf(t, q, right, r); double body = 0; for (double x = b.x0 - 1; x <= b.x1 + 1; x += 1.5) for (double y : {b.y0 - 1, (b.y0 + b.y1) / 2, b.y1 + 1}) if (full(x, y)) body = 40;
                    add(s.p, q, true, right, body + .22 * in + .08 * l + .25 * std::abs(a) + 2. * std::max(0., 1 - s.clear / 2.5));
                }
            }
        }
        std::stable_sort(O[i].begin(), O[i].end(), [](const Opt& a, const Opt& b) { return a.cost < b.cost; }); if (O[i].size() > 6000) O[i].resize(6000);
    }
    std::vector<int> at(L.size(), -1); auto clash = [&](const Opt& a, const Opt& b, bool round) {
        double k = 0; if (round ? dist(a.q, b.q) < 2 * r + .7 : hit({a.b.x0 - 1, a.b.y0 - 1.2, a.b.x1 + 1, a.b.y1 + 1.2}, b.b)) k += 100;
        if (a.lead && b.lead && (crossing(a.p, a.q, b.p, b.q) || segDist(a.p, a.q, b.p) < .8 || segDist(b.p, b.q, a.p) < .8)) k += 100;
        if (round) { if (a.lead && segDist(a.p, a.q, b.q) < r + .5) k += 100; if (b.lead && segDist(b.p, b.q, a.q) < r + .5) k += 100; }
        else { if (through(a.p, a.q, b.b)) k += 100; if (through(b.p, b.q, a.b)) k += 100; }
        return k; };
    std::vector<int> ord(L.size()); for (size_t i = 0; i < ord.size(); i++) ord[i] = (int)i; std::stable_sort(ord.begin(), ord.end(), [&](int a, int b) { return (O[a].empty() ? 0 : O[a][0].cost) > (O[b].empty() ? 0 : O[b][0].cost); });
    for (int turn = 0; turn < 8; turn++) {
        bool moved = false; for (int i : ord) { double best = 1e18; int w = -1; for (size_t k = 0; k < O[i].size(); k++) { if (O[i][k].cost >= best) break; double q = O[i][k].cost; for (size_t m = 0; m < L.size() && q < best; m++) if ((int)m != i && at[m] >= 0) q += clash(O[i][k], O[m][at[m]], L[i].w <= 0); if (q < best) { best = q; w = (int)k; } } if (w != at[i]) { at[i] = w; moved = true; } L[i].cost = best; }
        if (!moved) break;
    }
    for (size_t i = 0; i < L.size(); i++) {
        auto& t = L[i]; if (at[i] < 0) { c.warn.push_back("view " + v.id + ": no place for " + t.n); continue; } const Opt& k = O[i][at[i]]; if (t.cost > 90) c.warn.push_back("view " + v.id + ": " + t.n + " could not be placed freely, give the view more room");
        if (t.w > 0) { leader(k.p, k.q, t.w + 1, t.dot); text(k.q.x + (k.right ? .5 : -.5), k.q.y + .9, th, t.n, k.right ? 0 : 2); }
        else { double l = dist(k.p, k.q); if (k.lead && l > r) leader(k.p, {k.q.x + (k.p.x - k.q.x) / l * r, k.q.y + (k.p.y - k.q.y) / l * r}, 0, true); Fill f; f.ink = false; for (int a = 0; a < 40; a++) f.p.push_back({k.q.x + r * std::cos(a * PI / 20), k.q.y + r * std::sin(a * PI / 20)}); sh.fills.push_back(f); sh.over.push_back(arcLine(k.q.x, k.q.y, r, DIM)); text(k.q.x, k.q.y - th / 2, th, t.n, 1); }
        v.lo = {std::min(v.lo.x, k.b.x0), std::min(v.lo.y, k.b.y0)}; v.hi = {std::max(v.hi.x, k.b.x1), std::max(v.hi.y, k.b.y1)};
    }
}
