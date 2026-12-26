#include "io/StickerGrab.h"
#include "ui/C4dFolder.h"
#include "util/Utf8.h"
#include "stb_image.h"
#include "stb_image_write.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <cstdio>

namespace cr {

bool loadImage(const std::string& path, Image& img, std::string& err) {
    FILE* f = _wfopen(u8path(path).wstring().c_str(), L"rb");
    if (!f) { err = "Cannot open " + path; return false; }
    int w, h, n;
    stbi_uc* d = stbi_load_from_file(f, &w, &h, &n, 4);
    fclose(f);
    if (!d) { err = "Not an image (PNG / JPG / BMP / TGA): " + path; return false; }
    img.w = w; img.h = h;
    img.px.assign(d, d + (size_t)w * h * 4);
    stbi_image_free(d);
    return true;
}

bool savePng(const std::string& path, const Image& img) {
    if (!c4dfolder::mayStore(path)) return false;
    return stbi_write_png(path.c_str(), img.w, img.h, 4, img.px.data(), img.w * 4) != 0;
}

static float cdist(const uint8_t* p, glm::vec3 c) {
    // perceptual-ish weighting (redmean)
    float r = p[0] / 255.f, g = p[1] / 255.f, b = p[2] / 255.f;
    float rm = (r + c.r) * 0.5f;
    float dr = r - c.r, dg = g - c.g, db = b - c.b;
    return std::sqrt((2 + rm) * dr * dr + 4 * dg * dg + (3 - rm) * db * db) / 3.f;
}

Image cutout(const Image& src, glm::ivec4 box, const CutoutOptions& opt, glm::vec3* removed, glm::ivec4* trimmed) {
    int x0 = std::clamp(std::min(box.x, box.z), 0, src.w - 1), x1 = std::clamp(std::max(box.x, box.z), 0, src.w);
    int y0 = std::clamp(std::min(box.y, box.w), 0, src.h - 1), y1 = std::clamp(std::max(box.y, box.w), 0, src.h);
    Image out;
    out.w = std::max(1, x1 - x0); out.h = std::max(1, y1 - y0);
    out.px.resize((size_t)out.w * out.h * 4);
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            const uint8_t* s = src.at(std::min(x0 + x, src.w - 1), std::min(y0 + y, src.h - 1));
            uint8_t* d = out.at(x, y);
            d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
        }
    glm::vec3 bg = opt.bgColor;
    if (opt.background == 0) {
        // most common colour along the border (quantised to 5 bits), averaged inside its bucket
        std::map<int, std::pair<int, glm::vec3>> hist;
        auto add = [&](int x, int y) {
            const uint8_t* p = out.at(x, y);
            if (p[3] < 128) return;
            int k = (p[0] >> 3) << 10 | (p[1] >> 3) << 5 | (p[2] >> 3);
            auto& e = hist[k];
            e.first++; e.second += glm::vec3(p[0], p[1], p[2]) / 255.f;
        };
        for (int x = 0; x < out.w; ++x) { add(x, 0); add(x, out.h - 1); }
        for (int y = 0; y < out.h; ++y) { add(0, y); add(out.w - 1, y); }
        int best = -1, bestN = 0;
        for (auto& [k, e] : hist) if (e.first > bestN) { bestN = e.first; best = k; }
        if (best >= 0) bg = hist[best].second / (float)bestN;
    }
    if (removed) *removed = bg;
    if (opt.background != 2) {
        float t0 = opt.tolerance, t1 = opt.tolerance * (1.f + std::max(opt.softness, 0.05f));
        // two-tone logos (white lettering on red paint ...): find the lettering colour and un-mix every pixel along
        // the paint -> lettering line, which gives clean anti-aliased edges with no paint fringe
        glm::vec3 fg(0);
        bool twoTone = false;
        {
            std::map<int, std::pair<int, glm::vec3>> hist;
            int far = 0;
            for (int y = 0; y < out.h; ++y)
                for (int x = 0; x < out.w; ++x) {
                    const uint8_t* p = out.at(x, y);
                    if (cdist(p, bg) <= t1) continue;
                    ++far;
                    int k = (p[0] >> 4) << 8 | (p[1] >> 4) << 4 | (p[2] >> 4);
                    auto& e = hist[k]; e.first++; e.second += glm::vec3(p[0], p[1], p[2]) / 255.f;
                }
            int best = -1, bestN = 0;
            for (auto& [k, e] : hist) if (e.first > bestN) { bestN = e.first; best = k; }
            if (best >= 0 && far > 20) {
                fg = hist[best].second / (float)bestN;
                int near = 0;
                for (int y = 0; y < out.h; ++y)
                    for (int x = 0; x < out.w; ++x) {
                        const uint8_t* p = out.at(x, y);
                        if (cdist(p, bg) > t1 && cdist(p, fg) < 0.16f) ++near;
                    }
                twoTone = near > far * 0.7f && glm::length(fg - bg) > 0.25f;
            }
        }
        if (twoTone) {
            glm::vec3 axis = fg - bg;
            float len2 = glm::dot(axis, axis);
            for (int y = 0; y < out.h; ++y)
                for (int x = 0; x < out.w; ++x) {
                    uint8_t* p = out.at(x, y);
                    glm::vec3 c = glm::vec3(p[0], p[1], p[2]) / 255.f;
                    float a = std::clamp(glm::dot(c - bg, axis) / len2, 0.f, 1.f);
                    float off = glm::length((c - bg) - axis * (glm::dot(c - bg, axis) / len2));
                    if (off > 0.22f) {
                        // a third colour (a dot, an outline): keep it opaque as it is
                        float d = cdist(p, bg);
                        float a2 = std::clamp((d - t0) / (t1 - t0), 0.f, 1.f);
                        p[3] = (uint8_t)std::lround(a2 * (p[3] / 255.f) * 255.f);
                        continue;
                    }
                    a = std::clamp((a - 0.08f) / 0.84f, 0.f, 1.f);   // a little contrast on the edge ramp
                    p[0] = (uint8_t)std::lround(fg.r * 255.f); p[1] = (uint8_t)std::lround(fg.g * 255.f); p[2] = (uint8_t)std::lround(fg.b * 255.f);
                    p[3] = (uint8_t)std::lround(a * (p[3] / 255.f) * 255.f);
                }
        } else
        for (int y = 0; y < out.h; ++y)
            for (int x = 0; x < out.w; ++x) {
                uint8_t* p = out.at(x, y);
                float d = cdist(p, bg);
                float a = std::clamp((d - t0) / (t1 - t0), 0.f, 1.f);
                a = a * a * (3 - 2 * a);
                if (opt.despill && a > 0.f && a < 1.f) {
                    // the pixel is a mix of logo and paint: take the paint out of it
                    for (int c = 0; c < 3; ++c) {
                        float v = p[c] / 255.f;
                        float f = (v - bg[c] * (1.f - a)) / std::max(a, 0.05f);
                        p[c] = (uint8_t)std::clamp(f * 255.f + 0.5f, 0.f, 255.f);
                    }
                }
                p[3] = (uint8_t)std::lround(a * (p[3] / 255.f) * 255.f);
            }
    }
    glm::ivec4 tb(x0, y0, x0 + out.w, y0 + out.h);
    if (opt.trim && opt.background != 2) {
        int mx0 = out.w, my0 = out.h, mx1 = -1, my1 = -1;
        for (int y = 0; y < out.h; ++y)
            for (int x = 0; x < out.w; ++x)
                if (out.at(x, y)[3] > 24) { mx0 = std::min(mx0, x); my0 = std::min(my0, y); mx1 = std::max(mx1, x); my1 = std::max(my1, y); }
        if (mx1 >= mx0 && my1 >= my0) {
            mx0 = std::max(0, mx0 - opt.margin); my0 = std::max(0, my0 - opt.margin);
            mx1 = std::min(out.w - 1, mx1 + opt.margin); my1 = std::min(out.h - 1, my1 + opt.margin);
            Image t; t.w = mx1 - mx0 + 1; t.h = my1 - my0 + 1;
            t.px.resize((size_t)t.w * t.h * 4);
            for (int y = 0; y < t.h; ++y) std::copy_n(out.at(mx0, my0 + y), (size_t)t.w * 4, t.at(0, y));
            tb = glm::ivec4(x0 + mx0, y0 + my0, x0 + mx1 + 1, y0 + my1 + 1);
            out = std::move(t);
        }
    }
    if (trimmed) *trimmed = tb;
    return out;
}

