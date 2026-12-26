// part of Sheet.cpp: even margins. Every view, table and text is a block (its drawing, dimensions, labels and caption together). "arrange" says
// which blocks stand side by side and which under each other; the free space is then shared out, so all gaps and margins of one row or column are equal.
//   "arrange": [["front", "A", "det"], ["iso", "table1", "title"]]        rows from the top, inside a row from the left, deeper lists change direction again
//   {"rows": [...]}, {"cols": [...], "axis": true} (views on one height: their "ref" points line up), {"group": [...]} (keeps its places relative to each other)
//   {"hang": "A", "to": "left"} in a list of rows: {"rows": [...], "align": "left"}: all start on one line. A hanging block keeps its height in the list, but may reach out of the column into an empty corner beside it
struct Block { std::string id; Sheet s; P2 lo{1e300, 1e300}, hi{-1e300, -1e300}, at; };
const double TITLE_W = 180, TITLE_H = 42.5;

void extent(const Ctx& c, const Sheet& s, P2& lo, P2& hi, const std::array<size_t, 5>& from = {}) {
    auto add = [&](double x, double y) { lo = {std::min(lo.x, x), std::min(lo.y, y)}; hi = {std::max(hi.x, x), std::max(hi.y, y)}; };
    for (size_t i = from[0]; i < s.lines.size(); i++) for (auto& p : s.lines[i].p) add(p.x, p.y);
    for (size_t i = from[1]; i < s.over.size(); i++) for (auto& p : s.over[i].p) add(p.x, p.y);
    for (size_t i = from[2]; i < s.fills.size(); i++) if (s.fills[i].ink) for (auto& p : s.fills[i].p) add(p.x, p.y);
    for (size_t i = from[3]; i < s.images.size(); i++) { auto& m = s.images[i]; (void)m; }   // the outlines bound a shaded view, its picture may carry an empty rim
    for (size_t i = from[4]; i < s.texts.size(); i++) {
        auto& t = s.texts[i]; double w = textWidth(t.title ? c.head : c.mono, t.s, t.h), a = t.anchor == 1 ? -w / 2 : t.anchor == 2 ? -w : 0, cs = std::cos(t.rot), sn = std::sin(t.rot);
        for (double u : {a, a + w}) for (double q : {0., t.h}) add(t.x + u * cs - q * sn, t.y + u * sn + q * cs);
    }
}
std::array<size_t, 5> mark(const Sheet& s) { return {s.lines.size(), s.over.size(), s.fills.size(), s.images.size(), s.texts.size()}; }

void put(Sheet& to, Sheet& b, double dx, double dy) {
    auto mv = [&](std::vector<P2>& p) { for (auto& q : p) { q.x += dx; q.y += dy; } };
    for (auto& q : b.lines) { mv(q.p); to.lines.push_back(std::move(q)); } for (auto& q : b.over) { mv(q.p); to.over.push_back(std::move(q)); } for (auto& q : b.fills) { mv(q.p); to.fills.push_back(std::move(q)); }
    for (auto& q : b.images) { q.x += dx; q.y += dy; to.images.push_back(std::move(q)); } for (auto& q : b.texts) { q.x += dx; q.y += dy; to.texts.push_back(std::move(q)); }
    for (auto q : b.leads) to.leads.push_back({{q.first.x + dx, q.first.y + dy}, {q.second.x + dx, q.second.y + dy}});
}

