#include "editor.h"

#include <SDL3/SDL.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kukla {
namespace {

constexpr double kDegrees = 180.0 / std::numbers::pi;
constexpr float kPickRadius = 8;

double round2(double v) { return std::round(v * 100) / 100; }

float segmentDistance(ImVec2 p, ImVec2 a, ImVec2 b) {
    const float dx = b.x - a.x, dy = b.y - a.y;
    const float len2 = dx * dx + dy * dy;
    const float t =
        len2 > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2, 0.0f, 1.0f) : 0;
    return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}

}  // namespace

Editor::Editor(SDL_Window* window) : window_(window) {}

// ---------------------------------------------------------------- editing

void Editor::attempt(const std::function<void()>& action) {
    try {
        action();
    } catch (const std::exception& e) {
        error_ = e.what();
    }
}

void Editor::execute(const Json& command, const std::string& mergeKey) {
    attempt([&] { doc_.execute(command, mergeKey); });
}

void Editor::undo() {
    doc_.undo();
    if (doc_.skeleton().find(selected_) < 0) selected_.clear();
}

void Editor::redo() {
    doc_.redo();
    if (doc_.skeleton().find(selected_) < 0) selected_.clear();
}

std::string Editor::uniqueName() const {
    if (doc_.skeleton().bones.empty()) return "root";
    for (int i = 1;; ++i) {
        std::string name = "bone" + std::to_string(i);
        if (doc_.skeleton().find(name) < 0) return name;
    }
}

void Editor::createChild() {
    const int parent = doc_.skeleton().find(selected_);
    const std::string name = uniqueName();
    Json command{{"op", "create_bone"}, {"name", name}, {"length", 50}};
    if (parent >= 0) {
        command["parent"] = selected_;
        command["x"] = doc_.skeleton().bones[parent].length;
    }
    execute(command);
    if (doc_.skeleton().find(name) >= 0) selected_ = name;
}

void Editor::deleteSelected() {
    const int index = doc_.skeleton().find(selected_);
    if (index < 0) return;
    const int parent = doc_.skeleton().bones[index].parent;
    const std::string next = parent >= 0 ? doc_.skeleton().bones[parent].name : "";
    execute({{"op", "delete_bone"}, {"name", selected_}});
    selected_ = next;
}

// ---------------------------------------------------------------- files

void Editor::open(const std::filesystem::path& path) {
    doc_.load(path);
    selected_.clear();
}

void Editor::showDialog(Dialog dialog) {
    struct Request {
        std::shared_ptr<DialogResult> result;
        Dialog dialog;
    };
    static constexpr SDL_DialogFileFilter filters[] = {{"Kukla skeleton", "json"}};
    const auto callback = [](void* data, const char* const* files, int) {
        const std::unique_ptr<Request> request(static_cast<Request*>(data));
        const std::lock_guard lock(request->result->mutex);
        if (!files) {
            request->result->error = SDL_GetError();
        } else if (files[0]) {
            request->result->path = {request->dialog, files[0]};
        }
    };
    auto* request = new Request{dialog_, dialog};
    if (dialog == Dialog::Open)
        SDL_ShowOpenFileDialog(callback, request, window_, filters, 1, nullptr, false);
    else
        SDL_ShowSaveFileDialog(callback, request, window_, filters, 1, nullptr);
}

void Editor::pollDialog() {
    std::optional<std::pair<Dialog, std::string>> path;
    {
        const std::lock_guard lock(dialog_->mutex);
        path.swap(dialog_->path);
        if (!dialog_->error.empty()) error_ = std::exchange(dialog_->error, {});
    }
    if (!path) return;
    attempt([&] {
        if (path->first == Dialog::Open) open(path->second);
        else doc_.save(path->second);
    });
}

void Editor::save() {
    if (doc_.path().empty()) showDialog(Dialog::Save);
    else attempt([&] { doc_.save(doc_.path()); });
}

void Editor::confirmDiscard(std::function<void()> next) {
    if (!doc_.dirty()) return next();
    afterDiscard_ = std::move(next);
    openDiscard_ = true;
}

void Editor::requestQuit() {
    confirmDiscard([this] { quit_ = true; });
}

// ---------------------------------------------------------------- frame

void Editor::draw() {
    pollDialog();
    shortcuts();
    menuBar();
    dockspace();
    treePanel();
    inspectorPanel();
    viewportPanel();
    modals();
    updateTitle();
}