std::vector<std::pair<Image, glm::ivec4>> splitPieces(const Image& cut, int minArea) {
    std::vector<int> label((size_t)cut.w * cut.h, -1);
    struct Comp { int n = 0; int x0, y0, x1, y1; };
    std::vector<Comp> comps;
    std::vector<int> stack;
    // dilate a little so the letters of one word stay together
    const int gap = std::max(2, std::min(cut.w, cut.h) / 25);
    auto solid = [&](int x, int y) { return cut.at(x, y)[3] > 40; };
    for (int y = 0; y < cut.h; ++y)
        for (int x = 0; x < cut.w; ++x) {
            if (label[(size_t)y * cut.w + x] >= 0 || !solid(x, y)) continue;
            int id = (int)comps.size();
            Comp c; c.x0 = c.x1 = x; c.y0 = c.y1 = y;
            stack.push_back(y * cut.w + x);
            label[(size_t)y * cut.w + x] = id;
            while (!stack.empty()) {
                int v = stack.back(); stack.pop_back();
                int vx = v % cut.w, vy = v / cut.w;
                c.n++; c.x0 = std::min(c.x0, vx); c.x1 = std::max(c.x1, vx); c.y0 = std::min(c.y0, vy); c.y1 = std::max(c.y1, vy);
                for (int dy = -gap; dy <= gap; ++dy)
                    for (int dx = -gap; dx <= gap; ++dx) {
                        int nx = vx + dx, ny = vy + dy;
                        if (nx < 0 || ny < 0 || nx >= cut.w || ny >= cut.h) continue;
                        size_t li = (size_t)ny * cut.w + nx;
                        if (label[li] >= 0 || !solid(nx, ny)) continue;
                        label[li] = id;
                        stack.push_back(ny * cut.w + nx);
                    }
            }
            comps.push_back(c);
        }
    std::vector<int> order;
    for (size_t i = 0; i < comps.size(); ++i) if (comps[i].n >= minArea) order.push_back((int)i);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return comps[a].n > comps[b].n; });
    std::vector<std::pair<Image, glm::ivec4>> out;
    for (int id : order) {
        auto& c = comps[id];
        int m = 2;
        int x0 = std::max(0, c.x0 - m), y0 = std::max(0, c.y0 - m), x1 = std::min(cut.w - 1, c.x1 + m), y1 = std::min(cut.h - 1, c.y1 + m);
        Image p; p.w = x1 - x0 + 1; p.h = y1 - y0 + 1;
        p.px.assign((size_t)p.w * p.h * 4, 0);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const uint8_t* s = cut.at(x, y);
                int l = label[(size_t)y * cut.w + x];
                // keep the soft edge pixels next to this piece too
                bool mine = l == id;
                if (!mine && s[3] > 0 && s[3] <= 40) mine = true;
                if (mine) std::copy_n(s, 4, p.at(x - x0, y - y0));
            }
        out.push_back({std::move(p), glm::ivec4(x0, y0, x1 + 1, y1 + 1)});
    }
    return out;
}

