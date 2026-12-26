// part of Sheet.cpp: PDF (vector, fonts and pictures inside, all sheets in one file), SVG, DXF R12
struct Pen { double w; const char* dash; double g; };   // line width mm, dash pattern mm, grey 0..1 (light theme)
Pen pen(const Sheet& s, int layer) {
    switch (layer) {
    case VISIBLE: return {s.wide, "", 0}; case HIDDEN: return {s.thin, "2.4 0.9", 0}; case TANGENT: return {s.thin * .7, "", .45}; case HATCH: return {s.thin * .72, "", .12};
    case CENTER: return {s.thin, "7 0.9 0.4 0.9", .15}; case FRAME: return {.7, "", 0}; case GRID: return {.18, "", .2}; case CUT: return {s.wide * 2, "", 0}; default: return {s.thin, "", 0};
    }
}
double ink(const Sheet& s, double g) { return s.dark ? .93 - g * .55 : g; }
double paperGrey(const Sheet& s) { return s.dark ? 9. / 255 : 1; }

std::string deflate(const std::string& d) { int n = 0; unsigned char* z = stbi_zlib_compress((unsigned char*)d.data(), (int)d.size(), &n, 8); std::string o((char*)z, n); free(z); return o; }

std::string toPdf(const std::vector<Sheet>& S, const Ctx& c) {
    const double K = 72 / 25.4; std::vector<std::string> obj(2); auto add = [&](const std::string& s) { obj.push_back(s); return (int)obj.size(); };
    auto stream = [&](const std::string& dict, const std::string& data) { std::string z = deflate(data); return add("<< " + dict + strf(" /Filter /FlateDecode /Length %zu >>\nstream\n", z.size()) + z + "\nendstream"); };
    auto font = [&](const Font& f, const char* base) {
        if (!f.ok()) return add(strf("<< /Type /Font /Subtype /Type1 /BaseFont /%s /Encoding /WinAnsiEncoding >>", base));
        double k = 1000. / f.upm; int file = stream(strf("/Length1 %zu", f.data.size()), f.data);
        int desc = add(strf("<< /Type /FontDescriptor /FontName /%s /Flags 32 /FontBBox [%.0f %.0f %.0f %.0f] /ItalicAngle 0 /Ascent %.0f /Descent %.0f /CapHeight %.0f /StemV 80 /FontFile2 %d 0 R >>", f.name.c_str(), f.bb[0] * k, f.bb[1] * k, f.bb[2] * k, f.bb[3] * k, f.asc * k, f.desc * k, f.cap * k, file));
        std::string w; for (int i = 32; i < 256; i++) w += strf("%.0f ", f.width(fromAnsi(i)) * 1000);
        return add(strf("<< /Type /Font /Subtype /TrueType /BaseFont /%s /FirstChar 32 /LastChar 255 /Encoding /WinAnsiEncoding /FontDescriptor %d 0 R /Widths [", f.name.c_str(), desc) + w + "] >>");
    };
    int F1 = font(c.mono, "Helvetica"), F2 = font(c.head, "Helvetica-Bold"); std::string kids;
    for (auto& s : S) {
        std::string o = "1 J 1 j\n", xo; if (s.dark) o += strf("%.3f g 0 0 %.2f %.2f re f\n", paperGrey(s), s.w * K, s.h * K);
        for (size_t i = 0; i < s.images.size(); i++) { auto& m = s.images[i]; std::string jp; stbi_write_jpg_to_func([](void* c, void* d, int n) { ((std::string*)c)->append((char*)d, n); }, &jp, m.pw, m.ph, 3, m.rgb.data(), 93); int id = add(strf("<< /Type /XObject /Subtype /Image /Width %d /Height %d /ColorSpace /DeviceRGB /BitsPerComponent 8 /Interpolate true /Filter /DCTDecode /Length %zu >>\nstream\n", m.pw, m.ph, jp.size()) + jp + "\nendstream"); xo += strf("/I%zu %d 0 R ", i, id); o += strf("q %.3f 0 0 %.3f %.3f %.3f cm /I%zu Do Q\n", m.w * K, m.h * K, m.x * K, m.y * K, i); }
        auto strokes = [&](const std::vector<Line>& L) { for (int l : {HATCH, TANGENT, HIDDEN, VISIBLE, CENTER, DIM, GRID, CUT, FRAME}) { bool on = false; for (auto& q : L) { if (q.layer != l || q.p.size() < 2) continue; if (!on) { on = true; Pen p = pen(s, l); std::string d; for (auto& t : split(p.dash, ' ')) if (!t.empty()) d += strf("%.2f ", atof(t.c_str()) * K); o += strf("%.3f w [%s] 0 d %.3f G\n", p.w * K, d.c_str(), ink(s, p.g)); } for (size_t i = 0; i < q.p.size(); i++) o += strf("%.3f %.3f %s\n", q.p[i].x * K, q.p[i].y * K, i ? "l" : "m"); o += "S\n"; } } };
        strokes(s.lines);
        for (bool k : {false, true}) { o += strf("%.3f g\n", k ? ink(s, 0) : paperGrey(s)); for (auto& f : s.fills) if (f.ink == k) { for (size_t i = 0; i < f.p.size(); i++) o += strf("%.3f %.3f %s\n", f.p[i].x * K, f.p[i].y * K, i ? "l" : "m"); o += "f\n"; } }
        strokes(s.over); o += strf("%.3f g\n", ink(s, 0));
        for (auto& t : s.texts) {
            const Font& f = t.title ? c.head : c.mono; std::string e; for (int ch : utf8(t.s)) { int a = winAnsi(ch); if (a == '(' || a == ')' || a == '\\') e += '\\'; e += (char)a; }
            double w = t.anchor ? textWidth(f, t.s, t.h) * (t.anchor == 1 ? .5 : 1) : 0, cs = std::cos(t.rot), sn = std::sin(t.rot); o += strf("BT /%s %.3f Tf %.5f %.5f %.5f %.5f %.3f %.3f Tm (", t.title ? "F2" : "F1", f.size(t.h) * K, cs, sn, -sn, cs, (t.x - w * cs) * K, (t.y - w * sn) * K) + e + ") Tj ET\n";
        }
        int ct = stream("", o), pg = add(strf("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.2f %.2f] /Contents %d 0 R /Resources << /Font << /F1 %d 0 R /F2 %d 0 R >> /XObject << %s>> >> >>", s.w * K, s.h * K, ct, F1, F2, xo.c_str())); kids += strf("%d 0 R ", pg);
    }
    int info = add("<< /Producer (4D CASE " C4D_VERSION " - 13STUDIO) >>"); obj[0] = "<< /Type /Catalog /Pages 2 0 R >>"; obj[1] = "<< /Type /Pages /Kids [" + kids + strf("] /Count %zu >>", S.size());
    std::string out = "%PDF-1.5\n%\xE2\xE3\xCF\xD3\n"; std::vector<size_t> off; for (size_t i = 0; i < obj.size(); i++) { off.push_back(out.size()); out += strf("%zu 0 obj\n", i + 1) + obj[i] + "\nendobj\n"; }
    size_t x = out.size(); out += strf("xref\n0 %zu\n0000000000 65535 f \n", obj.size() + 1); for (size_t o : off) out += strf("%010zu 00000 n \n", o);
    return out + strf("trailer\n<< /Size %zu /Root 1 0 R /Info %d 0 R >>\nstartxref\n%zu\n%%%%EOF\n", obj.size() + 1, info, x);
}

