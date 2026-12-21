// kukla [file] [--screenshot out.png]
#include <SDL3/SDL.h>

#include <exception>
#include <string>

#include "editor.h"
#include "platform.h"

int main(int argc, char** argv) try {
    std::string file, shot;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--screenshot" && i + 1 < argc) shot = argv[++i];
        else file = arg;
    }
    kukla::Platform platform({.hidden = !shot.empty(), .persistLayout = shot.empty()});
    kukla::Editor editor(platform.window());
    if (!file.empty()) editor.open(file);

    if (!shot.empty()) {
        // The docking layout needs a few frames to settle.
        for (int i = 0; i < 5; ++i) platform.frame([&] { editor.draw(); });
        platform.screenshot(shot);
        return 0;
    }
    while (!editor.shouldQuit()) {
        platform.frame([&] { editor.draw(); });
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
