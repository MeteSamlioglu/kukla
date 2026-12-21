#pragma once

#include <SDL3/SDL.h>

#include <functional>
#include <string>

namespace kukla {

// Owns the SDL window, the OpenGL 3.3 context and the Dear ImGui context.
class Platform {
public:
    struct Options {
        int width = 1440, height = 900;
        bool hidden = false;        // No visible window: tests and screenshots.
        bool persistLayout = true;  // Keep the panel layout between runs.
    };

    explicit Platform(const Options& options);
    ~Platform();
    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;

    // Runs one frame. `beforeUi` may inject ImGui input events.
    void frame(const std::function<void()>& ui, const std::function<void()>& beforeUi = {});
    // Saves the last frame passed to frame() as a PNG.
    void screenshot(const std::string& path);

    bool closeRequested() const { return closeRequested_; }
    void clearCloseRequest() { closeRequested_ = false; }
    SDL_Window* window() const { return window_; }

private:
    void shutdown();

    SDL_Window* window_ = nullptr;
    SDL_GLContext gl_ = nullptr;
    bool hidden_ = false;
    bool closeRequested_ = false;
    bool imguiSdl_ = false, imguiGl_ = false;
    std::string iniPath_;
};

}  // namespace kukla