void Editor::shortcuts() {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) return;
    // ImGui maps Cmd to Ctrl on macOS.
    const auto chord = [](ImGuiKeyChord key) { return ImGui::IsKeyChordPressed(key); };
    if (chord(ImGuiMod_Ctrl | ImGuiKey_Z)) undo();
    if (chord(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z)) redo();
    if (chord(ImGuiMod_Ctrl | ImGuiKey_S)) save();
    if (chord(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S)) showDialog(Dialog::Save);
    if (chord(ImGuiMod_Ctrl | ImGuiKey_O)) confirmDiscard([this] { showDialog(Dialog::Open); });
    if (dragging_) return;
    if (chord(ImGuiKey_Delete) || chord(ImGuiKey_Backspace)) deleteSelected();
    if (chord(ImGuiKey_Q)) tool_ = Tool::Select;
    if (chord(ImGuiKey_W)) tool_ = Tool::Move;
    if (chord(ImGuiKey_E)) tool_ = Tool::Rotate;
    if (chord(ImGuiKey_B)) tool_ = Tool::Create;
}

void Editor::menuBar() {
    if (!ImGui::BeginMainMenuBar()) return;
#ifdef __APPLE__
#define KUKLA_MOD "Cmd+"
#else
#define KUKLA_MOD "Ctrl+"
#endif
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New")) confirmDiscard([this] { doc_ = Document{}; selected_.clear(); });
        if (ImGui::MenuItem("Open...", KUKLA_MOD "O"))
            confirmDiscard([this] { showDialog(Dialog::Open); });
        if (ImGui::MenuItem("Save", KUKLA_MOD "S")) save();
        if (ImGui::MenuItem("Save As...", KUKLA_MOD "Shift+S")) showDialog(Dialog::Save);
        ImGui::Separator();
        if (ImGui::MenuItem("Quit")) requestQuit();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
        if (ImGui::MenuItem("Undo", KUKLA_MOD "Z", false, doc_.canUndo())) undo();
        if (ImGui::MenuItem("Redo", KUKLA_MOD "Shift+Z", false, doc_.canRedo())) redo();
        ImGui::Separator();
        if (ImGui::MenuItem("Add Bone")) createChild();
        if (ImGui::MenuItem("Delete Bone", "Del", false, !selected_.empty())) deleteSelected();
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

void Editor::dockspace() {
    const ImGuiID id = ImGui::GetID("MainDock");
    if (!ImGui::DockBuilderGetNode(id)) {
        ImGui::DockBuilderAddNode(id, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(id, ImGui::GetMainViewport()->WorkSize);
        ImGuiID center = id;
        ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.24f, nullptr, &center);
        const ImGuiID bottom = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.5f, nullptr, &right);
        ImGui::DockBuilderDockWindow("Viewport", center);
        ImGui::DockBuilderDockWindow("Tree", right);
        ImGui::DockBuilderDockWindow("Properties", bottom);
        ImGui::DockBuilderFinish(id);
    }
    ImGui::DockSpaceOverViewport(id);
}

void Editor::updateTitle() {
    std::string title = doc_.path().empty() ? "Untitled" : doc_.path().filename().string();
    title += doc_.dirty() ? " * - Kukla" : " - Kukla";
    if (title == title_) return;
    title_ = title;
    SDL_SetWindowTitle(window_, title.c_str());
}

