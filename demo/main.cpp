// Plays a character the way a game would: only the core library and SDL's 2D renderer, no
// editor code.
//
//   kukla-demo <skeleton file>                     keys 1-9 play its animations, C shows a crowd
//   kukla-demo <skeleton file> --record <folder>   writes a scripted tour as PNG frames
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "document.h"
#include "player.h"

using namespace kukla;

namespace {

constexpr int kWidth = 720, kHeight = 900;
constexpr double kFade = 0.25;

class Renderer {
public:
    Renderer(SDL_Renderer* renderer, const Skeleton& skeleton, std::filesystem::path folder)
        : renderer_(renderer), skeleton_(skeleton), folder_(std::move(folder)) {
        const auto custom = [](SDL_BlendFactor source, SDL_BlendFactor target) {
            return SDL_ComposeCustomBlendMode(source, target, SDL_BLENDOPERATION_ADD, source, target, SDL_BLENDOPERATION_ADD);
        };
        multiply_ = custom(SDL_BLENDFACTOR_DST_COLOR, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA);
        screen_ = custom(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_COLOR);
    }
    ~Renderer() {
        for (auto& [path, levels] : textures_)
            for (SDL_Texture* level : levels) SDL_DestroyTexture(level);
    }
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // Draws a pose with its origin at (x, y) on the screen.
    void draw(const Pose& pose, double x, double y, double scale) {
        const std::vector<Affine> world = worldTransforms(pose.bones);
        for (const int slot : pose.drawOrder) {
            const Attachment* a = skeleton_.attachment(slot, pose.slots[slot].attachment, kDefaultSkin);
            if (!a) continue;
            const Mesh mesh = a->geometry();
            const std::vector<Vec2> points = skeleton_.worldPoints(slot, *a, pose, world);
            const Color& c = pose.slots[slot].color;
            const auto channel = [&](int i) { return static_cast<float>(c[i] * (i < 3 ? c[3] : 1)); };
            const SDL_FColor color{channel(0), channel(1), channel(2), channel(3)};
            std::vector<SDL_Vertex> vertices;
            for (size_t i = 0; i < points.size(); ++i)
                vertices.push_back({{static_cast<float>(x + points[i].x * scale), static_cast<float>(y - points[i].y * scale)},
                                    color,
                                    {static_cast<float>(mesh.points[i].x / a->width + 0.5),
                                     static_cast<float>(0.5 - mesh.points[i].y / a->height)}});
            SDL_Texture* image = texture(a->image, a->width * scale);
            SDL_SetTextureBlendMode(image, blendMode(skeleton_.slots[slot].blend));
            SDL_RenderGeometry(renderer_, image, vertices.data(), static_cast<int>(vertices.size()),
                               mesh.triangles.front().data(), static_cast<int>(mesh.triangles.size()) * 3);
        }
    }

private:
    SDL_BlendMode blendMode(Blend blend) const {
        switch (blend) {
            case Blend::Normal: return SDL_BLENDMODE_BLEND_PREMULTIPLIED;
            case Blend::Additive: return SDL_BLENDMODE_ADD_PREMULTIPLIED;
            case Blend::Multiply: return multiply_;
            case Blend::Screen: return screen_;
        }
        return SDL_BLENDMODE_BLEND_PREMULTIPLIED;
    }

    // SDL's renderer has no mipmaps, so each image is kept in halved sizes too and the one
    // closest to its size on screen is drawn. Shrinking the full image would leave jagged edges.
    SDL_Texture* texture(const std::string& image, double width) {
        std::vector<SDL_Texture*>& levels = textures_[image];
        if (levels.empty()) load(image, levels);
        float density = 1;
        SDL_FRect area{};
        if (SDL_GetRenderLogicalPresentationRect(renderer_, &area) && area.w > 0)
            density = area.w / kWidth;
        const double ratio = levels.front()->w / std::max(width * density, 1.0);
        const int level = static_cast<int>(std::lround(std::log2(std::max(ratio, 1.0))));
        return levels[std::min<size_t>(level, levels.size() - 1)];
    }

    void load(const std::string& image, std::vector<SDL_Texture*>& levels) {
        SDL_Surface* loaded = SDL_LoadSurface((folder_ / image).string().c_str());
        SDL_Surface* rgba = loaded ? SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32) : nullptr;
        SDL_DestroySurface(loaded);
        if (rgba) {
            SDL_PremultiplyAlpha(rgba->w, rgba->h, rgba->format, rgba->pixels, rgba->pitch, rgba->format, rgba->pixels,
                                 rgba->pitch, false);
            while (SDL_Texture* level = SDL_CreateTextureFromSurface(renderer_, rgba)) {
                levels.push_back(level);
                if (rgba->w < 16 || rgba->h < 16) break;
                SDL_Surface* half = SDL_ScaleSurface(rgba, rgba->w / 2, rgba->h / 2, SDL_SCALEMODE_LINEAR);
                if (!half) break;
                SDL_DestroySurface(rgba);
                rgba = half;
            }
            SDL_DestroySurface(rgba);
        }
        if (levels.empty()) throw std::runtime_error("cannot load " + image + ": " + SDL_GetError());
    }

