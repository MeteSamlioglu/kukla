#include "platform.h"

#include <SDL3/SDL_opengl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>

#include <filesystem>
#include <stdexcept>
#include <vector>

namespace kukla {
namespace {

[[noreturn]] void failSdl(const char* what) {
    throw std::runtime_error(std::string(what) + ": " + SDL_GetError());
}

void loadFont() {
    ImGuiIO& io = ImGui::GetIO();
    // System fonts that cover Turkish. ImGui's built-in font is the fallback.
    for (const char* path : {"/System/Library/Fonts/SFNS.ttf", "C:/Windows/Fonts/segoeui.ttf",
                             "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"}) {
        std::error_code ec;
        if (std::filesystem::exists(path, ec) && io.Fonts->AddFontFromFileTTF(path, 15.0f)) return;
    }
    io.Fonts->AddFontDefault();
}

void applyStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 0;
    s.FrameRounding = 4;
    s.GrabRounding = 4;
    s.TabRounding = 4;
    s.WindowPadding = {10, 10};
    s.FramePadding = {8, 4};
    s.ItemSpacing = {8, 6};
}

}  // namespace

Platform::Platform(const Options& options) : hidden_(options.hidden) {
    try {
        // A hidden run must not take the focus or show up in the Dock.
        if (hidden_) SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
        if (!SDL_Init(SDL_INIT_VIDEO)) failSdl("SDL_Init");
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);

        // Smooth edges for meshes too, which ImGui does not smooth.
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 4);

        SDL_WindowFlags flags =
            SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
        if (hidden_) flags |= SDL_WINDOW_HIDDEN;
        const auto create = [&] {
            window_ = SDL_CreateWindow("Kukla", options.width, options.height, flags);
            gl_ = window_ ? SDL_GL_CreateContext(window_) : nullptr;
        };
        create();
        if (!gl_) {  // Some drivers have no multisampling: do without.
            if (window_) SDL_DestroyWindow(window_);
            SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
            SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
            create();
        }
        if (!window_) failSdl("SDL_CreateWindow");
        if (!gl_) failSdl("SDL_GL_CreateContext");
        SDL_GL_SetSwapInterval(hidden_ ? 0 : 1);

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
        io.IniFilename = nullptr;
        if (options.persistLayout) {
            if (char* dir = SDL_GetPrefPath("Kukla", "Editor")) {
                iniPath_ = std::string(dir) + "layout.ini";
                SDL_free(dir);
                io.IniFilename = iniPath_.c_str();
            }
        }
        loadFont();
        applyStyle();
        imguiSdl_ = ImGui_ImplSDL3_InitForOpenGL(window_, gl_);
        imguiGl_ = imguiSdl_ && ImGui_ImplOpenGL3_Init("#version 330 core");
        if (!imguiGl_) throw std::runtime_error("cannot initialize Dear ImGui");
    } catch (...) {
        shutdown();
        throw;
    }
}

Platform::~Platform() { shutdown(); }

void Platform::shutdown() {
    if (imguiGl_) ImGui_ImplOpenGL3_Shutdown();
    if (imguiSdl_) ImGui_ImplSDL3_Shutdown();
    if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
    if (gl_) SDL_GL_DestroyContext(gl_);
    if (window_) SDL_DestroyWindow(window_);
    SDL_Quit();
}

void Platform::frame(const std::function<void()>& ui, const std::function<void()>& beforeUi) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        // A hidden window is driven only by injected input, not by the real mouse.
        if (!hidden_) ImGui_ImplSDL3_ProcessEvent(&event);
        if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
            closeRequested_ = true;
        if (event.type == SDL_EVENT_DROP_FILE) dropping_.emplace_back(event.drop.data);
        if (event.type == SDL_EVENT_DROP_COMPLETE) drops_ = std::exchange(dropping_, {});
    }
    if (!hidden_ && (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED)) SDL_Delay(20);

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    if (beforeUi) beforeUi();
    ImGui::NewFrame();
    ui();
    ImGui::Render();

    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window_, &w, &h);
    glViewport(0, 0, w, h);
    glClearColor(0.10f, 0.10f, 0.12f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    // Keep the back buffer readable for screenshot().
    if (!hidden_) SDL_GL_SwapWindow(window_);
}

void Platform::screenshot(const std::string& path) {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window_, &w, &h);
    const size_t stride = static_cast<size_t>(w) * 4;
    std::vector<unsigned char> pixels(stride * h);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    SDL_Surface* surface =
        SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBX32, pixels.data(), static_cast<int>(stride));
    const bool ok = surface && SDL_FlipSurface(surface, SDL_FLIP_VERTICAL) &&
                    SDL_SavePNG(surface, path.c_str());
    SDL_DestroySurface(surface);
    if (!ok) failSdl("cannot save screenshot");
}

}  // namespace kukla