std::string base64(const unsigned char* d, size_t n) { static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; std::string o; o.reserve(n * 4 / 3 + 4); for (size_t i = 0; i < n; i += 3) { unsigned v = d[i] << 16 | (i + 1 < n ? d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0); o += T[v >> 18]; o += T[(v >> 12) & 63]; o += i + 1 < n ? T[(v >> 6) & 63] : '='; o += i + 2 < n ? T[v & 63] : '='; } return o; }
std::string xml(const std::string& s) { std::string o; for (char ch : s) { if (ch == '<') o += "&lt;"; else if (ch == '>') o += "&gt;"; else if (ch == '&') o += "&amp;"; else if (ch == '"') o += "&quot;"; else o += ch; } return o; }

std::string toSvg(const Sheet& s, const Ctx& c) {
    auto grey = [](double g) { int v = (int)std::lround(std::max(0., std::min(1., g)) * 255); return strf("#%02x%02x%02x", v, v, v); };
    std::string o = strf("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%.0fmm\" height=\"%.0fmm\" viewBox=\"0 0 %.0f %.0f\">\n<style>", s.w, s.h, s.w, s.h);
    for (auto f : {&c.mono, &c.head}) if (f->ok()) o += "@font-face{font-family:'" + f->name + "';src:url(data:font/ttf;base64," + base64((const unsigned char*)f->data.data(), f->data.size()) + ")}";
    o += "path{fill:none;stroke-linecap:round;stroke-linejoin:round}text{white-space:pre}</style>\n" + strf("<rect width=\"%.0f\" height=\"%.0f\" fill=\"%s\"/>\n", s.w, s.h, grey(paperGrey(s)).c_str());
    for (auto& m : s.images) { int n = 0; unsigned char* p = stbi_write_png_to_mem(m.rgb.data(), m.pw * 3, m.pw, m.ph, 3, &n); o += strf("<image x=\"%.3f\" y=\"%.3f\" width=\"%.3f\" height=\"%.3f\" preserveAspectRatio=\"none\" href=\"data:image/png;base64,", m.x, s.h - m.y - m.h, m.w, m.h) + base64(p, n) + "\"/>\n"; free(p); }
    auto strokes = [&](const std::vector<Line>& L) { for (int l : {HATCH, TANGENT, HIDDEN, VISIBLE, CENTER, DIM, GRID, CUT, FRAME}) { std::string d; for (auto& q : L) if (q.layer == l && q.p.size() > 1) for (size_t i = 0; i < q.p.size(); i++) d += strf("%s%.3f %.3f", i ? "L" : "M", q.p[i].x, s.h - q.p[i].y); if (d.empty()) continue; Pen p = pen(s, l); o += strf("<path class=\"%s\" stroke=\"%s\" stroke-width=\"%.3f\"", LNAME[l], grey(ink(s, p.g)).c_str(), p.w) + (*p.dash ? strf(" stroke-dasharray=\"%s\"", p.dash) : "") + " d=\"" + d + "\"/>\n"; } };
    strokes(s.lines);
    for (bool k : {false, true}) { std::string d; for (auto& f : s.fills) if (f.ink == k) { for (size_t i = 0; i < f.p.size(); i++) d += strf("%s%.3f %.3f", i ? "L" : "M", f.p[i].x, s.h - f.p[i].y); d += "Z"; } if (!d.empty()) o += "<path style=\"fill:" + grey(k ? ink(s, 0) : paperGrey(s)) + "\" d=\"" + d + "\"/>\n"; }
    strokes(s.over);
    for (auto& t : s.texts) { const Font& f = t.title ? c.head : c.mono; o += strf("<text x=\"%.3f\" y=\"%.3f\" font-size=\"%.3f\" fill=\"%s\" font-family=\"%s\"%s", t.x, s.h - t.y, f.size(t.h), grey(ink(s, 0)).c_str(), f.ok() ? f.name.c_str() : "Helvetica", t.anchor == 1 ? " text-anchor=\"middle\"" : t.anchor == 2 ? " text-anchor=\"end\"" : "") + (t.rot ? strf(" transform=\"rotate(%.2f %.3f %.3f)\"", -t.rot * 180 / PI, t.x, s.h - t.y) : "") + ">" + xml(t.s) + "</text>\n"; }
    return o + "</svg>\n";
}

