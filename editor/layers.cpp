#include "layers.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace kukla {
namespace {

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

// Big endian reader that never leaves its range.
class Reader {
public:
    Reader(const uint8_t* data, size_t size) : data_(data), size_(size) {}
    size_t left() const { return size_ - at_; }
    void skip(size_t count) { take(count); }
    const uint8_t* take(size_t count) {
        if (count > left()) fail("the Photoshop file is cut short or damaged");
        const uint8_t* p = data_ + at_;
        at_ += count;
        return p;
    }
    Reader part(size_t count) { return {take(count), count}; }
    uint8_t u8() { return *take(1); }
    uint16_t u16() { const uint8_t* p = take(2); return static_cast<uint16_t>(p[0] << 8 | p[1]); }
    uint32_t u32() { const uint32_t high = u16(); return high << 16 | u16(); }
    int32_t i32() { return static_cast<int32_t>(u32()); }
    int16_t i16() { return static_cast<int16_t>(u16()); }
    std::string text(size_t count) { const uint8_t* p = take(count); return {p, p + count}; }

private:
    const uint8_t* data_;
    size_t size_, at_ = 0;
};

void addUtf8(std::string& out, uint32_t c) {
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) out += static_cast<char>(0xC0 | c >> 6), out += static_cast<char>(0x80 | (c & 63));
    else if (c < 0x10000) out += static_cast<char>(0xE0 | c >> 12), out += static_cast<char>(0x80 | (c >> 6 & 63)), out += static_cast<char>(0x80 | (c & 63));
    else out += static_cast<char>(0xF0 | c >> 18), out += static_cast<char>(0x80 | (c >> 12 & 63)), out += static_cast<char>(0x80 | (c >> 6 & 63)), out += static_cast<char>(0x80 | (c & 63));
}

// One channel of a layer: raw rows, or rows packed with PackBits.
std::vector<uint8_t> channel(Reader in, int width, int height) {
    const size_t size = static_cast<size_t>(width) * height;
    std::vector<uint8_t> out;
    const uint16_t packing = in.u16();
    if (packing == 0) {
        const uint8_t* p = in.take(size);
        return {p, p + size};
    }
    if (packing != 1) fail("this Photoshop file uses ZIP compression, which cannot be read; save it as an 8 bit file");
    std::vector<uint16_t> lengths(height);
    for (uint16_t& l : lengths) l = in.u16();
    out.reserve(size);
    for (const uint16_t length : lengths) {
        Reader row = in.part(length);
        const size_t end = out.size() + width;
        while (row.left() > 0 && out.size() < end) {
            const int n = static_cast<int8_t>(row.u8());
            if (n >= 0) {
                const uint8_t* p = row.take(n + 1);
                out.insert(out.end(), p, p + n + 1);
            } else if (n != -128) {
                out.insert(out.end(), 1 - n, row.u8());
            }
        }
        out.resize(end);
    }
    return out;
}

// Cuts transparent borders off; false when nothing is visible.
bool trim(ImageLayer& layer) {
    int left = layer.width, right = -1, top = layer.height, bottom = -1;
    for (int y = 0; y < layer.height; ++y)
        for (int x = 0; x < layer.width; ++x)
            if (layer.pixels[(static_cast<size_t>(y) * layer.width + x) * 4 + 3] > 0) {
                left = std::min(left, x), right = std::max(right, x);
                top = std::min(top, y), bottom = std::max(bottom, y);
            }
    if (right < 0) return false;
    // One clear pixel all around keeps the edges smooth when the image is turned.
    ImageLayer out{layer.name, layer.x + left - 1, layer.y + top - 1, right - left + 3, bottom - top + 3, {}};
    out.pixels.resize(static_cast<size_t>(out.width) * out.height * 4);
    for (int y = top; y <= bottom; ++y) {
        const auto from = layer.pixels.begin() + (static_cast<long>(y) * layer.width + left) * 4;
        std::copy(from, from + (right - left + 1) * 4L, out.pixels.begin() + (static_cast<long>(y - top + 1) * out.width + 1) * 4);
    }
    layer = std::move(out);
    return true;
}

}  // namespace

