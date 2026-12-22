// Kukla [file] [--animation name] [--time seconds] [--screenshot out.png]
//       [--render out.png] [--frames count] [--size width height] [--chat message]
// --chat sends a message first and waits for the answer; use it with --screenshot.
// --screenshot saves the whole editor, --render only the character. Neither shows a window.
#include <SDL3/SDL.h>

#include <algorithm>
#include <stdexcept>
#include <string>

#include "editor.h"
#include "platform.h"

int main(int argc, char** argv) try {
    std::string file, shot, animation, chat;
    double time = 0;
    bool render = false;
    int frames = 1, width = 1440, height = 900;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--screenshot" && i + 1 < argc) shot = argv[++i];
        else if (arg == "--render" && i + 1 < argc) {
            render = true;
            shot = argv[++i];
        } else if (arg == "--frames" && i + 1 < argc) frames = std::clamp(std::stoi(argv[++i]), 1, 32);
        else if (arg == "--size" && i + 2 < argc) {
            width = std::clamp(std::stoi(argv[++i]), 64, 8192);
            height = std::clamp(std::stoi(argv[++i]), 64, 8192);
        } else if (arg == "--animation" && i + 1 < argc) animation = argv[++i];
        else if (arg == "--chat" && i + 1 < argc) chat = argv[++i];
        else if (arg == "--time" && i + 1 < argc) time = std::stod(argv[++i]);
        else file = arg;
    }
    kukla::Platform platform({.width = width, .height = height, .hidden = !shot.empty(), .persistLayout = shot.empty()});
    kukla::Editor editor(platform.window());
    if (!file.empty()) editor.open(file);
    if (!animation.empty()) {
        if (!editor.document().skeleton().findAnimation(animation))
            throw std::runtime_error("no animation named " + animation);
        editor.showAnimation(animation, time);
    }

    if (!chat.empty()) editor.sendChat(chat);
    if (!shot.empty()) {
        while (editor.agent().busy()) {
            platform.frame([&] { editor.draw(); });
            SDL_Delay(30);
        }
        if (!chat.empty()) SDL_Delay(600);  // Let the editor notice the last change to the file.
        // The docking layout needs a few frames to settle.
        for (int i = 0; i < 5; ++i) platform.frame([&] { render ? editor.drawRender(frames) : editor.draw(); });
        platform.screenshot(shot);
        return 0;
    }
    while (!editor.shouldQuit()) {
        platform.frame([&] { editor.draw(); });
        editor.drop(platform.takeDrops());
        if (platform.closeRequested()) {
            platform.clearCloseRequest();
            editor.requestQuit();
        }
    }
    return 0;
} catch (const std::exception& e) {
    SDL_Log("error: %s", e.what());
    return 1;
}