std::string toDxf(const Sheet& s, const Ctx& c) {   // R12: polylines and texts in mm, one layer per line type
    std::string o; auto pr = [&](int k, const std::string& v) { o += std::to_string(k) + "\n" + v + "\n"; }; auto nm = [&](int k, double v) { o += strf("%d\n%.4f\n", k, v); };
    pr(0, "SECTION"); pr(2, "HEADER"); pr(9, "$ACADVER"); pr(1, "AC1009"); pr(9, "$INSUNITS"); pr(70, "4"); pr(0, "ENDSEC"); pr(0, "SECTION"); pr(2, "TABLES"); pr(0, "TABLE"); pr(2, "LTYPE"); pr(70, "3");
    auto lt = [&](const char* n, const char* t, std::vector<double> d) { pr(0, "LTYPE"); pr(2, n); pr(70, "0"); pr(3, t); pr(72, "65"); pr(73, std::to_string(d.size())); double q = 0; for (double v : d) q += std::abs(v); nm(40, q); for (double v : d) nm(49, v); };
    lt("CONTINUOUS", "Solid", {}); lt("DASHED", "__ __", {2.4, -.9}); lt("CHAIN", "____ . ____", {7, -.9, .4, -.9}); pr(0, "ENDTAB"); pr(0, "TABLE"); pr(2, "LAYER"); pr(70, std::to_string(LAYERS + 1));
    for (int i = 0; i <= LAYERS; i++) { pr(0, "LAYER"); pr(2, i < LAYERS ? LNAME[i] : "TEXT"); pr(70, "0"); pr(62, i == VISIBLE || i == FRAME || i == CUT ? "7" : i == HATCH || i == TANGENT ? "8" : i == CENTER ? "1" : "3"); pr(6, i == HIDDEN ? "DASHED" : i == CENTER ? "CHAIN" : "CONTINUOUS"); }
    pr(0, "ENDTAB"); pr(0, "ENDSEC"); pr(0, "SECTION"); pr(2, "ENTITIES");
    for (auto L : {&s.lines, &s.over}) for (auto& q : *L) { if (q.p.size() < 2) continue; const char* ly = LNAME[q.layer]; if (q.p.size() == 2) { pr(0, "LINE"); pr(8, ly); nm(10, q.p[0].x); nm(20, q.p[0].y); nm(30, 0); nm(11, q.p[1].x); nm(21, q.p[1].y); nm(31, 0); continue; } pr(0, "POLYLINE"); pr(8, ly); pr(66, "1"); nm(10, 0); nm(20, 0); nm(30, 0); for (auto& p : q.p) { pr(0, "VERTEX"); pr(8, ly); nm(10, p.x); nm(20, p.y); nm(30, 0); } pr(0, "SEQEND"); pr(8, ly); }
    for (auto& f : s.fills) if (f.ink && f.p.size() == 3) { pr(0, "SOLID"); pr(8, "DIMENSION"); int k[4] = {0, 1, 2, 2}; for (int i = 0; i < 4; i++) { nm(10 + i, f.p[k[i]].x); nm(20 + i, f.p[k[i]].y); nm(30 + i, 0); } }
    for (auto& t : s.texts) { std::string e; for (int ch : utf8(t.s)) { if (ch == 0xD8) e += "%%c"; else if (ch == 0xB0) e += "%%d"; else if (ch == 0xB1) e += "%%p"; else e += (char)winAnsi(ch); } double w = t.anchor ? textWidth(t.title ? c.head : c.mono, t.s, t.h) * (t.anchor == 1 ? .5 : 1) : 0; pr(0, "TEXT"); pr(8, "TEXT"); nm(10, t.x - w * std::cos(t.rot)); nm(20, t.y - w * std::sin(t.rot)); nm(30, 0); nm(40, t.h); pr(1, e); nm(50, t.rot * 180 / PI); }
    pr(0, "ENDSEC"); pr(0, "EOF"); return o;
}