struct Arrange {
    struct Node { char kind = 'l'; bool axis = false, flush = false; int hang = 0; std::vector<Node> k; std::vector<Block*> b; double w = 0, h = 0, up = 0; };   // kind: rows, cols, leaf, title
    std::vector<Block>& B; double m, W = 0, least = 1e300; std::set<std::string> used; std::set<Block*> hung; std::vector<std::string> tight; json balance;
    Arrange(std::vector<Block>& b, double margin) : B(b), m(margin) {}
    Block* find(const std::string& n) { for (auto& b : B) if (b.id == n) { if (!used.insert(n).second) throw std::runtime_error("arrange: " + n + " stands twice"); return &b; } throw std::runtime_error("arrange: no block " + n); }
    static P2 low(const Node& n) { P2 p{1e300, 1e300}; for (auto b : n.b) p = {std::min(p.x, b->lo.x), std::min(p.y, b->lo.y)}; return p; }
    Node parse(const json& j, bool rows) {
        Node n;
        if (j.is_string()) { std::string s = j; if (s == "title") { n.kind = 't'; n.w = TITLE_W - m; n.h = std::max(0., TITLE_H - m); return n; } n.b.push_back(find(s)); }
        else if (j.is_object() && j.contains("hang")) { n.b.push_back(find(j["hang"])); n.hang = get(j, "to", std::string("left")) == "right" ? 1 : -1; hung.insert(n.b[0]); }
        else if (j.is_object() && j.contains("group")) for (auto& q : j["group"]) n.b.push_back(find(q));
        else {
            const json* l = &j; if (j.is_object()) { rows = j.contains("rows"); l = &(rows ? j["rows"] : j.at("cols")); n.axis = get(j, "axis", false); n.flush = get(j, "align", std::string()) == "left"; }
            n.kind = rows ? 'r' : 'c'; for (auto& q : *l) n.k.push_back(parse(q, !rows)); if (n.k.empty()) throw std::runtime_error("arrange: an empty list");
            for (size_t i = 0; i + 1 < n.k.size(); i++) if (n.k[i].kind == 't') throw std::runtime_error("arrange: \"title\" stands last, it keeps the corner");
        }
        if (n.kind == 'l') { P2 a = low(n), h{-1e300, -1e300}; for (auto b : n.b) h = {std::max(h.x, b->hi.x), std::max(h.y, b->hi.y)}; n.w = std::max(0., h.x - a.x); n.h = std::max(0., h.y - a.y); n.up = h.y - n.b[0]->at.y; return n; }
        double up = 0, dn = 0; for (auto& q : n.k) { if (rows) { n.h += q.h; if (!q.hang) n.w = std::max(n.w, q.w); } else { n.w += q.w; n.h = std::max(n.h, q.h); } if (q.kind == 'l') { up = std::max(up, q.up); dn = std::max(dn, q.h - q.up); } }
        (rows ? n.h : n.w) += m * (n.k.size() - 1); if (n.axis && !rows) { n.h = std::max(n.h, up + dn); n.up = up; } return n;
    }
    void move(Node& n, double x, double y) { P2 a = low(n); for (auto b : n.b) b->at = {x - a.x, y - a.y}; }        // from here on "at" is the way to go
    void place(Node& n, double x0, double y0, double x1, double y1, bool ex, bool ey) {   // ex, ey: this side still needs its margin to the frame
        if (n.kind == 't') return; if (n.kind == 'l' && n.hang) { move(n, n.hang < 0 ? x1 - n.w : x0, (y0 + y1 - n.h) / 2); return; } if (n.kind == 'l') { least = std::min({least, ex ? (x1 - x0 - n.w) / 2 : 1e300, ey ? (y1 - y0 - n.h) / 2 : 1e300}); move(n, (x0 + x1 - n.w) / 2, (y0 + y1 - n.h) / 2); return; }
        bool rows = n.kind == 'r', e = rows ? ey : ex; size_t c = n.k.size(); if (n.k.back().kind == 't') { c--; if (rows) y0 = 10 + TITLE_H; else x1 = W - 10 - TITLE_W; e = true; }                   // always a margin to the title block
        if (!c) return; double s = 0; for (size_t i = 0; i < c; i++) s += rows ? n.k[i].h : n.k[i].w; double room = (rows ? y1 - y0 : x1 - x0) - s, g = e ? room / (c + 1) : c > 1 ? room / (c - 1) : room / 2, p = e || c == 1 ? g : 0;
        if (e || c > 1) least = std::min(least, g); double mid = n.axis && !rows ? (y0 + y1 + n.h) / 2 - n.up : 0;
        for (size_t i = 0; i < c; i++) {
            Node& q = n.k[i]; if (rows && n.flush && q.kind == 'l' && !q.hang) { double l = (x0 + x1 - n.w) / 2; if (ex) least = std::min(least, (x1 - x0 - n.w) / 2); move(q, l, y1 - p - q.h); p += q.h + g; continue; } if (rows) { place(q, x0, y1 - p - q.h, x1, y1 - p, ex, false); p += q.h + g; continue; }
            if (n.axis && q.kind == 'l') { move(q, x0 + p, mid + q.up - q.h); if (ey) least = std::min({least, mid + q.up - q.h - y0, y1 - mid - q.up}); } else place(q, x0 + p, y0, x0 + p + q.w, y1, false, ey);
            p += q.w + g;
        }
    }
    // Is the sheet balanced? Every block weighs as much as the area its outline spans. "offset" is the way from the middle of the frame to the centre of that
    // weight in per cent of the frame, "empty" the side of the largest empty square in per cent of the height of the frame.
    void judge(const Sheet& to) {
        const double q = 2; int nx = (int)((to.w - 30) / q), ny = (int)((to.h - 20) / q); if (nx < 4 || ny < 4) return; std::vector<char> full(nx * ny, 0);
        auto box = [&](double x0, double y0, double x1, double y1) { for (int j = std::max(0, (int)((y0 - 10) / q)); j < std::min(ny, (int)std::ceil((y1 - 10) / q)); j++) for (int i = std::max(0, (int)((x0 - 20) / q)); i < std::min(nx, (int)std::ceil((x1 - 20) / q)); i++) full[j * nx + i] = 1; };
        std::vector<std::vector<P2>> pts(B.size());
        for (size_t k = 0; k < B.size(); k++) {
            auto& b = B[k]; auto& P = pts[k]; auto seg = [&](const std::vector<P2>& p) { for (size_t i = 0; i < p.size(); i++) { P2 a = p[i ? i - 1 : 0], e = p[i]; int c = std::max(1, (int)(std::hypot(e.x - a.x, e.y - a.y) / 2)); for (int t = 0; t <= c; t++) P.push_back({a.x + (e.x - a.x) * t / c + b.at.x, a.y + (e.y - a.y) * t / c + b.at.y}); } };
            for (auto& l : b.s.lines) seg(l.p); for (auto& l : b.s.over) seg(l.p); for (auto& t : b.s.texts) { double w = t.s.size() * t.h * .6, a = t.anchor == 1 ? -w / 2 : t.anchor == 2 ? -w : 0; if (t.rot == 0) seg({{t.x + a, t.y}, {t.x + a + w, t.y}, {t.x + a + w, t.y + t.h}}); }
            std::vector<P2> h = P; std::sort(h.begin(), h.end(), [](const P2& a, const P2& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); }); if (h.size() < 3) continue;   // convex outline
            std::vector<P2> o(2 * h.size()); size_t m = 0; auto cr = [](const P2& a, const P2& b, const P2& c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); };
            for (size_t i = 0; i < h.size(); i++) { while (m >= 2 && cr(o[m - 2], o[m - 1], h[i]) <= 0) m--; o[m++] = h[i]; } for (size_t i = h.size() - 1, t = m + 1; i-- > 0;) { while (m >= t && cr(o[m - 2], o[m - 1], h[i]) <= 0) m--; o[m++] = h[i]; } o.resize(m);
            for (int j = 0; j < ny; j++) { double y = 10 + (j + .5) * q, a = 1e300, e = -1e300; for (size_t i = 0; i + 1 < o.size(); i++) if ((o[i].y <= y) != (o[i + 1].y <= y)) { double x = o[i].x + (o[i + 1].x - o[i].x) * (y - o[i].y) / (o[i + 1].y - o[i].y); a = std::min(a, x); e = std::max(e, x); } if (e > a) box(a, y - .4 * q, e, y + .4 * q); }
        }
        box(to.w - 10 - TITLE_W, 10, to.w - 10, 10 + TITLE_H); double sx = 0, sy = 0, n = 0; std::vector<int> d(nx * ny, 0); int big = 0, bi = 0, bj = 0;
        for (int j = 0; j < ny; j++) for (int i = 0; i < nx; i++) { int k = j * nx + i; if (full[k]) { sx += i + .5; sy += j + .5; n++; } else { d[k] = i && j ? 1 + std::min({d[k - 1], d[k - nx], d[k - nx - 1]}) : 1; if (d[k] > big) big = d[k], bi = i, bj = j; } }
        if (n) balance = {{"offset", {std::round(1000 * (sx / n / nx - .5)) / 10, std::round(1000 * (sy / n / ny - .5)) / 10}}, {"empty", std::round(100. * big / ny)}, {"at", {20 + (bi + 1 - big / 2.) * q, 10 + (bj + 1 - big / 2.) * q}}};
        for (size_t k = 0; k < B.size(); k++) if (hung.count(&B[k])) {                     // a hanging block reaches over the column beside it: keep the margin to what stands there
            auto& b = B[k]; double x0 = b.lo.x + b.at.x, x1 = b.hi.x + b.at.x, y0 = b.lo.y + b.at.y, y1 = b.hi.y + b.at.y;
            for (size_t i = 0; i < B.size(); i++) if (i != k) { double g = 1e300; for (auto& p : pts[i]) g = std::min(g, std::hypot(std::max({0., x0 - p.x, p.x - x1}), std::max({0., y0 - p.y, p.y - y1}))); if (g < m - .05) tight.push_back(b.id + " comes as near as " + strf("%.1f", g) + " mm to " + B[i].id); }
        }
    }
    void run(const json& j, Sheet& to) {
        W = to.w; Node n = parse(j, true); for (auto& b : B) if (!used.count(b.id)) throw std::runtime_error("arrange: " + b.id + " has no place"); place(n, 20, 10, to.w - 10, to.h - 10, true, true);
        judge(to);
        for (auto& b : B) { double dx = b.at.x, dy = b.at.y; put(to, b.s, dx, dy); b.lo = {b.lo.x + dx, b.lo.y + dy}; b.hi = {b.hi.x + dx, b.hi.y + dy}; b.at = {dx, dy}; }
    }
};
