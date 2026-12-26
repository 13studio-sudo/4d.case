// Sticker grabber: cut logos / stickers out of a reference photo into transparent PNGs, and map positions in a
// side-view photo onto the vehicle.
#pragma once
#include <glm/glm.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace cr {

struct Image {
    int w = 0, h = 0;
    std::vector<uint8_t> px;   // RGBA8
    bool empty() const { return w <= 0 || h <= 0; }
    const uint8_t* at(int x, int y) const { return &px[((size_t)y * w + x) * 4]; }
    uint8_t* at(int x, int y) { return &px[((size_t)y * w + x) * 4]; }
};

bool loadImage(const std::string& path, Image& img, std::string& err);
bool savePng(const std::string& path, const Image& img);

struct CutoutOptions {
    int background = 0;            // 0 auto (most common colour on the box border), 1 given colour, 2 none (keep the rectangle)
    glm::vec3 bgColor{1, 0, 0};    // sRGB 0..1 when background == 1
    float tolerance = 0.18f;       // colour distance treated as background (0..1)
    float softness = 0.6f;         // edge ramp relative to the tolerance
    bool despill = true;           // remove the background tint from soft edges
    bool trim = true;              // crop to the visible pixels
    int margin = 2;                // pixels kept around after trimming
};

// box: x0, y0, x1, y1 in image pixels. Returns the cut-out (RGBA with alpha) and the colour it removed.
Image cutout(const Image& src, glm::ivec4 box, const CutoutOptions& opt, glm::vec3* removedColor = nullptr, glm::ivec4* trimmedBox = nullptr);
// splits a cut-out into separate pieces (connected visible regions bigger than minArea pixels), largest first
std::vector<std::pair<Image, glm::ivec4>> splitPieces(const Image& cut, int minArea);
// a contact sheet of cut-outs on a checkerboard with their index, for a quick visual check
Image contactSheet(const std::vector<Image>& items, int cell = 220);

}