    SDL_Renderer* renderer_;
    const Skeleton& skeleton_;
    std::filesystem::path folder_;
    std::map<std::string, std::vector<SDL_Texture*>> textures_;  // Largest first.
    SDL_BlendMode multiply_, screen_;
};

class Demo {
public:
    explicit Demo(const Skeleton& s) : skeleton_(s), hero_(s) {
        for (const Animation& a : s.animations) names_.push_back(a.name);
        const Pose setup = s.pose(nullptr, 0);
        const std::vector<Affine> world = worldTransforms(setup.bones);
        double top = 1, side = 1;
        for (size_t slot = 0; slot < setup.slots.size(); ++slot)
            if (const Attachment* a = s.attachment(static_cast<int>(slot), setup.slots[slot].attachment, kDefaultSkin))
                for (const Vec2 p : s.worldPoints(static_cast<int>(slot), *a, setup, world)) top = std::max(top, p.y), side = std::max(side, std::abs(p.x));
        scale_ = std::min(580 / top, 230 / side);  // Leaves room for raised arms.
        hero_.play(0, "idle", true);
        for (int i = 0; i < 50; ++i) {
            crowd_.emplace_back(s);
            crowd_.back().play(0, "idle", true);
            crowd_.back().update(i * 0.37);
        }
    }

    // A reaction: plays over the current pose and returns to idle by itself.
    void react(const std::string& name) {
        play(hero_, name);
        label_ = name;
    }
    const std::vector<std::string>& names() const { return names_; }
    bool has(const std::string& name) const { return skeleton_.findAnimation(name); }
    double duration(const std::string& name) const { return skeleton_.findAnimation(name)->duration; }
    void toggleCrowd() { showCrowd_ = !showCrowd_; }

    void update(double seconds) {
        time_ += seconds;
        for (const Player::Event& e : hero_.update(seconds)) {
            if (e.type == Player::Event::Type::Started) label_ = e.animation;
            if (e.type == Player::Event::Type::Key && e.key.name == "land") dust_ = 0;
        }
        dust_ += seconds;
        if (!showCrowd_) return;
        for (size_t i = 0; i < crowd_.size(); ++i) {
            crowd_[i].update(seconds);
            // A joy wave runs through the crowd.
            const double phase = std::fmod(time_ + 100 - static_cast<double>(i % 10) * 0.12 - static_cast<double>(i / 10) * 0.2, 2.6);
            if (phase < seconds) play(crowd_[i], i % 7 == 3 && has("wave") ? "wave" : has("joy") ? "joy" : "idle");
        }
    }

    void draw(SDL_Renderer* r, Renderer& characters) const {
        SDL_SetRenderDrawColor(r, 38, 34, 58, 255);
        SDL_RenderClear(r);
        const SDL_FColor top{0.36f, 0.30f, 0.86f, 1}, bottom{0.86f, 0.55f, 0.96f, 1};
        const SDL_Vertex corners[] = {{{0, 0}, top, {}}, {{kWidth, 0}, top, {}}, {{kWidth, kHeight}, bottom, {}}, {{0, kHeight}, bottom, {}}};
        const int sky[] = {0, 1, 2, 0, 2, 3};
        SDL_RenderGeometry(r, nullptr, corners, 4, sky, 6);
        if (showCrowd_) {
            for (size_t i = 0; i < crowd_.size(); ++i)
                characters.draw(crowd_[i].pose(), 63 + 66.0 * static_cast<double>(i % 10), 250 + 145.0 * static_cast<double>(i / 10), scale_ * 0.18);
            text(r, "50 characters, one skeleton", 60, 3);
            return;
        }
        const double ground = 730;
        const Pose pose = hero_.pose();
        const double height = pose.bones[0].y;
        ellipse(r, kWidth / 2.0, ground, 120 - height * 0.6, 20 - height * 0.1, {0.16f, 0.10f, 0.38f, 1});
        if (dust_ < 0.35)
            for (const double side : {-1.0, 1.0})
                ellipse(r, kWidth / 2.0 + side * (90 + dust_ * 260), ground - 4 - dust_ * 30, 16 * (1 - dust_ / 0.35), 11 * (1 - dust_ / 0.35),
                        {1, 0.95f, 1, 1});
        characters.draw(pose, kWidth / 2.0, ground, scale_);
        text(r, label_, 800, 5);
    }

private:
    static void play(Player& p, const std::string& name) {
        p.play(0, name, false, kFade);
        p.queue(0, "idle", true, kFade);
    }

