#pragma once

#include <imgui.h>

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace kukla {

// Textures for the images of a skeleton, loaded on first use and reloaded when the file
// changes. Pixels are premultiplied. Needs a current OpenGL context while in use.
class ImageCache {
public:
    struct Image {
        unsigned texture = 0;  // 0 when the image could not be loaded.
        int width = 0, height = 0;
        std::filesystem::file_time_type modified{};
        double checked = 0;
    };

    ImageCache() = default;
    ~ImageCache() { clear(); }
    ImageCache(const ImageCache&) = delete;
    ImageCache& operator=(const ImageCache&) = delete;

    const Image& get(const std::filesystem::path& path);
    // How visible each pixel is, from 0 to 1, top row first. Empty if the image cannot be read.
    static std::vector<float> alpha(const std::filesystem::path& path, int& width, int& height);
    void clear();

private:
    std::map<std::string, Image> images_;
};

// Draw list callback that selects a blend mode; pass the kukla::Blend as user data.
void setBlend(const ImDrawList* list, const ImDrawCmd* command);

}  // namespace kukla
