#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace kukla {

// One picture cut out of a larger canvas. Pixels are RGBA, top row first, not premultiplied.
struct ImageLayer {
    std::string name;
    int x = 0, y = 0;  // Top left corner on the canvas.
    int width = 0, height = 0;
    std::vector<uint8_t> pixels;
};
struct LayeredImage {
    int width = 0, height = 0;
    std::vector<ImageLayer> layers;  // Back to front, without empty and hidden ones.
};

// Reads the visible layers of a Photoshop file: 8 bits per channel, RGB or grayscale. Layer
// opacity is applied; masks, effects and blend modes are not. Throws std::runtime_error.
LayeredImage readPsd(const std::filesystem::path& path);

// Reads images that were exported from one canvas, all of the same size, in the given order.
// Transparent borders are cut off, so each keeps its place. Throws std::runtime_error.
LayeredImage readCanvasImages(const std::vector<std::filesystem::path>& paths);

}  // namespace kukla