void Editor::modals() {
    if (!error_.empty() && !ImGui::IsPopupOpen("Error")) ImGui::OpenPopup("Error");
    if (ImGui::BeginPopupModal("Error", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(error_.c_str());
        if (ImGui::Button("OK")) {
            error_.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (std::exchange(openDiscard_, false)) ImGui::OpenPopup("Unsaved changes");
    if (ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Your changes have not been saved.");
        if (ImGui::Button("Cancel")) {
            afterDiscard_ = {};
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Discard changes")) {
            ImGui::CloseCurrentPopup();
            std::exchange(afterDiscard_, {})();
        }
        ImGui::EndPopup();
    }
}

// ---------------------------------------------------------------- panels

void Editor::treePanel() {
    if (ImGui::Begin("Tree")) {
        if (ImGui::Button("Add Bone")) createChild();
        ImGui::SameLine();
        ImGui::BeginDisabled(selected_.empty());
        if (ImGui::Button("Delete")) deleteSelected();
        ImGui::EndDisabled();
        ImGui::Separator();
        for (int i = 0; i < static_cast<int>(doc_.skeleton().bones.size()); ++i)
            if (doc_.skeleton().bones[i].parent < 0) treeNode(i);
    }
    ImGui::End();
}

void Editor::treeNode(int index) {
    const auto& bones = doc_.skeleton().bones;
    const Bone& bone = bones[index];
    const bool leaf = std::none_of(bones.begin(), bones.end(),
                                   [&](const Bone& b) { return b.parent == index; });
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_OpenOnArrow |
                               ImGuiTreeNodeFlags_SpanAvailWidth;
    if (leaf) flags |= ImGuiTreeNodeFlags_Leaf;
    if (bone.name == selected_) flags |= ImGuiTreeNodeFlags_Selected;
    ImGui::PushID(index);
    const bool open = ImGui::TreeNodeEx("bone", flags, "%s", bone.name.c_str());
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) selected_ = bone.name;
    if (open) {
        for (int i = index + 1; i < static_cast<int>(bones.size()); ++i)
            if (bones[i].parent == index) treeNode(i);
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void Editor::inspectorPanel() {
    if (ImGui::Begin("Properties")) {
        const int index = doc_.skeleton().find(selected_);
        if (index < 0) {
            ImGui::TextDisabled("Select a bone to edit it.");
        } else {
            const Bone bone = doc_.skeleton().bones[index];
            if (renameFor_ != bone.name) {
                renameFor_ = bone.name;
                renameText_ = bone.name;
            }
            ImGui::PushItemWidth(-90);
            ImGui::InputText("Name", &renameText_);
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                const std::string to = renameText_;
                execute({{"op", "rename_bone"}, {"name", bone.name}, {"to", to}});
                if (doc_.skeleton().find(to) >= 0 && doc_.skeleton().find(bone.name) < 0) selected_ = to;
                renameFor_.clear();
            }
            const auto field = [&](const char* label, const char* key, double value, float speed) {
                if (ImGui::DragScalar(label, ImGuiDataType_Double, &value, speed, nullptr, nullptr, "%.2f") &&
                    std::isfinite(value)) {
                    if (std::string_view(key) == "length") value = std::max(value, 0.0);
                    execute({{"op", "set_bone"}, {"name", selected_}, {key, value}},
                            selected_ + "." + key);
                }
                if (ImGui::IsItemDeactivated()) doc_.endMerge();
            };
            ImGui::SeparatorText("Transform");
            field("X", "x", bone.x, 0.5f);
            field("Y", "y", bone.y, 0.5f);
            field("Rotation", "rotation", bone.rotation, 0.5f);
            field("Scale X", "scaleX", bone.scaleX, 0.01f);
            field("Scale Y", "scaleY", bone.scaleY, 0.01f);
            field("Shear X", "shearX", bone.shearX, 0.5f);
            field("Shear Y", "shearY", bone.shearY, 0.5f);
            ImGui::SeparatorText("Bone");
            field("Length", "length", bone.length, 0.5f);
            ImGui::PopItemWidth();
        }
    }
    ImGui::End();
}

// ---------------------------------------------------------------- viewport

ImVec2 Editor::worldToScreen(Vec2 w) const {
    return {static_cast<float>(viewPos_.x + viewSize_.x * 0.5 + (w.x - center_.x) * zoom_),
            static_cast<float>(viewPos_.y + viewSize_.y * 0.5 - (w.y - center_.y) * zoom_)};
}

Vec2 Editor::screenToWorld(ImVec2 s) const {
    return {center_.x + (s.x - viewPos_.x - viewSize_.x * 0.5) / zoom_,
            center_.y - (s.y - viewPos_.y - viewSize_.y * 0.5) / zoom_};
}

int Editor::boneAt(ImVec2 mouse, const std::vector<Affine>& world) const {
    int best = -1;
    float bestDistance = kPickRadius;
    for (size_t i = 0; i < world.size(); ++i) {
        const ImVec2 a = worldToScreen({world[i].x, world[i].y});
        const ImVec2 b = worldToScreen(world[i].apply({doc_.skeleton().bones[i].length, 0}));
        const float distance = segmentDistance(mouse, a, b);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = static_cast<int>(i);
        }
    }
    return best;
}

void Editor::viewportPanel() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const bool visible = ImGui::Begin("Viewport", nullptr,
                                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (visible) {
        viewPos_ = ImGui::GetCursorScreenPos();
        viewSize_ = ImGui::GetContentRegionAvail();
        viewSize_.x = std::max(viewSize_.x, 1.0f);
        viewSize_.y = std::max(viewSize_.y, 1.0f);

        ImGui::SetNextItemAllowOverlap();
        ImGui::InvisibleButton("canvas", viewSize_,
                               ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                                   ImGuiButtonFlags_MouseButtonMiddle);
        const bool hovered = ImGui::IsItemHovered();
        const ImGuiIO& io = ImGui::GetIO();
        if (ImGui::IsItemActive() && (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0) ||
                                      ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0))) {
            center_.x -= io.MouseDelta.x / zoom_;
            center_.y += io.MouseDelta.y / zoom_;
        }
        if (hovered && io.MouseWheel != 0) {
            // Zoom around the mouse position.
            const Vec2 before = screenToWorld(io.MousePos);
            zoom_ = std::clamp(zoom_ * std::pow(1.15, io.MouseWheel), 0.05, 50.0);
            const Vec2 after = screenToWorld(io.MousePos);
            center_.x += before.x - after.x;
            center_.y += before.y - after.y;
        }

        auto world = doc_.skeleton().worldTransforms();
        const int hoveredBone = hovered && !dragging_ ? boneAt(io.MousePos, world) : -1;
        handleTool(world, hoveredBone, hovered);
        world = doc_.skeleton().worldTransforms();  // The tool may have edited the skeleton.

        ImDrawList* list = ImGui::GetWindowDrawList();
        const ImVec2 end{viewPos_.x + viewSize_.x, viewPos_.y + viewSize_.y};
        list->PushClipRect(viewPos_, end, true);
        double step = 10;
        while (step * zoom_ < 25) step *= 5;
        const Vec2 min = screenToWorld({viewPos_.x, end.y}), max = screenToWorld({end.x, viewPos_.y});
        for (double x = std::ceil(min.x / step) * step; x <= max.x; x += step) {
            const float sx = worldToScreen({x, 0}).x;
            list->AddLine({sx, viewPos_.y}, {sx, end.y}, IM_COL32(255, 255, 255, 14));
        }
        for (double y = std::ceil(min.y / step) * step; y <= max.y; y += step) {
            const float sy = worldToScreen({0, y}).y;
            list->AddLine({viewPos_.x, sy}, {end.x, sy}, IM_COL32(255, 255, 255, 14));
        }
        const ImVec2 origin = worldToScreen({0, 0});
        list->AddLine({viewPos_.x, origin.y}, {end.x, origin.y}, IM_COL32(220, 90, 90, 130));
        list->AddLine({origin.x, viewPos_.y}, {origin.x, end.y}, IM_COL32(100, 200, 110, 130));
        drawSkeleton(list, world, hoveredBone < static_cast<int>(world.size()) ? hoveredBone : -1);
        if (dragging_ && tool_ == Tool::Create)
            list->AddLine(worldToScreen(dragWorld_), io.MousePos, IM_COL32(255, 200, 80, 255), 3);
        list->PopClipRect();

        ImGui::SetCursorScreenPos({viewPos_.x + 10, viewPos_.y + 10});
        const auto toolButton = [&](const char* label, Tool tool) {
            if (ImGui::RadioButton(label, tool_ == tool)) tool_ = tool;
            ImGui::SameLine();
        };
        toolButton("Select (Q)", Tool::Select);
        toolButton("Move (W)", Tool::Move);
        toolButton("Rotate (E)", Tool::Rotate);
        toolButton("Create bone (B)", Tool::Create);
        ImGui::TextDisabled("%.0f%%", zoom_ * 100);
    }
    ImGui::End();
}