    static void ellipse(SDL_Renderer* r, double x, double y, double rx, double ry, SDL_FColor color) {
        std::vector<SDL_Vertex> v;
        for (int i = 0; i < 40; ++i)
            for (const int k : {-1, i, i + 1}) {
                const double angle = k * 2 * SDL_PI_D / 40;
                v.push_back({{static_cast<float>(x + (k < 0 ? 0 : std::cos(angle) * rx)),
                              static_cast<float>(y + (k < 0 ? 0 : std::sin(angle) * ry))}, color, {}});
            }
        SDL_RenderGeometry(r, nullptr, v.data(), static_cast<int>(v.size()), nullptr, 0);
    }

    static void text(SDL_Renderer* r, const std::string& value, float y, float scale) {
        SDL_SetRenderScale(r, scale, scale);
        SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
        const float width = static_cast<float>(value.size()) * SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE;
        SDL_RenderDebugText(r, (kWidth / scale - width) / 2, y / scale, value.c_str());
        SDL_SetRenderScale(r, 1, 1);
    }

    const Skeleton& skeleton_;
    Player hero_;
    std::vector<std::string> names_;
    double scale_ = 1;  // Makes every character about equally tall.
    std::vector<Player> crowd_;
    std::string label_ = "idle";
    bool showCrowd_ = false;
    double time_ = 0, dust_ = 10;
};

void record(SDL_Renderer* renderer, Renderer& characters, Demo& demo, const std::filesystem::path& folder) {
    constexpr int fps = 30;
    // Frame -> what happens: every animation in turn, then sadness interrupted halfway
    // through by joy, and the crowd at the end.
    std::map<int, std::function<void()>> script;
    int end = 4 * fps;
    for (const std::string& name : demo.names()) {
        if (name == "idle") continue;
        script[end] = [&demo, name] { demo.react(name); };
        end += static_cast<int>((demo.duration(name) + 0.7) * fps);
    }
    if (demo.has("sad") && demo.has("joy")) {
        script[end] = [&] { demo.react("sad"); };
        script[end += 2 * fps] = [&] { demo.react("joy"); };
        end += 4 * fps;
    }
    script[end] = [&] { demo.toggleCrowd(); };
    end += 4 * fps;
    std::filesystem::create_directories(folder);
    for (int frame = 0; frame < end; ++frame) {
        if (const auto action = script.find(frame); action != script.end()) action->second();
        demo.update(1.0 / fps);
        demo.draw(renderer, characters);
        SDL_Surface* surface = SDL_RenderReadPixels(renderer, nullptr);
        char name[32];
        SDL_snprintf(name, sizeof name, "frame_%04d.png", frame);
        const bool ok = surface && SDL_SavePNG(surface, (folder / name).string().c_str());
        SDL_DestroySurface(surface);
        if (!ok) throw std::runtime_error(std::string("cannot save a frame: ") + SDL_GetError());
        SDL_RenderPresent(renderer);
    }
}

}  // namespace

int main(int argc, char** argv) try {
    const bool recording = argc == 4 && std::string(argv[2]) == "--record";
    if (argc != 2 && !recording) {
        std::cerr << "usage: kukla-demo <skeleton file> [--record <folder>]\n";
        return 2;
    }
    Document doc;
    doc.load(argv[1]);
    if (!doc.skeleton().findAnimation("idle")) throw std::runtime_error("the demo needs an animation named idle");

    if (recording) SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
    if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("Kukla demo: 1-9 animations, C crowd", kWidth, kHeight,
                                     (recording ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE) | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer))
        throw std::runtime_error(SDL_GetError());
    // Recordings are drawn at twice the size, whatever the display's density is.
    SDL_Texture* canvas = recording ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, 2 * kWidth, 2 * kHeight) : nullptr;
    if (recording && !SDL_SetRenderTarget(renderer, canvas)) throw std::runtime_error(SDL_GetError());
    SDL_SetRenderLogicalPresentation(renderer, kWidth, kHeight, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    {
        Renderer characters(renderer, doc.skeleton(), std::filesystem::path(argv[1]).parent_path());
        Demo demo(doc.skeleton());
        if (recording) {
            record(renderer, characters, demo, argv[3]);
        } else {
            SDL_SetRenderVSync(renderer, 1);
            Uint64 last = SDL_GetTicksNS();
            for (bool running = true; running;) {
                for (SDL_Event e; SDL_PollEvent(&e);) {
                    if (e.type == SDL_EVENT_QUIT) running = false;
                    if (e.type != SDL_EVENT_KEY_DOWN || e.key.repeat) continue;
                    const size_t number = e.key.key - SDLK_1;  // Wraps around for keys below 1.
                    if (e.key.key <= SDLK_9 && number < demo.names().size()) demo.react(demo.names()[number]);
                    if (e.key.key == SDLK_C) demo.toggleCrowd();
                }
                const Uint64 now = SDL_GetTicksNS();
                demo.update(std::min(static_cast<double>(now - last) / 1e9, 0.1));
                last = now;
                demo.draw(renderer, characters);
                SDL_RenderPresent(renderer);
            }
        }
    }
    SDL_DestroyTexture(canvas);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
} catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
}