// 5x7 digits for the index labels
static const uint8_t kDigits[10][7] = {
    {14, 17, 19, 21, 25, 17, 14}, {4, 12, 4, 4, 4, 4, 14}, {14, 17, 1, 2, 4, 8, 31}, {31, 2, 4, 2, 1, 17, 14}, {2, 6, 10, 18, 31, 2, 2},
    {31, 16, 30, 1, 1, 17, 14}, {6, 8, 16, 30, 17, 17, 14}, {31, 1, 2, 4, 8, 8, 8}, {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 2, 12}};

Image contactSheet(const std::vector<Image>& items, int cell) {
    int n = std::max<int>(1, (int)items.size());
    int cols = std::min(n, 5), rows = (n + cols - 1) / cols;
    Image s; s.w = cols * cell; s.h = rows * cell;
    s.px.resize((size_t)s.w * s.h * 4);
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x) {
            bool c = ((x / 12) + (y / 12)) & 1;
            uint8_t v = c ? 205 : 235;
            uint8_t* p = s.at(x, y); p[0] = p[1] = p[2] = v; p[3] = 255;
        }
    for (size_t i = 0; i < items.size(); ++i) {
        const Image& im = items[i];
        int cx = (int)(i % cols) * cell, cy = (int)(i / cols) * cell;
        float k = std::min((cell - 24.f) / std::max(im.w, 1), (cell - 24.f) / std::max(im.h, 1));
        k = std::min(k, 4.f);
        int w = std::max(1, (int)(im.w * k)), h = std::max(1, (int)(im.h * k));
        int ox = cx + (cell - w) / 2, oy = cy + 18 + (cell - 18 - h) / 2;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const uint8_t* q = im.at(std::min(im.w - 1, (int)(x / k)), std::min(im.h - 1, (int)(y / k)));
                uint8_t* p = s.at(ox + x, oy + y);
                float a = q[3] / 255.f;
                for (int c = 0; c < 3; ++c) p[c] = (uint8_t)(q[c] * a + p[c] * (1 - a));
            }
        // index number top-left
        std::string num = std::to_string(i);
        for (size_t d = 0; d < num.size(); ++d)
            for (int r = 0; r < 7; ++r)
                for (int b = 0; b < 5; ++b)
                    if (kDigits[num[d] - '0'][r] & (16 >> b))
                        for (int yy = 0; yy < 2; ++yy) for (int xx = 0; xx < 2; ++xx) {
                            uint8_t* p = s.at(cx + 4 + (int)d * 12 + b * 2 + xx, cy + 3 + r * 2 + yy);
                            p[0] = 240; p[1] = 110; p[2] = 20;
                        }
        for (int x = cx; x < cx + cell; ++x) { uint8_t* p = s.at(x, cy); p[0] = p[1] = p[2] = 150; }
        for (int y = cy; y < cy + cell; ++y) { uint8_t* p = s.at(cx, y); p[0] = p[1] = p[2] = 150; }
    }
    return s;
}

}
