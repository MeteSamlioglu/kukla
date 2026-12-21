// Drives the real editor in a hidden window with injected mouse and keyboard input.
#include "check.h"
#include "editor.h"
#include "platform.h"

using namespace kukla;

int main(int argc, char** argv) {
    Platform platform({.hidden = true, .persistLayout = false});
    Editor editor(platform.window());
    ImGuiIO& io = ImGui::GetIO();

    const auto step = [&](const std::function<void()>& input = {}) {
        platform.frame([&] { editor.draw(); }, input);
    };
    const auto drag = [&](Vec2 from, Vec2 to) {
        const ImVec2 a = editor.worldToScreen(from), b = editor.worldToScreen(to);
        step([&] { io.AddMousePosEvent(a.x, a.y); });
        step([&] { io.AddMouseButtonEvent(0, true); });
        for (int i = 1; i <= 10; ++i) {
            const float t = i / 10.0f;
            step([&] { io.AddMousePosEvent(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t); });
        }
        step([&] { io.AddMouseButtonEvent(0, false); });
        step();
    };
    // On macOS the physical key is Cmd, which ImGui reports to the editor as Ctrl.
    const ImGuiKey command = io.ConfigMacOSXBehaviors ? ImGuiMod_Super : ImGuiMod_Ctrl;
    const auto key = [&](ImGuiKey k, bool withCommand = false) {
        step([&] { io.AddKeyEvent(command, withCommand); io.AddKeyEvent(k, true); });
        step([&] { io.AddKeyEvent(k, false); io.AddKeyEvent(command, false); });
        step();
    };
    const auto near = [](double a, double b) { return std::abs(a - b) < 1.0; };
    const auto& bones = [&]() -> const std::vector<Bone>& { return editor.document().skeleton().bones; };

    for (int i = 0; i < 5; ++i) step();

    // Draw a root, then a child of it.
    key(ImGuiKey_B);
    drag({0, 100}, {0, 200});
    CHECK(bones().size() == 1 && bones()[0].name == "root");
    CHECK(near(bones()[0].length, 100) && near(bones()[0].rotation, 90));
    drag({0, 200}, {60, 200});
    CHECK(bones().size() == 2 && bones()[1].parent == 0);
    CHECK(near(bones()[1].x, 100) && near(bones()[1].y, 0) && near(bones()[1].rotation, -90));

    // Rotate the root past 180 degrees in one drag; the child follows.
    key(ImGuiKey_Q);
    drag({0, 150}, {0, 150});
    CHECK(editor.selection() == "root");
    key(ImGuiKey_E);
    drag({0, 150}, {-50, 100});
    CHECK(near(bones()[0].rotation, 180));
    drag({-50, 100}, {0, 50});
    CHECK(near(bones()[0].rotation, 270));
    const auto world = editor.document().skeleton().worldTransforms();
    CHECK(near(world[1].x, 0) && near(world[1].y, 0));

    // A whole drag is one undo step.
    key(ImGuiKey_Z, true);
    CHECK(near(bones()[0].rotation, 180));
    key(ImGuiKey_Z, true);
    CHECK(near(bones()[0].rotation, 90));

    // Move the child inside the rotated parent's space.
    editor.select("bone1");
    key(ImGuiKey_W);
    drag({30, 200}, {50, 230});
    const auto moved = editor.document().skeleton().worldTransforms();
    CHECK(near(moved[1].x, 20) && near(moved[1].y, 230));

    if (argc > 1) platform.screenshot(argv[1]);
    key(ImGuiKey_Delete);
    CHECK(bones().size() == 1);

    // Closing with unsaved changes must not quit right away.
    editor.requestQuit();
    step();
    CHECK(!editor.shouldQuit());

    std::cout << (failures ? "FAILED\n" : "ok\n");
    return failures != 0;
}