LayeredImage readPsd(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) fail("cannot open " + path.string());
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), {});
    Reader in(bytes.data(), bytes.size());
    if (in.left() < 26 || in.text(4) != "8BPS" || in.u16() != 1) fail(path.filename().string() + " is not a Photoshop file");
    in.skip(6);
    in.skip(2);  // Channels of the merged image.
    LayeredImage image;
    image.height = in.i32();
    image.width = in.i32();
    const int depth = in.u16(), mode = in.u16();
    if (depth != 8 || (mode != 3 && mode != 1)) fail("only RGB and grayscale Photoshop files with 8 bits per channel can be read");
    in.skip(in.u32());  // Palette.
    in.skip(in.u32());  // Resources.
    Reader section = in.part(in.u32());
    if (section.left() < 4) fail("the Photoshop file has no layers");
    Reader info = section.part(section.u32());
    if (info.left() < 2) fail("the Photoshop file has no layers");

    struct Record {
        ImageLayer layer;
        std::vector<std::pair<int, uint32_t>> channels;
        int opacity = 255;
        bool hidden = false;
        int divider = 0;  // 1 and 2: a group; 3: the end of one.
    };
    std::vector<Record> records(std::abs(info.i16()));
    for (Record& r : records) {
        r.layer.y = info.i32();
        r.layer.x = info.i32();
        r.layer.height = info.i32() - r.layer.y;
        r.layer.width = info.i32() - r.layer.x;
        if (r.layer.width < 0 || r.layer.height < 0 || r.layer.width > 30000 || r.layer.height > 30000) fail("the Photoshop file is damaged");
        r.channels.resize(info.u16());
        for (auto& [id, size] : r.channels) id = info.i16(), size = info.u32();
        info.skip(8);  // Signature and blend mode.
        r.opacity = info.u8();
        info.skip(1);
        r.hidden = info.u8() & 2;
        info.skip(1);
        Reader extra = info.part(info.u32());
        extra.skip(extra.u32());  // Mask.
        extra.skip(extra.u32());  // Blending ranges.
        const uint8_t length = extra.u8();
        r.layer.name = extra.text(length);
        extra.skip(std::min<size_t>((4 - (length + 1) % 4) % 4, extra.left()));
        while (extra.left() >= 12) {
            extra.skip(4);
            const std::string key = extra.text(4);
            const uint32_t size = extra.u32();
            Reader block = extra.part(std::min<size_t>(size + size % 2, extra.left()));
            if (key == "luni" && block.left() >= 4) {
                std::string name;
                for (uint32_t i = 0, n = block.u32(); i < n && block.left() >= 2; ++i) {
                    uint32_t c = block.u16();
                    if (c >= 0xD800 && c < 0xDC00 && block.left() >= 2) c = 0x10000 + ((c - 0xD800) << 10) + (block.u16() - 0xDC00), ++i;
                    if (c) addUtf8(name, c);
                }
                r.layer.name = name;
            } else if ((key == "lsct" || key == "lsdk") && block.left() >= 4) {
                r.divider = static_cast<int>(block.u32());
            }
        }
    }
    for (Record& r : records) {
        const size_t count = static_cast<size_t>(r.layer.width) * r.layer.height;
        r.layer.pixels.assign(count * 4, 255);
        for (const auto& [id, size] : r.channels) {
            Reader data = info.part(size);
            if (id < -1 || id > 2 || !count) continue;  // Masks have a size of their own.
            const std::vector<uint8_t> values = channel(data, r.layer.width, r.layer.height);
            for (size_t i = 0; i < count; ++i) {
                if (id == -1) r.layer.pixels[i * 4 + 3] = static_cast<uint8_t>(values[i] * r.opacity / 255);
                else if (mode == 1) std::fill_n(&r.layer.pixels[i * 4], 3, values[i]);
                else r.layer.pixels[i * 4 + id] = values[i];
            }
        }
    }
    // Layers come back to front; a group is announced by its end and closed by its folder. A
    // hidden folder hides what is in it, so walk from the front, where the folder comes first.
    std::vector<bool> hidden{false};
    for (auto r = records.rbegin(); r != records.rend(); ++r) {
        if (r->divider == 1 || r->divider == 2) hidden.push_back(hidden.back() || r->hidden);
        else if (r->divider == 3) { if (hidden.size() > 1) hidden.pop_back(); }
        else if (!hidden.back() && !r->hidden && trim(r->layer)) image.layers.push_back(std::move(r->layer));
    }
    std::reverse(image.layers.begin(), image.layers.end());
    if (image.layers.empty()) fail("the Photoshop file has no visible layers");
    return image;
}

LayeredImage readCanvasImages(const std::vector<std::filesystem::path>& paths) {
    LayeredImage image;
    for (const auto& path : paths) {
        SDL_Surface* loaded = SDL_LoadSurface(path.string().c_str());
        SDL_Surface* rgba = loaded ? SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32) : nullptr;
        SDL_DestroySurface(loaded);
        if (!rgba) fail("cannot load " + path.string());
        ImageLayer layer{path.stem().string(), 0, 0, rgba->w, rgba->h, {}};
        for (int y = 0; y < rgba->h; ++y) {
            const auto* row = static_cast<const uint8_t*>(rgba->pixels) + static_cast<size_t>(y) * rgba->pitch;
            layer.pixels.insert(layer.pixels.end(), row, row + static_cast<size_t>(rgba->w) * 4);
        }
        SDL_DestroySurface(rgba);
        if (image.width && (image.width != layer.width || image.height != layer.height))
            fail("The images have different sizes, so their places are not known.\nExport every part with the full canvas, or import a Photoshop file.");
        image.width = layer.width;
        image.height = layer.height;
        if (trim(layer)) image.layers.push_back(std::move(layer));
    }
    if (image.layers.empty()) fail("there is nothing visible in these images");
    return image;
}

}  // namespace kukla
