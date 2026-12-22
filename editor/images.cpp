#include "images.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include <cstdint>

#include "skeleton.h"

namespace kukla {

const ImageCache::Image& ImageCache::get(const std::filesystem::path& path) {
    Image& image = images_[path.string()];
    const double now = static_cast<double>(SDL_GetTicks()) / 1000.0;
    if (image.checked > 0 && now - image.checked < 1) return image;
    image.checked = now > 0 ? now : 1e-9;
    std::error_code ec;
    const auto modified = std::filesystem::last_write_time(path, ec);
    if (ec || modified == image.modified) return image;
    image.modified = modified;

    SDL_Surface* loaded = SDL_LoadSurface(path.string().c_str());
    SDL_Surface* rgba = loaded ? SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32) : nullptr;
    SDL_DestroySurface(loaded);
    // Keep showing the old texture if the file is broken or half written.
    if (!rgba) return image;
    SDL_PremultiplyAlpha(rgba->w, rgba->h, rgba->format, rgba->pixels, rgba->pitch, rgba->format,
                         rgba->pixels, rgba->pitch, false);
    if (!image.texture) glGenTextures(1, &image.texture);
    glBindTexture(GL_TEXTURE_2D, image.texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_LOD_BIAS, -0.5f);  // Slightly crisper than the default choice.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, rgba->pitch / 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, rgba->w, rgba->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba->pixels);
    // Not in every platform's OpenGL header, so it is looked up.
    using GenerateMipmap = void(APIENTRY*)(GLenum);
    static const auto generateMipmap = reinterpret_cast<GenerateMipmap>(SDL_GL_GetProcAddress("glGenerateMipmap"));
    if (generateMipmap) generateMipmap(GL_TEXTURE_2D);
    else glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    image.width = rgba->w;
    image.height = rgba->h;
    SDL_DestroySurface(rgba);
    return image;
}

std::vector<float> ImageCache::alpha(const std::filesystem::path& path, int& width, int& height) {
    SDL_Surface* loaded = SDL_LoadSurface(path.string().c_str());
    SDL_Surface* rgba = loaded ? SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32) : nullptr;
    SDL_DestroySurface(loaded);
    if (!rgba) return {};
    width = rgba->w;
    height = rgba->h;
    std::vector<float> result;
    result.reserve(static_cast<size_t>(width) * height);
    for (int y = 0; y < height; ++y) {
        const Uint8* row = static_cast<const Uint8*>(rgba->pixels) + static_cast<size_t>(y) * rgba->pitch;
        for (int x = 0; x < width; ++x) result.push_back(row[x * 4 + 3] / 255.0f);
    }
    SDL_DestroySurface(rgba);
    return result;
}

void ImageCache::clear() {
    for (auto& [path, image] : images_)
        if (image.texture) glDeleteTextures(1, &image.texture);
    images_.clear();
}

void setBlend(const ImDrawList*, const ImDrawCmd* command) {
    switch (static_cast<Blend>(reinterpret_cast<intptr_t>(command->UserCallbackData))) {
        case Blend::Normal: glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); break;
        case Blend::Additive: glBlendFunc(GL_ONE, GL_ONE); break;
        case Blend::Multiply: glBlendFunc(GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA); break;
        case Blend::Screen: glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_COLOR); break;
    }
}

}  // namespace kukla