void Editor::handleTool(const std::vector<Affine>& world, int hovered, bool viewHovered) {
    const Vec2 mouse = screenToWorld(ImGui::GetIO().MousePos);
    const int index = doc_.skeleton().find(selected_);
    // Transform of the selected bone's parent; edits happen in this space.
    Affine parent;
    if (index >= 0 && doc_.skeleton().bones[index].parent >= 0)
        parent = world[doc_.skeleton().bones[index].parent];

    const auto mouseAngle = [&] {
        const Vec2 p = parent.inverse().apply(mouse);
        const Bone& bone = doc_.skeleton().bones[index];
        return std::atan2(p.y - bone.y, p.x - bone.x) * kDegrees;
    };

    if (viewHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (tool_ == Tool::Create) {
            dragging_ = true;
            dragWorld_ = mouse;
        } else if (tool_ == Tool::Select || index < 0) {
            selected_ = hovered >= 0 ? doc_.skeleton().bones[hovered].name : "";
        } else if (hovered >= 0 && hovered != index) {
            selected_ = doc_.skeleton().bones[hovered].name;
        } else if (parent.invertible()) {
            dragging_ = true;
            dragGrab_ = {world[index].x - mouse.x, world[index].y - mouse.y};
            dragAngle_ = mouseAngle();
            dragRotation_ = doc_.skeleton().bones[index].rotation;
        }
        return;
    }
    if (!dragging_) return;

    if (tool_ == Tool::Create) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) return;
        dragging_ = false;
        // The new bone becomes a child of the selected one, drawn where the user dragged.
        const Affine base = index >= 0 ? world[index] : Affine{};
        const double drawn = std::hypot(mouse.x - dragWorld_.x, mouse.y - dragWorld_.y) * zoom_;
        if (drawn < 4 || !base.invertible()) return;
        const Vec2 a = base.inverse().apply(dragWorld_), b = base.inverse().apply(mouse);
        const std::string name = uniqueName();
        Json command{{"op", "create_bone"}, {"name", name}};
        if (index >= 0) command["parent"] = selected_;
        command["length"] = round2(std::hypot(b.x - a.x, b.y - a.y));
        command["x"] = round2(a.x);
        command["y"] = round2(a.y);
        command["rotation"] = round2(std::atan2(b.y - a.y, b.x - a.x) * kDegrees);
        execute(command);
        if (doc_.skeleton().find(name) >= 0) selected_ = name;
        return;
    }

    if (index < 0 || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        dragging_ = false;
        doc_.endMerge();
        return;
    }
    if (ImGui::GetIO().MouseDelta.x == 0 && ImGui::GetIO().MouseDelta.y == 0) return;
    if (tool_ == Tool::Move) {
        const Vec2 p = parent.inverse().apply({mouse.x + dragGrab_.x, mouse.y + dragGrab_.y});
        execute({{"op", "set_bone"}, {"name", selected_}, {"x", round2(p.x)}, {"y", round2(p.y)}},
                "viewport.move");
    } else if (tool_ == Tool::Rotate) {
        // Accumulate small steps so that turning past 180 degrees does not jump.
        const double angle = mouseAngle();
        dragRotation_ += std::remainder(angle - dragAngle_, 360.0);
        dragAngle_ = angle;
        execute({{"op", "set_bone"}, {"name", selected_}, {"rotation", round2(dragRotation_)}},
                "viewport.rotate");
    }
}

