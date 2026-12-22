// Drives the real editor in a hidden window with injected mouse and keyboard input.
#include <fstream>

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

    // In animation mode the same drag sets a key and leaves the setup pose alone.
    editor.select("root");
    key(ImGuiKey_E);
    Document withAnimation;
    withAnimation.executeAll(Json::parse(R"([
        {"op":"create_bone","name":"root","length":100,"y":100,"rotation":90},
        {"op":"create_animation","name":"wave","duration":2},
        {"op":"set_key","animation":"wave","bone":"root","channel":"rotation","time":0,"value":0}])"));
    const auto path = tempFile();
    withAnimation.save(path);
    editor.open(path);
    std::filesystem::remove(path);
    editor.select("root");
    editor.showAnimation("wave", 1);
    for (int i = 0; i < 3; ++i) step();
    drag({0, 150}, {50, 100});
    const auto& track = [&]() -> const Track& { return editor.document().skeleton().animations[0].tracks[0]; };
    CHECK(near(bones()[0].rotation, 90));
    CHECK(track().keys.size() == 2 && track().keys[1].time == 1 && near(track().keys[1].value, -90));

    // Drag that key from 1 s to 1.5 s on the first timeline row; undo is one step.
    const auto dragScreen = [&](ImVec2 a, ImVec2 b) {
        step([&] { io.AddMousePosEvent(a.x, a.y); });
        step([&] { io.AddMouseButtonEvent(0, true); });
        for (int i = 1; i <= 10; ++i)
            step([&] { io.AddMousePosEvent(a.x + (b.x - a.x) * i / 10, a.y + (b.y - a.y) * i / 10); });
        step([&] { io.AddMouseButtonEvent(0, false); });
        step();
    };
    const auto row = [&](double time) {
        ImVec2 p = editor.timelineToScreen(time);
        p.y += 20;
        return p;
    };
    dragScreen(row(1), row(1.5));
    CHECK(track().keys.size() == 2 && std::abs(track().keys[1].time - 1.5) < 0.02);
    key(ImGuiKey_Z, true);
    CHECK(track().keys.size() == 2 && track().keys[1].time == 1);

    // Space plays, the ruler scrubs.
    dragScreen(editor.timelineToScreen(0.2), editor.timelineToScreen(0.5));
    CHECK(std::abs(editor.time() - 0.5) < 0.02);
    key(ImGuiKey_Space);
    SDL_Delay(50);
    step();
    CHECK(editor.time() > 0.52);
    key(ImGuiKey_Space);
    dragScreen(row(1), row(1));

    if (argc > 1) platform.screenshot(argv[1]);
    // With a key selected, Delete removes the key, then the bone.
    key(ImGuiKey_Delete);
    CHECK(track().keys.size() == 1 && bones().size() == 1);
    key(ImGuiKey_Delete);
    CHECK(bones().empty());

    // Deform tool: drag one corner of a mesh in animation mode.
    withAnimation.executeAll(Json::parse(R"([
        {"op":"create_slot","name":"s","bone":"root","attachment":"m"},
        {"op":"set_attachment","slot":"s","name":"m","image":"none.png","width":100,"height":100},
        {"op":"grid_mesh","slot":"s","name":"m","columns":1,"rows":1}])"));
    withAnimation.save(path);
    editor.open(path);
    for (int i = 0; i < 4; ++i) step();
    editor.showAnimation("wave", 0.5);
    editor.selectSlot("s");
    editor.setDeformRadius(5);
    key(ImGuiKey_R);
    // The bone points up, so the mesh corner (-50,-50) sits at (50, 50) in the world.
    drag({50, 50}, {80, 40});
    {
        const auto& deforms = editor.document().skeleton().animations[0].deforms;
        CHECK(deforms.size() == 1 && deforms[0].keys.size() == 1 && deforms[0].keys[0].time == 0.5);
        const Pose pose = editor.document().skeleton().pose(&editor.document().skeleton().animations[0], 0.5);
        const auto points = editor.document().skeleton().worldPoints(
            0, *editor.document().skeleton().attachment(0, "m", ""), pose, worldTransforms(pose.bones));
        CHECK(near(points[0].x, 80) && near(points[0].y, 40));
        CHECK(near(points[1].x, 50) && near(points[1].y, 150));
    }
    key(ImGuiKey_Z, true);
    CHECK(editor.document().skeleton().animations[0].deforms.empty());

    // Weights tool: one stroke over the right half of a bar gives it to the second bone.
    {
        Document bar;
        bar.executeAll(Json::parse(R"([
            {"op":"create_bone","name":"a","length":100},
            {"op":"create_bone","name":"b","parent":"a","x":100,"length":100},
            {"op":"create_slot","name":"bar","bone":"a","attachment":"bar"},
            {"op":"set_attachment","slot":"bar","name":"bar","image":"none.png","width":200,"height":40,"x":100},
            {"op":"grid_mesh","slot":"bar","name":"bar","columns":4,"rows":1}])"));
        bar.save(path);
        editor.open(path);
        for (int i = 0; i < 4; ++i) step();
        const auto weight = [&](int point, const char* bone) {
            const Skeleton& s = editor.document().skeleton();
            const Mesh& mesh = s.attachment(0, "bar", "")->mesh;
            if (mesh.weights.empty()) return s.slots[0].bone == s.find(bone) ? 1.0 : 0.0;
            for (const Influence& i : mesh.weights[point])
                if (i.bone == s.find(bone)) return i.weight;
            return 0.0;
        };
        editor.selectSlot("bar");
        editor.setPaintBone("b");
        editor.setDeformRadius(45);
        editor.setBrush(Editor::Brush::Add, 1);
        key(ImGuiKey_P);
        const size_t undos = editor.document().undoCount();
        drag({200, -20}, {200, 20});
        CHECK(weight(4, "b") > 0.99 && weight(9, "b") > 0.99);
        CHECK(weight(0, "b") == 0 && weight(2, "b") == 0);
        CHECK(editor.document().undoCount() == undos + 1);
        // Smoothing spreads it to the neighbours, removing gives it back to the slot's bone.
        editor.setBrush(Editor::Brush::Smooth, 1);
        drag({150, -20}, {150, 20});
        CHECK(weight(3, "b") > 0.1 && weight(3, "b") < 0.9);
        CHECK(std::abs(weight(3, "a") + weight(3, "b") - 1) < 0.001);
        editor.setBrush(Editor::Brush::Remove, 1);
        drag({200, -20}, {200, 20});
        CHECK(weight(4, "b") < 0.01 && weight(4, "a") > 0.99);
        key(ImGuiKey_Q);
    }

    // Mesh tool: add a point, move it, take it out again; a drag is one undo step.
    {
        Document square;
        square.executeAll(Json::parse(R"([
            {"op":"create_bone","name":"a","length":50},
            {"op":"create_slot","name":"q","bone":"a","attachment":"q"},
            {"op":"set_attachment","slot":"q","name":"q","image":"none.png","width":200,"height":200},
            {"op":"grid_mesh","slot":"q","name":"q","columns":1,"rows":1}])"));
        square.save(path);
        editor.open(path);
        for (int i = 0; i < 4; ++i) step();
        editor.selectSlot("q");
        key(ImGuiKey_T);
        const auto mesh = [&]() -> const Mesh& { return editor.document().skeleton().attachment(0, "q", "")->mesh; };
        const size_t undos = editor.document().undoCount();
        drag({20, 50}, {40, 60});
        CHECK(mesh().points.size() == 5 && near(mesh().points[4].x, 40) && near(mesh().points[4].y, 60));
        CHECK(editor.document().undoCount() == undos + 1);
        drag({40, 60}, {40, 180});  // Stops before the mesh folds over.
        CHECK(mesh().points.size() == 5 && mesh().points[4].y < 100);
        key(ImGuiKey_Delete);
        CHECK(mesh().points.size() == 4 && editor.document().skeleton().slots.size() == 1);
        key(ImGuiKey_Q);
    }

    // Layers land where they were drawn: from a Photoshop file and from images with the full canvas.
    {
        const auto folder = std::filesystem::path(tempFile()).replace_extension("");
        std::filesystem::create_directories(folder);
        std::string psd;
        const auto number = [](uint32_t v, int bytes) { std::string s; while (bytes--) s += static_cast<char>(v >> (8 * bytes)); return s; };
        // name, left, top, width, height, flags, divider, packed. The layers of a hidden group stay out.
        struct L { const char* name; int x, y, w, h, flags, divider; bool packed; };
        const L layers[] = {{"back", 10, 20, 30, 40, 0, 0, false}, {"</Layer group>", 0, 0, 0, 0, 0, 3, false}, {"secret", 0, 0, 5, 5, 0, 0, false},
                            {"group", 0, 0, 0, 0, 2, 1, false}, {"kol/sol", 50, 60, 200, 8, 0, 0, true}, {"off", 1, 1, 4, 4, 2, 0, false}};
        std::string records, data;
        for (const L& l : layers) {
            std::string planes;
            records += number(l.y, 4) + number(l.x, 4) + number(l.y + l.h, 4) + number(l.x + l.w, 4) + number(4, 2);
            for (const int id : {-1, 0, 1, 2}) {
                std::string plane = number(l.packed, 2);
                const char value = static_cast<char>(id < 0 ? 255 : 50 * (id + 1));
                if (l.packed) {
                    for (int y = 0; y < l.h; ++y) plane += number(4, 2);
                    for (int y = 0; y < l.h; ++y) plane += std::string{static_cast<char>(-127), value, static_cast<char>(-(l.w - 128 - 1)), value};
                } else {
                    plane += std::string(static_cast<size_t>(l.w) * l.h, value);
                }
                records += number(id, 2) + number(static_cast<uint32_t>(plane.size()), 4);
                planes += plane;
            }
            data += planes;
            const std::string name = l.name;
            std::string extra = number(0, 4) + number(0, 4) + static_cast<char>(name.size()) + name;
            while ((extra.size() - 8) % 4) extra += '\0';
            if (l.divider) extra += "8BIMlsct" + number(4, 4) + number(l.divider, 4);
            records += "8BIMnorm" + number(255, 1) + number(0, 1) + number(l.flags, 1) + number(0, 1) + number(static_cast<uint32_t>(extra.size()), 4) + extra;
        }
        std::string info = number(std::size(layers), 2) + records + data;
        if (info.size() % 2) info += '\0';
        const std::string section = number(static_cast<uint32_t>(info.size()), 4) + info + number(0, 4);
        psd = "8BPS" + number(1, 2) + std::string(6, '\0') + number(3, 2) + number(300, 4) + number(400, 4) + number(8, 2) + number(3, 2) +
              number(0, 4) + number(0, 4) + number(static_cast<uint32_t>(section.size()), 4) + section;
        std::ofstream(folder / "queen.psd", std::ios::binary) << psd;
        Document empty;
        empty.save(folder / "test.kukla.json");
        editor.open(folder / "test.kukla.json");
        editor.drop({folder / "queen.psd"});
        step();
        const Skeleton& s = editor.document().skeleton();
        CHECK(s.slots.size() == 2 && s.slots[0].name == "back" && s.slots[1].name == "kol_sol");
        const auto middle = [&](int slot) { const Affine a = s.worldTransforms()[s.slots[slot].bone] * s.attachment(slot, s.slots[slot].attachment, "")->placement(); return Vec2{a.x, a.y}; };
        CHECK(near(middle(0).x, 25 - 200) && near(middle(0).y, 300 - 40));
        CHECK(near(middle(1).x, 150 - 200) && near(middle(1).y, 300 - 64));
        CHECK(std::filesystem::exists(folder / "queen" / "kol_sol.png"));

        // The same bone, turned: images stay upright and in place. Undo is one step.
        std::vector<std::filesystem::path> files;
        for (int i = 0; i < 2; ++i) {
            SDL_Surface* canvas = SDL_CreateSurface(100, 100, SDL_PIXELFORMAT_RGBA32);
            const SDL_Rect part{10 + 50 * i, 20, 20, 30};
            SDL_FillSurfaceRect(canvas, &part, 0xFFFFFFFF);
            files.push_back(folder / (i ? "b.png" : "a.png"));
            SDL_SavePNG(canvas, files.back().string().c_str());
            SDL_DestroySurface(canvas);
        }
        editor.importLayers(files);
        CHECK(s.slots.size() == 4 && near(middle(2).x, 20 - 50) && near(middle(3).x, 70 - 50) && near(middle(3).y, 65));
        key(ImGuiKey_Z, true);
        CHECK(editor.document().skeleton().slots.size() == 2);
        std::filesystem::resize_file(folder / "queen.psd", psd.size() / 2);
        CHECK_THROWS(editor.importLayers({folder / "queen.psd"}));
        std::filesystem::remove_all(folder);
    }

    // Several keys at once: a box selects them, they move together, and copies can be mirrored.
    {
        Document pair;
        pair.executeAll(Json::parse(R"([
            {"op":"create_bone","name":"body","length":50,"rotation":90},
            {"op":"create_bone","name":"arm_left","parent":"body","y":20,"length":50},
            {"op":"create_bone","name":"arm_right","parent":"body","y":-20,"length":50},
            {"op":"create_animation","name":"wave","duration":2},
            {"op":"set_key","animation":"wave","bone":"arm_left","channel":"rotation","time":0.2,"value":10},
            {"op":"set_key","animation":"wave","bone":"arm_left","channel":"rotation","time":0.4,"value":30},
            {"op":"set_key","animation":"wave","bone":"arm_left","channel":"y","time":0.4,"value":5},
            {"op":"set_key","animation":"wave","bone":"arm_left","channel":"rotation","time":1.8,"value":0}])"));
        pair.save(path);
        editor.open(path);
        editor.showAnimation("wave", 0);
        for (int i = 0; i < 4; ++i) step();
        const auto at = [&](int row, double time) { ImVec2 p = editor.timelineToScreen(time); return ImVec2{p.x, p.y + 20.0f * static_cast<float>(row)}; };
        const auto& tracks = [&]() -> const std::vector<Track>& { return editor.document().skeleton().animations[0].tracks; };
        dragScreen({at(1, 0.05).x, at(1, 0).y - 8}, {at(2, 0.6).x, at(2, 0).y + 8});
        CHECK(editor.selectedKeys() == 3);
        const size_t undos = editor.document().undoCount();
        dragScreen(at(1, 0.4), at(1, 0.7));
        CHECK(near(tracks()[0].keys[0].time * 100, 50) && near(tracks()[0].keys[1].time * 100, 70) && near(tracks()[1].keys[0].time * 100, 70));
        CHECK(tracks()[0].keys[2].time == 1.8 && editor.document().undoCount() == undos + 1);
        key(ImGuiKey_C, true);
        editor.showAnimation("wave", 1);
        editor.pasteKeys(true);
        step();
        CHECK(tracks().size() == 4 && tracks()[2].target == 2 && editor.selectedKeys() == 3);
        CHECK(tracks()[2].keys.size() == 2 && tracks()[2].keys[0].time == 1 && tracks()[2].keys[1].value == -30);
        CHECK(tracks()[3].keys[0].value == -5);
        key(ImGuiKey_Delete);
        CHECK(tracks().size() == 2 && editor.document().skeleton().bones.size() == 3);
        // Onto another bone, as it is.
        dragScreen({at(1, 0.4).x, at(1, 0).y - 8}, {at(1, 0.9).x, at(1, 0).y + 8});
        editor.copyKeys();
        editor.select("body");
        editor.pasteKeys(false);
        CHECK(tracks().size() == 3 && tracks()[2].target == 0 && tracks()[2].keys[1].value == 30);
        key(ImGuiKey_A, true);
        CHECK(editor.selectedKeys() == 6);

        // Graph: a key moves in time and value at once, and a drag is one undo step.
        editor.select("body");
        editor.showGraph(true);
        for (int i = 0; i < 3; ++i) step();
        const size_t before = editor.document().undoCount();
        const Key grabbed = tracks()[2].keys[1];
        const ImVec2 to = editor.graphToScreen(1.6, 20);
        dragScreen(editor.graphToScreen(grabbed.time, grabbed.value), to);
        CHECK(std::abs(tracks()[2].keys[1].time - 1.6) < 0.02 && std::abs(tracks()[2].keys[1].value - 20) < 0.5);
        CHECK(editor.document().undoCount() == before + 1);
        editor.showGraph(false);
    }

    // Another program edits the open file: the editor follows, and undo brings it back.
    withAnimation.save(path);
    editor.open(path);
    step();
    Document other;
    other.load(path);
    other.execute({{"op", "set_bone"}, {"name", "root"}, {"length", 42}});
    SDL_Delay(20);
    other.save(path);
    SDL_Delay(600);
    step();
    CHECK(near(bones()[0].length, 42) && !editor.document().dirty());
    key(ImGuiKey_Z, true);
    CHECK(near(bones()[0].length, 100));

    // Chat: the agent edits the file through its tools, and its work can be undone at once.
    SDL_setenv_unsafe("KUKLA_CLAUDE", KUKLA_FAKE_CLAUDE, 1);
    const auto chat = [&](const char* text) {
        editor.sendChat(text);
        CHECK(editor.agent().busy());
        for (int i = 0; i < 1000 && editor.agent().busy(); ++i) {
            SDL_Delay(10);
            step();
        }
        CHECK(!editor.agent().busy());
        SDL_Delay(600);
        step();
        return editor.agent().messages().back().text;
    };
    CHECK(chat("longer root") == "done");
    CHECK(near(bones()[0].length, 77) && !editor.document().dirty());
    editor.undoChat();
    CHECK(near(bones()[0].length, 100) && !editor.document().dirty());
    CHECK(chat("again") == "resumed");
    CHECK(chat("fail") == "plain text problem\n");
    CHECK(editor.agent().messages().back().kind == Agent::Message::Kind::Error);
    if (argc > 2) platform.screenshot(argv[2]);
    editor.select("root");
    std::filesystem::remove(path);

    // Closing with unsaved changes must not quit right away.
    key(ImGuiKey_Delete);
    editor.requestQuit();
    step();
    CHECK(!editor.shouldQuit());

    std::cout << (failures ? "FAILED\n" : "ok\n");
    return failures != 0;
}