void Editor::drawSkeleton(ImDrawList* list, const std::vector<Affine>& world, int hovered) const {
    const int selected = doc_.skeleton().find(selected_);
    for (int i = 0; i < static_cast<int>(world.size()); ++i) {
        const Bone& bone = doc_.skeleton().bones[i];
        const ImU32 color = i == selected  ? IM_COL32(255, 190, 70, 255)
                            : i == hovered ? IM_COL32(150, 210, 255, 255)
                                           : IM_COL32(110, 160, 210, 220);
        const ImVec2 a = worldToScreen({world[i].x, world[i].y});
        const ImVec2 b = worldToScreen(world[i].apply({bone.length, 0}));
        const float dx = b.x - a.x, dy = b.y - a.y, len = std::hypot(dx, dy);
        if (len > 1) {
            // A kite: widest near the origin, pointing at the tip.
            const float w = std::min(7.0f, len * 0.15f), nx = -dy / len * w, ny = dx / len * w;
            const ImVec2 m{a.x + dx * 0.15f, a.y + dy * 0.15f};
            const ImVec2 left{m.x + nx, m.y + ny}, right{m.x - nx, m.y - ny};
            list->AddTriangleFilled(a, left, right, color);
            list->AddTriangleFilled(left, b, right, color);
        }
        list->AddCircleFilled(a, 4, IM_COL32(25, 25, 30, 255));
        list->AddCircle(a, 4, color, 0, 2);
        if (i == selected || i == hovered)
            list->AddText({a.x + 10, a.y - 20}, IM_COL32(255, 255, 255, 230), bone.name.c_str());
    }
}

}  // namespace kukla
