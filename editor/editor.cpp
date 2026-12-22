#include "editor.h"

#include "layers.h"
#include "mesh.h"
#include "mirror.h"

#include <SDL3/SDL.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <set>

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

void Editor::editBone(const std::vector<std::pair<Channel, double>>& values,
                      const std::string& mergeKey) {
    const int index = doc_.skeleton().find(selected_);
    if (index < 0) return;
    if (!animation()) {
        Json command{{"op", "set_bone"}, {"name", selected_}};
        for (const auto& [channel, value] : values) command[channelName(channel)] = value;
        return execute(command, mergeKey);
    }
    playing_ = false;
    Json commands = Json::array();
    for (const auto& [channel, value] : values) {
        const double setup = doc_.skeleton().bones[index].*boneMember(channel);
        if (isFactor(channel) && setup == 0) {
            error_ = "The setup scale is 0, so it cannot be animated.";
            return;
        }
        commands.push_back({{"op", "set_key"},
                            {"animation", animation_},
                            {"bone", selected_},
                            {"channel", channelName(channel)},
                            {"time", time_},
                            {"value", isFactor(channel) ? value / setup : value - setup}});
    }
    // The time is part of the key so that edits at different times undo separately.
    attempt([&] { doc_.executeAll(commands, mergeKey + "@" + std::to_string(time_)); });
}

Json Editor::keyCommand(const char* op, const KeyRef& key) const {
    return {{"op", op},
            {"animation", animation_},
            {isSlotChannel(key.channel) ? "slot" : "bone", key.target},
            {"channel", channelName(key.channel)},
            {"time", key.time}};
}

const Key* Editor::findKey(const KeyRef& key) const {
    const Animation* a = animation();
    const Track* track = a ? a->find(targetIndex(key.target, key.channel), key.channel) : nullptr;
    if (track)
        for (const Key& k : track->keys)
            if (k.time == key.time) return &k;
    return nullptr;
}

void Editor::selectAllKeys() {
    clearKeys();
    const Animation* a = animation();
    if (!a) return;
    for (const Track& t : a->tracks)
        for (const Key& k : t.keys)
            keys_.push_back({isSlotChannel(t.channel) ? doc_.skeleton().slots[t.target].name : doc_.skeleton().bones[t.target].name, t.channel, k.time});
    if (!keys_.empty()) key_ = keys_.front();
}

void Editor::copyKeys() {
    if (keys_.empty()) return;
    copied_.clear();
    double first = 1e30;
    for (const KeyRef& k : keys_) first = std::min(first, k.time);
    for (const KeyRef& k : keys_)
        if (const Key* key = findKey(k)) copied_.push_back({{k.target, k.channel, key->time - first}, key->value, key->curve});
}

void Editor::pasteKeys(bool mirrored) {
    if (copied_.empty() || !animation()) return;
    const Skeleton& s = doc_.skeleton();
    playing_ = false;
    // Keys that all belong to one bone or slot can be given to another one by selecting it first.
    const bool single = std::all_of(copied_.begin(), copied_.end(), [&](const CopiedKey& k) {
        return k.from.target == copied_[0].from.target && isSlotChannel(k.from.channel) == isSlotChannel(copied_[0].from.channel);
    });
    Json commands = Json::array();
    std::vector<KeyRef> pasted;
    for (const CopiedKey& k : copied_) {
        const bool ofSlot = isSlotChannel(k.from.channel);
        std::string target = mirrored ? mirrorName(k.from.target) : k.from.target;
        if (single && !mirrored && !(ofSlot ? selectedSlot_ : selected_).empty()) target = ofSlot ? selectedSlot_ : selected_;
        if (targetIndex(target, k.from.channel) < 0) {
            if (mirrored) target = k.from.target;
            if (targetIndex(target, k.from.channel) < 0) continue;  // Deleted since.
        }
        double value = k.value;
        if (const int from = s.find(k.from.target); mirrored && !ofSlot && from >= 0) value *= mirrorSign(s, from, s.find(target), k.from.channel);
        const KeyRef to{target, k.from.channel, snapTime(time_ + k.from.time)};
        Json set = keyCommand("set_key", to);
        set["value"] = value;
        set["curve"] = k.curve.type == Curve::Type::Linear    ? Json("linear")
                       : k.curve.type == Curve::Type::Stepped ? Json("stepped")
                                                              : Json{k.curve.x1, k.curve.y1, k.curve.x2, k.curve.y2};
        commands.push_back(std::move(set));
        pasted.push_back(to);
    }
    if (pasted.empty()) return;
    attempt([&] {
        doc_.executeAll(commands);
        keys_ = pasted;
        key_ = pasted.front();
    });
}

void Editor::moveKeys(double by) {
    double first = 1e30;
    for (const KeyRef& k : keyStart_) first = std::min(first, k.time);
    by = std::max(by, -first);
    // Out of the way in the right order: with a move to the right the last key goes first.
    std::vector<size_t> order(keys_.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    const double step = snapTime(keyStart_[0].time + by) - keys_[0].time;
    if (step == 0) return;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return step > 0 ? keys_[a].time > keys_[b].time : keys_[a].time < keys_[b].time; });
    Json commands = Json::array();
    std::vector<KeyRef> moved = keys_;
    for (const size_t i : order) {
        moved[i].time = snapTime(keyStart_[i].time + by);
        Json move = keyCommand("move_key", keys_[i]);
        move["to"] = moved[i].time;
        commands.push_back(std::move(move));
    }
    try {
        doc_.executeAll(commands, "timeline.move");
    } catch (const std::exception&) {
        return;  // Another key is in the way: wait until the mouse is past it.
    }
    for (size_t i = 0; i < keys_.size(); ++i)
        if (key_ && *key_ == keys_[i]) {
            key_ = moved[i];
            time_ = moved[i].time;
            break;
        }
    keys_ = std::move(moved);
}

int Editor::targetIndex(const std::string& name, Channel channel) const {
    return isSlotChannel(channel) ? doc_.skeleton().findSlot(name) : doc_.skeleton().find(name);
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
    if (!selectedSlot_.empty()) {
        execute({{"op", "delete_slot"}, {"name", selectedSlot_}});
        selectedSlot_.clear();
        return;
    }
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
    agent_.clear();
    chatUndo_.reset();
    fitFrames_ = 3;
    selected_.clear();
    selectedSlot_.clear();
    skin_ = kDefaultSkin;
    images_.clear();
    showAnimation({});
}

void Editor::showDialog(Dialog dialog) {
    struct Request {
        std::shared_ptr<DialogResult> result;
        Dialog dialog;
    };
    static constexpr SDL_DialogFileFilter skeletons[] = {{"Kukla skeleton", "json"}};
    static constexpr SDL_DialogFileFilter pictures[] = {{"PNG image", "png"}};
    static constexpr SDL_DialogFileFilter layered[] = {{"Photoshop file or PNG images", "psd;png"}};
    const auto* filters = dialog == Dialog::Image ? pictures : dialog == Dialog::Layers ? layered : skeletons;
    const auto callback = [](void* data, const char* const* files, int) {
        const std::unique_ptr<Request> request(static_cast<Request*>(data));
        const std::lock_guard lock(request->result->mutex);
        if (!files) {
            request->result->error = SDL_GetError();
        } else if (files[0]) {
            std::vector<std::filesystem::path> paths;
            for (; *files; ++files) paths.emplace_back(*files);
            request->result->paths = {request->dialog, std::move(paths)};
        }
    };
    auto* request = new Request{dialog_, dialog};
    if (dialog != Dialog::Save)
        SDL_ShowOpenFileDialog(callback, request, window_, filters, 1, nullptr, dialog == Dialog::Layers);
    else
        SDL_ShowSaveFileDialog(callback, request, window_, filters, 1, nullptr);
}

void Editor::pollDialog() {
    std::optional<std::pair<Dialog, std::vector<std::filesystem::path>>> paths;
    {
        const std::lock_guard lock(dialog_->mutex);
        paths.swap(dialog_->paths);
        if (!dialog_->error.empty()) error_ = std::exchange(dialog_->error, {});
    }
    if (!paths) return;
    attempt([&] {
        const std::filesystem::path& first = paths->second.front();
        if (paths->first == Dialog::Open) open(first);
        else if (paths->first == Dialog::Image) addImage(first);
        else if (paths->first == Dialog::Layers) importLayers(paths->second);
        else doc_.save(first);
    });
}

void Editor::save() {
    if (doc_.path().empty()) showDialog(Dialog::Save);
    else attempt([&] { doc_.save(doc_.path()); });
}

void Editor::watchFile() {
    // Lets an agent edit the file while it is open here.
    if (ImGui::GetTime() - watched_ < 0.5 || dragging_ || keyDragging_) return;
    watched_ = ImGui::GetTime();
    if (!doc_.changedOnDisk()) return;
    if (doc_.dirty())
        error_ = "The file was changed by another program.\nSaving here will overwrite that change.";
    else
        attempt([&] { doc_.reload(); });
}

void Editor::addImage(const std::filesystem::path& path) {
    const Skeleton& s = doc_.skeleton();
    if (doc_.path().empty()) throw std::runtime_error("Save the skeleton first: image paths are relative to it.");
    if (s.bones.empty()) throw std::runtime_error("Create a bone first.");
    const ImageCache::Image& image = images_.get(path);
    if (!image.texture) throw std::runtime_error("cannot load " + path.string());

    const int bone = std::max(s.find(selected_), 0);
    const std::string base = path.stem().string();
    std::string name = base;
    for (int i = 2; s.findSlot(name) >= 0; ++i) name = base + std::to_string(i);
    // Upright in the setup pose, whatever the bone's rotation.
    const Affine world = s.worldTransforms()[bone];
    const double upright = -std::atan2(world.c, world.a) * kDegrees;
    const auto folder = std::filesystem::absolute(doc_.path()).parent_path();
    doc_.executeAll(Json::array(
        {{{"op", "create_slot"}, {"name", name}, {"bone", s.bones[bone].name}, {"attachment", base}},
         {{"op", "set_attachment"}, {"slot", name}, {"name", base},
          {"image", std::filesystem::proximate(path, folder).generic_string()},
          {"rotation", round2(upright)}, {"width", image.width}, {"height", image.height}}}));
    selectedSlot_ = name;
}

void Editor::importLayers(const std::vector<std::filesystem::path>& input) {
    if (doc_.path().empty()) throw std::runtime_error("Save the skeleton first: image paths are relative to it.");
    if (input.empty()) return;
    std::vector<std::filesystem::path> paths = input;
    std::sort(paths.begin(), paths.end());
    const bool psd = paths.size() == 1 && SDL_strcasecmp(paths[0].extension().string().c_str(), ".psd") == 0;
    const LayeredImage image = psd ? readPsd(paths[0]) : readCanvasImages(paths);

    // Never over existing files: every import gets a folder of its own.
    const auto folder = std::filesystem::absolute(doc_.path()).parent_path();
    const std::string base = psd ? paths[0].stem().string() : "layers";
    std::string name = base;
    for (int i = 2; std::filesystem::exists(folder / name); ++i) name = base + std::to_string(i);
    std::filesystem::create_directories(folder / name);

    const Skeleton& s = doc_.skeleton();
    Json commands = Json::array();
    std::string bone = s.bones.empty() ? "root" : s.bones[std::max(s.find(selected_), 0)].name;
    if (s.bones.empty()) commands.push_back({{"op", "create_bone"}, {"name", bone}});
    const Affine world = s.bones.empty() ? Affine{} : s.worldTransforms()[s.find(bone)];
    if (!world.invertible()) throw std::runtime_error("The bone '" + bone + "' has no size in the setup pose.");
    const double upright = -std::atan2(world.c, world.a) * kDegrees;
    std::set<std::string> taken;
    for (const Slot& slot : s.slots) taken.insert(slot.name);
    for (const ImageLayer& layer : image.layers) {
        // Names become file names too, so keep only what is safe there.
        std::string clean;
        for (const char c : layer.name) clean += std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos || static_cast<unsigned char>(c) < 32 ? '_' : c;
        while (!clean.empty() && (clean.front() == '.' || clean.front() == ' ')) clean.erase(0, 1);
        while (!clean.empty() && (clean.back() == '.' || clean.back() == ' ')) clean.pop_back();
        if (clean.empty()) clean = "layer";
        std::string slot = clean;
        for (int i = 2; taken.contains(slot); ++i) slot = clean + std::to_string(i);
        taken.insert(slot);

        SDL_Surface* surface = SDL_CreateSurfaceFrom(layer.width, layer.height, SDL_PIXELFORMAT_RGBA32,
                                                     const_cast<uint8_t*>(layer.pixels.data()), layer.width * 4);
        const auto file = folder / name / (slot + ".png");
        const bool saved = surface && SDL_SavePNG(surface, file.string().c_str());
        SDL_DestroySurface(surface);
        if (!saved) throw std::runtime_error("cannot save " + file.string() + ": " + SDL_GetError());

        const Vec2 at = world.inverse().apply({layer.x + layer.width / 2.0 - image.width / 2.0, image.height - layer.y - layer.height / 2.0});
        commands.push_back({{"op", "create_slot"}, {"name", slot}, {"bone", bone}, {"attachment", slot}});
        commands.push_back({{"op", "set_attachment"}, {"slot", slot}, {"name", slot}, {"image", name + "/" + slot + ".png"},
                            {"x", round2(at.x)}, {"y", round2(at.y)}, {"rotation", round2(upright)},
                            {"width", layer.width}, {"height", layer.height}});
    }
    doc_.executeAll(commands);
    selected_ = bone;
    selectedSlot_.clear();
    showAnimation({});
    fitFrames_ = 3;
}

void Editor::drop(const std::vector<std::filesystem::path>& paths) {
    if (paths.empty()) return;
    const std::string kind = paths[0].extension().string();
    if (kind == ".json") return confirmDiscard([this, path = paths[0]] { attempt([&] { open(path); }); });
    attempt([&] {
        if (paths.size() == 1 && SDL_strcasecmp(kind.c_str(), ".png") == 0) addImage(paths[0]);
        else importLayers(paths);
    });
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
    agent_.poll();
    watchFile();
    advanceTime();
    shortcuts();
    menuBar();
    dockspace();
    treePanel();
    slotsPanel();
    chatPanel();
    inspectorPanel();
    viewportPanel();
    timelinePanel();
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
    if (dragging_ || keyDragging_) return;
    if (chord(ImGuiMod_Ctrl | ImGuiKey_A)) selectAllKeys();
    if (chord(ImGuiMod_Ctrl | ImGuiKey_C)) copyKeys();
    if (chord(ImGuiMod_Ctrl | ImGuiKey_V)) pasteKeys(false);
    if (chord(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_V)) pasteKeys(true);
    if (chord(ImGuiKey_Delete) || chord(ImGuiKey_Backspace)) {
        if (key_) {
            Json commands = Json::array();
            for (const KeyRef& k : keys_)
                if (findKey(k)) commands.push_back(keyCommand("delete_key", k));
            attempt([&] { doc_.executeAll(commands); });
            clearKeys();
        } else if (const int slot = doc_.skeleton().findSlot(selectedSlot_); tool_ == Tool::Mesh && slot >= 0 && meshPoint_ >= 0) {
            if (const Attachment* a = shownAttachment(currentPose(), slot)) {
                const Skin* skin = doc_.skeleton().findSkin(skin_);
                execute({{"op", "delete_mesh_point"}, {"slot", selectedSlot_}, {"skin", skin && skin->find(slot, a->name) ? skin_ : kDefaultSkin},
                         {"name", a->name}, {"index", meshPoint_}});
            }
            meshPoint_ = -1;
        } else {
            deleteSelected();
        }
    }
    if (chord(ImGuiKey_Space) && animation()) playing_ = !playing_;
    if (chord(ImGuiKey_F)) fitFrames_ = 1;
    if (chord(ImGuiKey_Q)) tool_ = Tool::Select;
    if (chord(ImGuiKey_W)) tool_ = Tool::Move;
    if (chord(ImGuiKey_E)) tool_ = Tool::Rotate;
    if (chord(ImGuiKey_B)) tool_ = Tool::Create;
    if (chord(ImGuiKey_R)) tool_ = Tool::Deform;
    if (chord(ImGuiKey_P)) tool_ = Tool::Weights;
    if (chord(ImGuiKey_T)) tool_ = Tool::Mesh;
}

void Editor::menuBar() {
    if (!ImGui::BeginMainMenuBar()) return;
#ifdef __APPLE__
#define KUKLA_MOD "Cmd+"
#else
#define KUKLA_MOD "Ctrl+"
#endif
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New")) {
            confirmDiscard([this] {
                doc_ = Document{};
                agent_.clear();
                chatUndo_.reset();
                selected_.clear();
                showAnimation({});
            });
        }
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
        const ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.27f, nullptr, &center);
        const ImGuiID timeline =
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.32f, nullptr, &center);
        const ImGuiID bottom = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.5f, nullptr, &right);
        ImGui::DockBuilderDockWindow("Viewport", center);
        ImGui::DockBuilderDockWindow("Chat", left);
        ImGui::DockBuilderDockWindow("Timeline", timeline);
        ImGui::DockBuilderDockWindow("Tree", right);
        ImGui::DockBuilderDockWindow("Slots", right);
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
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
        selected_ = bone.name;
        selectedSlot_.clear();
        clearKeys();
    }
    if (open) {
        for (int i = index + 1; i < static_cast<int>(bones.size()); ++i)
            if (bones[i].parent == index) treeNode(i);
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void Editor::slotsPanel() {
    if (ImGui::Begin("Slots")) {
        const Skeleton& s = doc_.skeleton();
        if (ImGui::Button("Add Image...")) showDialog(Dialog::Image);
        ImGui::SameLine();
        if (ImGui::Button("Import Layers...")) showDialog(Dialog::Layers);
        ImGui::SetItemTooltip("A Photoshop file, or PNG images that were exported with the full canvas.\nEvery part lands where it was drawn. Files can also be dropped on the window.");
        const int current = s.findSlot(selectedSlot_);
        const std::vector<int> shown = currentPose().drawOrder;
        // In an animation the arrows set a key at the current time, otherwise the setup order.
        const auto shift = [&](int by) {
            const auto at = std::find(shown.begin(), shown.end(), current);
            const long to = at - shown.begin() + by;
            if (at == shown.end() || to < 0 || to >= static_cast<long>(shown.size())) return;
            if (!animation()) return execute({{"op", "move_slot"}, {"name", selectedSlot_}, {"to", current + by}});
            std::vector<int> changed = shown;
            std::swap(changed[at - shown.begin()], changed[to]);
            Json order = Json::array();
            for (const int slot : changed) order.push_back(s.slots[slot].name);
            execute({{"op", "set_draw_order_key"}, {"animation", animation_}, {"time", time_}, {"order", order}});
        };
        ImGui::BeginDisabled(current < 0);
        if (ImGui::ArrowButton("forward", ImGuiDir_Up)) shift(1);
        ImGui::SetItemTooltip("Draws the slot further in front. In an animation this sets a key.");
        ImGui::SameLine();
        if (ImGui::ArrowButton("backward", ImGuiDir_Down)) shift(-1);
        ImGui::SetItemTooltip("Draws the slot further back. In an animation this sets a key.");
        ImGui::EndDisabled();
        if (!s.findSkin(skin_)) skin_ = kDefaultSkin;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110);
        if (ImGui::BeginCombo("##skin", skin_.c_str())) {
            for (const Skin& skin : s.skins)
                if (ImGui::Selectable(skin.name.c_str(), skin.name == skin_)) skin_ = skin.name;
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("Skin: another look for the same slots.");
        ImGui::SameLine();
        if (ImGui::Button("New Skin")) {
            std::string name = "skin";
            for (int i = 2; doc_.skeleton().findSkin(name); ++i) name = "skin" + std::to_string(i);
            execute({{"op", "create_skin"}, {"name", name}});
            if (doc_.skeleton().findSkin(name)) skin_ = name;
        }
        if (skin_ != kDefaultSkin) {
            ImGui::SameLine();
            if (ImGui::Button("Delete Skin")) {
                execute({{"op", "delete_skin"}, {"name", skin_}});
                skin_ = kDefaultSkin;
            }
        }
        ImGui::Separator();
        // Front to back, like layers in a paint program.
        const std::vector<int> order = currentPose().drawOrder;
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            const Slot& slot = s.slots[*it];
            ImGui::PushID(*it);
            if (ImGui::Selectable(slot.name.c_str(), slot.name == selectedSlot_)) {
                selectedSlot_ = slot.name;
                selected_ = s.bones[slot.bone].name;
                clearKeys();
            }
            ImGui::PopID();
        }
    }
    ImGui::End();
}

void Editor::slotInspector() {
    const int index = doc_.skeleton().findSlot(selectedSlot_);
    const Slot slot = doc_.skeleton().slots[index];
    const Pose pose = currentPose();
    ImGui::PushItemWidth(-90);
    ImGui::SeparatorText(slot.name.c_str());
    if (renameFor_ != "slot " + slot.name) renameFor_ = "slot " + slot.name, renameText_ = slot.name;
    ImGui::InputText("Name", &renameText_);
    if (ImGui::IsItemDeactivatedAfterEdit() && renameText_ != slot.name) {
        const std::string to = renameText_;
        execute({{"op", "rename_slot"}, {"name", slot.name}, {"to", to}});
        renameFor_.clear();
        if (doc_.skeleton().findSlot(to) == index) selectedSlot_ = to;
        ImGui::PopItemWidth();
        return;
    }

    // While painting, the bones are what matters; the rest comes back with the other tools.
    if (const Attachment* found = shownAttachment(pose, index); tool_ == Tool::Weights && found && found->hasMesh()) {
        const Attachment a = *found;
        const Skin* skin = doc_.skeleton().findSkin(skin_);
        weightInspector(slot, a, {{"op", "set_weights"}, {"slot", slot.name},
                                  {"skin", skin && skin->find(index, a.name) ? skin_ : kDefaultSkin}, {"name", a.name}});
        ImGui::PopItemWidth();
        return;
    }

    if (ImGui::BeginCombo("Bone", doc_.skeleton().bones[slot.bone].name.c_str())) {
        for (size_t i = 0; i < pose.bones.size(); ++i)
            if (ImGui::Selectable(pose.bones[i].name.c_str(), static_cast<int>(i) == slot.bone))
                execute({{"op", "set_slot"}, {"name", slot.name}, {"bone", pose.bones[i].name}});
        ImGui::EndCombo();
    }
    if (ImGui::BeginCombo("Cut To", slot.clip < 0 ? "(none)" : doc_.skeleton().slots[slot.clip].name.c_str())) {
        const auto cut = [&](const std::string& to) { execute({{"op", "set_slot"}, {"name", slot.name}, {"clip", to}}); };
        if (ImGui::Selectable("(none)", slot.clip < 0)) cut("");
        for (size_t i = 0; i < pose.slots.size(); ++i) {
            const std::string name = doc_.skeleton().slots[i].name;
            if (static_cast<int>(i) != index && ImGui::Selectable(name.c_str(), static_cast<int>(i) == slot.clip)) cut(name);
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("Shows only what lies inside the mesh of another slot: a pupil inside the white of its eye.");
    int blend = static_cast<int>(slot.blend);
    if (ImGui::Combo("Blend", &blend, "Normal\0Additive\0Multiply\0Screen\0"))
        execute({{"op", "set_slot"}, {"name", slot.name}, {"blend", blendName(static_cast<Blend>(blend))}});

    ImGui::SeparatorText(animation() ? "Pose (edits set keys)" : "Setup pose");
    const std::string shown = pose.slots[index].attachment;
    if (ImGui::BeginCombo("Image", shown.empty() ? "(none)" : shown.c_str())) {
        std::vector<std::string> names{""};
        for (const Skin& skin : doc_.skeleton().skins)
            for (const Skin::Entry& e : skin.entries)
                if (e.slot == index && std::find(names.begin(), names.end(), e.attachment.name) == names.end())
                    names.push_back(e.attachment.name);
        for (const std::string& name : names) {
            if (!ImGui::Selectable(name.empty() ? "(none)" : name.c_str(), name == shown)) continue;
            if (animation())
                execute({{"op", "set_attachment_key"}, {"animation", animation_}, {"slot", slot.name},
                         {"time", time_}, {"attachment", name}});
            else
                execute({{"op", "set_slot"}, {"name", slot.name}, {"attachment", name}});
        }
        ImGui::EndCombo();
    }
    float color[4];
    for (int i = 0; i < 4; ++i) color[i] = static_cast<float>(pose.slots[index].color[i]);
    if (ImGui::ColorEdit4("Color", color, ImGuiColorEditFlags_AlphaPreviewHalf)) {
        const std::string mergeKey = "slot.color." + slot.name + "@" + std::to_string(time_);
        if (!animation()) {
            execute({{"op", "set_slot"}, {"name", slot.name},
                     {"color", {color[0], color[1], color[2], color[3]}}}, mergeKey);
        } else {
            playing_ = false;
            Json commands = Json::array();
            for (const Channel c : {Channel::Red, Channel::Green, Channel::Blue, Channel::Alpha}) {
                const int i = colorIndex(c);
                if (std::abs(color[i] - pose.slots[index].color[i]) < 1e-6) continue;
                // Keys are factors, so a channel that is 0 in the setup pose stays 0.
                if (slot.color[i] == 0) continue;
                commands.push_back({{"op", "set_key"}, {"animation", animation_}, {"slot", slot.name},
                                    {"channel", channelName(c)}, {"time", time_},
                                    {"value", color[i] / slot.color[i]}});
            }
            attempt([&] { doc_.executeAll(commands, mergeKey); });
        }
    }
    if (ImGui::IsItemDeactivated()) doc_.endMerge();

    if (const Attachment* found = shownAttachment(pose, index)) {
        const Attachment a = *found;
        const Skin* skin = doc_.skeleton().findSkin(skin_);
        const std::string owner = skin && skin->find(index, a.name) ? skin_ : kDefaultSkin;
        ImGui::SeparatorText("Image placement");
        const auto field = [&](const char* label, const char* key, double value, float speed) {
            if (ImGui::DragScalar(label, ImGuiDataType_Double, &value, speed, nullptr, nullptr, "%.2f") &&
                std::isfinite(value))
                execute({{"op", "set_attachment"}, {"slot", slot.name}, {"skin", owner}, {"name", a.name}, {key, value}},
                        std::string("attachment.") + key);
            if (ImGui::IsItemDeactivated()) doc_.endMerge();
        };
        field("X", "x", a.x, 0.5f);
        field("Y", "y", a.y, 0.5f);
        field("Rotation", "rotation", a.rotation, 0.5f);
        field("Scale X", "scaleX", a.scaleX, 0.01f);
        field("Scale Y", "scaleY", a.scaleY, 0.01f);
        const std::filesystem::path path = doc_.path().parent_path() / a.image;
        if (!images_.get(path).texture) ImGui::TextWrapped("Cannot load %s", a.image.c_str());
        meshInspector(slot, a, owner);
    }
    ImGui::PopItemWidth();
}

void Editor::ikInspector(int bone) {
    const Skeleton& s = doc_.skeleton();
    ImGui::SeparatorText("IK");
    for (size_t i = 0; i < s.iks.size(); ++i) {
        const IkConstraint ik = s.iks[i];
        if (ik.bone != bone) continue;
        ImGui::PushID(static_cast<int>(i));
        ImGui::Text("Reaches for %s", s.bones[ik.target].name.c_str());
        bool two = ik.chain == 2, up = ik.bendUp;
        const auto set = [&](const char* key, const Json& value, const char* mergeKey = "") {
            execute({{"op", "set_ik"}, {"name", ik.name}, {key, value}}, mergeKey);
        };
        if (ImGui::Checkbox("With parent", &two)) set("chain", two ? 2 : 1);
        ImGui::SameLine();
        if (ImGui::Checkbox("Bend up", &up)) set("bendUp", up);
        float mix = static_cast<float>(ik.mix);
        if (ImGui::SliderFloat("Mix", &mix, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp)) set("mix", mix, "ik.mix");
        if (ImGui::IsItemDeactivated()) doc_.endMerge();
        const bool remove = ImGui::Button("Remove IK");
        ImGui::PopID();
        if (remove) execute({{"op", "delete_ik"}, {"name", ik.name}});
        return;
    }
    if (!ImGui::Button("Add IK Target")) return;
    // A new root bone at the tip, so that nothing moves until the target does.
    const Bone& b = s.bones[bone];
    const auto world = s.worldTransforms();
    const Vec2 tip = world[bone].apply({b.length, 0});
    std::string name = b.name + "_target";
    for (int i = 2; s.find(name) >= 0; ++i) name = b.name + "_target" + std::to_string(i);
    // Keep the joint on the side where it is now.
    bool up = true;
    if (b.parent >= 0) {
        const Vec2 start{world[b.parent].x, world[b.parent].y}, joint{world[bone].x, world[bone].y};
        up = (tip.x - start.x) * (joint.y - start.y) - (tip.y - start.y) * (joint.x - start.x) >= 0;
    }
    const std::string of = b.name;
    const int chain = b.parent >= 0 && s.bones[b.parent].length > 0 ? 2 : 1;
    attempt([&] {
        doc_.executeAll(Json::array({{{"op", "create_bone"}, {"name", name}, {"x", round2(tip.x)}, {"y", round2(tip.y)}},
                                     {{"op", "create_ik"}, {"name", name}, {"bone", of}, {"target", name}, {"chain", chain}, {"bendUp", up}}}));
        selected_ = name;
        tool_ = Tool::Move;
    });
}

void Editor::physicsInspector(int bone) {
    const Skeleton& s = doc_.skeleton();
    const std::string name = s.bones[bone].name;
    ImGui::SeparatorText("Physics");
    const auto found = std::find_if(s.physics.begin(), s.physics.end(), [&](const PhysicsConstraint& p) { return p.bone == bone; });
    if (found == s.physics.end()) {
        if (ImGui::Button("Add Physics")) execute({{"op", "set_physics"}, {"bone", name}});
        ImGui::SetItemTooltip("The bone swings by itself while the animation plays: for hair, ears, tails and cloth.");
        return;
    }
    const PhysicsConstraint p = *found;
    const auto slider = [&](const char* label, const char* key, double value, float low, float high, const char* tip) {
        float v = static_cast<float>(value);
        if (ImGui::SliderFloat(label, &v, low, high, high > 10 ? "%.0f" : "%.2f", ImGuiSliderFlags_AlwaysClamp))
            execute({{"op", "set_physics"}, {"bone", name}, {key, round2(v)}}, std::string("physics.") + key + name);
        if (ImGui::IsItemDeactivated()) doc_.endMerge();
        ImGui::SetItemTooltip("%s", tip);
    };
    slider("Stiffness", "stiffness", p.stiffness, 0, 600, "How hard the bone is pulled back to its animated place.");
    slider("Damping", "damping", p.damping, 0, 30, "How quickly the swinging dies down.");
    slider("Inertia", "inertia", p.inertia, 0, 1, "How much the movement of the character throws the bone.");
    slider("Gravity", "gravity", p.gravity, -100, 100, "Pulls the tip down.");
    slider("Limit", "limit", p.limit, 0, 180, "Largest turn away from the animated place, in degrees.");
    slider("Mix##physics", "mix", p.mix, 0, 1, "0 switches the physics off.");
    if (ImGui::Button("Remove Physics")) execute({{"op", "delete_physics"}, {"bone", name}});
}

void Editor::meshInspector(const Slot& slot, const Attachment& a, const std::string& skin) {
    ImGui::SeparatorText("Mesh");
    const auto command = [&](const char* op) {
        return Json{{"op", op}, {"slot", slot.name}, {"skin", skin}, {"name", a.name}};
    };
    if (!a.hasMesh()) {
        float spacing = meshSpacing_ > 0 ? meshSpacing_ : static_cast<float>(std::max(a.width, a.height) / 7);
        if (ImGui::SliderFloat("Spacing", &spacing, 4, 300, "%.0f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp)) meshSpacing_ = spacing;
        ImGui::SetItemTooltip("Distance between the points of a traced mesh.");
        if (ImGui::Button("Trace Mesh")) return traceMeshOf(slot, a, command("set_mesh"));
        ImGui::SetItemTooltip("Follows the visible outline of the image and fills it with points.");
        ImGui::SliderInt("Columns", &meshColumns_, 1, 12);
        ImGui::SliderInt("Rows", &meshRows_, 1, 12);
        if (ImGui::Button("Make Grid")) {
            Json grid = command("grid_mesh");
            grid["columns"] = meshColumns_;
            grid["rows"] = meshRows_;
            execute(grid);
        }
        return;
    }
    ImGui::Text("%d points, %s", static_cast<int>(a.mesh.points.size()),
                a.mesh.weights.empty() ? "follows its bone" : "weighted");
    if (ImGui::Button("Bend With Bones")) {
        // The slot's bone, its parent and the bones below it. Bones that carry pictures of their
        // own are left out with everything below them: a body must not stick to its arms.
        const Skeleton& skeleton = doc_.skeleton();
        const auto carries = [&](int bone) {
            return std::any_of(skeleton.slots.begin(), skeleton.slots.end(), [&](const Slot& other) { return other.bone == bone; });
        };
        std::vector<bool> below(skeleton.bones.size());
        below[slot.bone] = true;
        Json names = Json::array({skeleton.bones[slot.bone].name});
        const int parent = skeleton.bones[slot.bone].parent;
        if (parent >= 0 && skeleton.bones[parent].length > 0) names.push_back(skeleton.bones[parent].name);
        for (size_t i = 0; i < skeleton.bones.size(); ++i) {
            if (skeleton.bones[i].parent < 0 || !below[skeleton.bones[i].parent] || carries(static_cast<int>(i))) continue;
            below[i] = true;
            names.push_back(skeleton.bones[i].name);
        }
        Json weights = command("auto_weights");
        weights["bones"] = names;
        return execute(weights);
    }
    ImGui::SetItemTooltip("Weights every point by its distance to the slot's bone, its parent and the bones below it that carry no picture.");
    ImGui::SameLine();
    if (ImGui::Button("Edit Points")) tool_ = Tool::Mesh;
    ImGui::SameLine();
    if (ImGui::Button("Remove Mesh")) return execute(command("delete_mesh"));
    weightInspector(slot, a, command("set_weights"));
}

namespace {

// Weights with an entry for every point, also where the mesh leaves them out.
std::vector<std::vector<Influence>> fullWeights(const Mesh& mesh, int own) {
    std::vector<std::vector<Influence>> weights = mesh.weights;
    weights.resize(mesh.points.size());
    for (auto& point : weights)
        if (point.empty()) point.push_back({own, 1});
    return weights;
}

double weightOf(const std::vector<Influence>& point, int bone) {
    for (const Influence& i : point)
        if (i.bone == bone) return i.weight;
    return 0;
}

// Gives a bone this weight; the others share the rest as before. A point always needs some
// bone, so what the last one gives up goes to `rest`.
void setWeight(std::vector<Influence>& point, int bone, double weight, int rest) {
    const double others = 1 - weightOf(point, bone);
    std::erase_if(point, [&](const Influence& i) { return i.bone == bone; });
    if (others < 1e-6) {
        point.clear();
        if (weight < 1 && rest == bone) weight = 1;
        if (weight < 1) point.push_back({rest, 1 - weight});
    } else {
        for (Influence& i : point) i.weight *= (1 - weight) / others;
    }
    if (weight > 0) point.push_back({bone, weight});
    std::erase_if(point, [](const Influence& i) { return i.weight < 0.005; });
}

// Moves every point towards the average of its neighbours, by up to 1 per point.
std::vector<std::vector<Influence>> smoothWeights(const Mesh& mesh, const std::vector<std::vector<Influence>>& weights,
                                                  const std::vector<double>& amount) {
    std::vector<std::set<int>> neighbours(weights.size());
    for (const auto& t : mesh.triangles)
        for (int i = 0; i < 3; ++i) neighbours[t[i]].insert({t[(i + 1) % 3], t[(i + 2) % 3]});
    std::vector<std::vector<Influence>> result = weights;
    for (size_t p = 0; p < weights.size(); ++p) {
        if (amount[p] <= 0 || neighbours[p].empty()) continue;
        std::map<int, double> sum;
        for (const Influence& i : weights[p]) sum[i.bone] += i.weight * (1 - amount[p]);
        for (const int n : neighbours[p])
            for (const Influence& i : weights[n]) sum[i.bone] += i.weight * amount[p] / static_cast<double>(neighbours[p].size());
        result[p].clear();
        for (const auto& [bone, weight] : sum)
            if (weight >= 0.005) result[p].push_back({bone, weight});
    }
    return result;
}

Json weightsToJson(const Skeleton& s, const std::vector<std::vector<Influence>>& weights) {
    Json json = Json::array();
    for (const auto& point : weights) {
        Json entry = Json::object();
        for (const Influence& i : point) entry[s.bones[i.bone].name] = std::round(i.weight * 10000) / 10000;
        json.push_back(std::move(entry));
    }
    return json;
}

}  // namespace

void Editor::traceMeshOf(const Slot& slot, const Attachment& a, const Json& command) {
    int width = 0, height = 0;
    const std::vector<float> alpha = ImageCache::alpha(doc_.path().parent_path() / a.image, width, height);
    if (alpha.empty()) {
        error_ = "Cannot read " + a.image;
        return;
    }
    const double spacing = meshSpacing_ > 0 ? meshSpacing_ : std::max(a.width, a.height) / 7;
    const Mesh mesh = traceMesh(alpha, width, height, a.width, a.height, spacing);
    if (mesh.triangles.empty()) {
        error_ = "There is nothing to trace in " + a.image + ", or the spacing is too wide.";
        return;
    }
    Json set = command;
    set["points"] = Json::array();
    for (const Vec2 p : mesh.points) set["points"].push_back({p.x, p.y});
    set["triangles"] = mesh.triangles;
    execute(set);
    selectedSlot_ = slot.name;
}

int Editor::meshPointAt(ImVec2 screen, const Pose& pose, const std::vector<Affine>& world) const {
    const int slot = doc_.skeleton().findSlot(selectedSlot_);
    const Attachment* a = slot >= 0 ? shownAttachment(pose, slot) : nullptr;
    if (!a || !a->hasMesh()) return -1;
    const std::vector<Vec2> points = doc_.skeleton().worldPoints(slot, *a, pose, world);
    int best = -1;
    float nearest = kPickRadius;
    for (size_t i = 0; i < points.size(); ++i) {
        const ImVec2 p = worldToScreen(points[i]);
        if (const float d = std::hypot(p.x - screen.x, p.y - screen.y); d < nearest) nearest = d, best = static_cast<int>(i);
    }
    return best;
}

// Click: select a point, or add one. Drag: move it. Alt-click or Delete: take it out. Works on
// the setup pose, where the mesh lies flat on its image.
void Editor::handleMesh(const Pose& pose, const std::vector<Affine>& world, bool viewHovered) {
    const Skeleton& s = doc_.skeleton();
    const ImGuiIO& io = ImGui::GetIO();
    const int slot = s.findSlot(selectedSlot_);
    const Attachment* a = slot >= 0 ? shownAttachment(pose, slot) : nullptr;
    const bool started = viewHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    if (started) {
        playing_ = false;
        clearKeys();
        meshPoint_ = -1;
        if (animation()) return showAnimation({});  // The next click edits.
    }
    if (!started && !dragging_) return;
    const auto stop = [&] {
        dragging_ = false;
        doc_.endMerge();
    };
    const Affine toWorld = a ? world[s.slots[slot].bone] * a->placement() : Affine{};
    if (a && !toWorld.invertible()) return stop();
    const Vec2 at = toWorld.inverse().apply(screenToWorld(io.MousePos));
    const auto command = [&](const char* op) {
        const std::string owner = s.findSkin(skin_) && s.findSkin(skin_)->find(slot, a->name) ? skin_ : kDefaultSkin;
        return Json{{"op", op}, {"slot", selectedSlot_}, {"skin", owner}, {"name", a->name}};
    };
    if (started) {
        const int hit = meshPointAt(io.MousePos, pose, world);
        if (hit >= 0 && io.KeyAlt) {
            Json remove = command("delete_mesh_point");
            remove["index"] = hit;
            return execute(remove);
        }
        if (hit >= 0) {
            meshPoint_ = hit;
        } else {
            const size_t count = a && a->hasMesh() ? a->mesh.points.size() : 0;
            // Beside the mesh, or on a picture without one, a click selects what is there.
            Mesh probe = count ? a->mesh : Mesh{};
            std::vector<Influence> mix;
            if (!count || io.KeyAlt || insertPoint(probe, at, kPickRadius / zoom_, mix) < 0) {
                const int other = slotAt(io.MousePos, pose, world);
                selectedSlot_ = other >= 0 ? s.slots[other].name : "";
                if (other >= 0) selected_ = s.bones[s.slots[other].bone].name;
                return;
            }
            Json add = command("add_mesh_point");
            add["point"] = {round2(at.x), round2(at.y)};
            add["snap"] = kPickRadius / zoom_;
            execute(add, "viewport.mesh");
            meshPoint_ = static_cast<int>(count);
        }
        dragging_ = true;
        dragWorld_ = screenToWorld(io.MousePos);
        return;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || !a || meshPoint_ < 0 || meshPoint_ >= static_cast<int>(a->mesh.points.size())) return stop();
    if (io.MouseDelta.x == 0 && io.MouseDelta.y == 0) return;
    const Vec2 to{round2(at.x), round2(at.y)};
    if (!canMovePoint(a->mesh, meshPoint_, to)) return;  // Stops at the edge of its triangles.
    Json move = command("move_mesh_point");
    move["index"] = meshPoint_;
    move["point"] = {to.x, to.y};
    execute(move, "viewport.mesh");
}

void Editor::weightInspector(const Slot& slot, const Attachment& a, const Json& command) {
    const Skeleton& s = doc_.skeleton();
    ImGui::SeparatorText("Weights");
    const auto weights = fullWeights(a.mesh, slot.bone);
    const auto apply = [&](const std::vector<std::vector<Influence>>& changed) {
        Json set = command;
        set["weights"] = weightsToJson(s, changed);
        execute(set);
    };
    std::map<int, double> bound;  // Bone and its average weight.
    for (const auto& point : weights)
        for (const Influence& i : point) bound[i.bone] += i.weight / static_cast<double>(weights.size());
    if (const int paint = s.find(paintBone_); paint < 0) paintBone_ = s.bones[slot.bone].name;
    else bound.try_emplace(paint, 0);

    std::optional<int> removed;
    for (const auto& [bone, share] : bound) {
        ImGui::PushID(bone);
        const std::string& name = s.bones[bone].name;
        char label[32];
        SDL_snprintf(label, sizeof label, "%.0f%%", share * 100);
        if (ImGui::RadioButton(name.c_str(), name == paintBone_)) {
            paintBone_ = name;
            tool_ = Tool::Weights;
        }
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 60);
        ImGui::TextDisabled("%s", label);
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 14);
        ImGui::BeginDisabled(bound.size() < 2);
        if (ImGui::SmallButton("x")) removed = bone;
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Takes this bone out; the others take over its points.");
        ImGui::PopID();
    }
    if (ImGui::BeginCombo("Add Bone", "Choose...")) {
        for (size_t i = 0; i < s.bones.size(); ++i)
            if (!bound.contains(static_cast<int>(i)) && ImGui::Selectable(s.bones[i].name.c_str())) {
                paintBone_ = s.bones[i].name;
                tool_ = Tool::Weights;
            }
        ImGui::EndCombo();
    }
    if (removed) {
        auto changed = weights;
        const int rest = *removed != slot.bone ? slot.bone : (bound.begin()->first != *removed ? bound.begin() : std::next(bound.begin()))->first;
        for (auto& point : changed) setWeight(point, *removed, 0, rest);
        if (paintBone_ == s.bones[*removed].name) paintBone_ = s.bones[rest].name;
        return apply(changed);
    }
    if (ImGui::Button("Auto Weights")) {
        Json names = Json::array();
        for (const auto& [bone, share] : bound) names.push_back(s.bones[bone].name);
        Json automatic = command;
        automatic["op"] = "auto_weights";
        automatic["bones"] = names;
        return execute(automatic);
    }
    ImGui::SetItemTooltip("Weights every point by its distance to the bones listed above.");
    ImGui::SameLine();
    if (ImGui::Button("Smooth All")) apply(smoothWeights(a.mesh, weights, std::vector<double>(weights.size(), 0.5)));
}

void Editor::handleWeights(const Pose& pose, const std::vector<Affine>& world, bool viewHovered) {
    const Skeleton& s = doc_.skeleton();
    const ImGuiIO& io = ImGui::GetIO();
    const int slot = s.findSlot(selectedSlot_), bone = s.find(paintBone_);
    const Attachment* a = slot >= 0 ? shownAttachment(pose, slot) : nullptr;
    const bool started = viewHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    if (started) {
        playing_ = false;
        clearKeys();
        // Ctrl-click takes over the bone under the mouse, a click beside the mesh another picture.
        if (io.KeyCtrl) {
            if (const int hit = boneAt(io.MousePos, pose.bones, world); hit >= 0) paintBone_ = s.bones[hit].name;
            return;
        }
    }
    if (!started && !dragging_) return;
    std::vector<double> reach;
    double strongest = 0;
    if (a && a->hasMesh()) {
        const Vec2 mouse = screenToWorld(io.MousePos);
        for (const Vec2 p : s.worldPoints(slot, *a, pose, world)) {
            const double t = std::clamp(1 - std::hypot(p.x - mouse.x, p.y - mouse.y) / deformRadius_, 0.0, 1.0);
            reach.push_back(t * t * (3 - 2 * t) * strength_);
            strongest = std::max(strongest, reach.back());
        }
    }
    if (started) {
        const int hit = slotAt(io.MousePos, pose, world);
        if (strongest <= 0 || bone < 0) {
            selectedSlot_ = hit >= 0 ? s.slots[hit].name : "";
            if (hit >= 0) paintBone_ = selected_ = s.bones[s.slots[hit].bone].name;
            return;
        }
        dragging_ = true;
        weightStart_ = fullWeights(a->mesh, s.slots[slot].bone);
        weightPull_.assign(weightStart_.size(), 0);
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || !a || bone < 0 || reach.size() != weightPull_.size()) {
        dragging_ = false;
        doc_.endMerge();
        return;
    }
    if (!started && io.MouseDelta.x == 0 && io.MouseDelta.y == 0) return;

    // Going over a point again within one stroke does not add up, so the result is predictable.
    // Smoothing does add up: it is meant to be rubbed in.
    std::vector<std::vector<Influence>> weights;
    if (brush_ == Brush::Smooth) {
        for (double& r : reach) r *= 0.35;
        weights = smoothWeights(a->mesh, fullWeights(a->mesh, s.slots[slot].bone), reach);
    } else {
        weights = weightStart_;
        const bool remove = (brush_ == Brush::Remove) != io.KeyAlt;
        for (size_t i = 0; i < weights.size(); ++i) {
            weightPull_[i] = std::max(weightPull_[i], reach[i]);
            if (weightPull_[i] <= 0) continue;
            const double before = weightOf(weights[i], bone);
            const int parent = s.bones[bone].parent;
            const int rest = bone != s.slots[slot].bone ? s.slots[slot].bone : parent >= 0 ? parent : bone;
            setWeight(weights[i], bone, remove ? before * (1 - weightPull_[i]) : before + (1 - before) * weightPull_[i], rest);
        }
    }
    const std::string owner = s.findSkin(skin_) && s.findSkin(skin_)->find(slot, a->name) ? skin_ : kDefaultSkin;
    execute({{"op", "set_weights"}, {"slot", selectedSlot_}, {"skin", owner}, {"name", a->name}, {"weights", weightsToJson(s, weights)}},
            "viewport.weights");
}

void Editor::drawWeights(ImDrawList* list, const Pose& pose, const std::vector<Affine>& world) const {
    const Skeleton& s = doc_.skeleton();
    const int slot = s.findSlot(selectedSlot_), bone = s.find(paintBone_);
    const Attachment* a = slot >= 0 ? shownAttachment(pose, slot) : nullptr;
    if (!a || !a->hasMesh() || bone < 0) return;
    const std::vector<Vec2> points = s.worldPoints(slot, *a, pose, world);
    const auto weights = fullWeights(a->mesh, s.slots[slot].bone);
    // From blue over green and yellow to red.
    const auto color = [&](int i) {
        float r, g, b;
        ImGui::ColorConvertHSVtoRGB(0.66f * (1 - static_cast<float>(weightOf(weights[i], bone))), 0.9f, 1, r, g, b);
        return ImGui::ColorConvertFloat4ToU32({r, g, b, 0.6f});
    };
    const int count = static_cast<int>(a->mesh.triangles.size()) * 3;
    const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
    list->PrimReserve(count, count);
    for (const auto& t : a->mesh.triangles)
        for (const int i : t) list->PrimVtx(worldToScreen(points[i]), white, color(i));
}

void Editor::handleDeform(const Pose& pose, const std::vector<Affine>& world, bool viewHovered) {
    const Vec2 mouse = screenToWorld(ImGui::GetIO().MousePos);
    const int slot = doc_.skeleton().findSlot(selectedSlot_);
    const Attachment* a = slot >= 0 ? shownAttachment(pose, slot) : nullptr;

    if (viewHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        playing_ = false;
        clearKeys();
        std::vector<Vec2> points;
        double nearest = 1e30;
        if (a && a->hasMesh()) {
            points = doc_.skeleton().worldPoints(slot, *a, pose, world);
            for (const Vec2 p : points) nearest = std::min(nearest, std::hypot(p.x - mouse.x, p.y - mouse.y));
        }
        const double reach = std::max<double>(deformRadius_, kPickRadius / zoom_);
        if (nearest > reach) {
            const int hit = slotAt(ImGui::GetIO().MousePos, pose, world);
            selectedSlot_ = hit >= 0 ? doc_.skeleton().slots[hit].name : "";
            if (hit >= 0) selected_ = doc_.skeleton().bones[doc_.skeleton().slots[hit].bone].name;
            return;
        }
        if (!animation()) {
            error_ = "Choose an animation in the timeline first: deforming sets keys.";
            return;
        }
        dragging_ = true;
        dragWorld_ = mouse;
        deformStart_ = pose.slots[slot].deform;
        deformStart_.resize(points.size());
        deformPull_.clear();
        for (const Vec2 p : points) {
            const double distance = std::hypot(p.x - mouse.x, p.y - mouse.y);
            const double t = std::clamp(1 - (distance - nearest) / reach, 0.0, 1.0);
            deformPull_.push_back(t * t * (3 - 2 * t));
        }
        return;
    }
    if (!dragging_) return;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || !a || a->mesh.points.size() != deformPull_.size()) {
        dragging_ = false;
        doc_.endMerge();
        return;
    }
    if (ImGui::GetIO().MouseDelta.x == 0 && ImGui::GetIO().MouseDelta.y == 0) return;
    const std::vector<Affine> transforms = doc_.skeleton().pointTransforms(slot, *a, world);
    Json offsets = Json::array();
    for (size_t i = 0; i < transforms.size(); ++i) {
        Vec2 offset = deformStart_[i];
        if (deformPull_[i] > 0 && transforms[i].invertible()) {
            // Only the direction part: a movement, not a position.
            Affine inverse = transforms[i].inverse();
            inverse.x = inverse.y = 0;
            const Vec2 move = inverse.apply({mouse.x - dragWorld_.x, mouse.y - dragWorld_.y});
            offset = {offset.x + move.x * deformPull_[i], offset.y + move.y * deformPull_[i]};
        }
        offsets.push_back({round2(offset.x), round2(offset.y)});
    }
    execute({{"op", "set_deform_key"}, {"animation", animation_}, {"slot", selectedSlot_}, {"attachment", a->name},
             {"time", time_}, {"offsets", std::move(offsets)}},
            "viewport.deform");
}

void Editor::inspectorPanel() {
    if (ImGui::Begin("Properties")) {
        const int index = doc_.skeleton().find(selected_);
        if (doc_.skeleton().findSlot(selectedSlot_) < 0) selectedSlot_.clear();
        if (!selectedSlot_.empty()) {
            slotInspector();
        } else if (index < 0) {
            ImGui::TextDisabled("Select a bone to edit it.");
        } else {
            const Bone bone = currentPose().bones[index];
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
            const auto drag = [&](const char* label, double& value, float speed) {
                const bool changed = ImGui::DragScalar(label, ImGuiDataType_Double, &value, speed,
                                                       nullptr, nullptr, "%.2f");
                return changed && std::isfinite(value);
            };
            const auto field = [&](const char* label, Channel channel, float speed) {
                double value = bone.*boneMember(channel);
                if (drag(label, value, speed))
                    editBone({{channel, value}}, selected_ + "." + channelName(channel));
                if (ImGui::IsItemDeactivated()) doc_.endMerge();
            };
            ImGui::SeparatorText(animation() ? "Pose (edits set keys)" : "Setup pose");
            field("X", Channel::X, 0.5f);
            field("Y", Channel::Y, 0.5f);
            field("Rotation", Channel::Rotation, 0.5f);
            field("Scale X", Channel::ScaleX, 0.01f);
            field("Scale Y", Channel::ScaleY, 0.01f);
            field("Shear X", Channel::ShearX, 0.5f);
            field("Shear Y", Channel::ShearY, 0.5f);
            ImGui::SeparatorText("Bone");
            double length = bone.length;
            if (drag("Length", length, 0.5f))
                execute({{"op", "set_bone"}, {"name", selected_}, {"length", std::max(length, 0.0)}},
                        selected_ + ".length");
            if (ImGui::IsItemDeactivated()) doc_.endMerge();
            if (ImGui::Button("Mirror to Other Side")) {
                const std::string name = bone.name;
                execute({{"op", "mirror_bone"}, {"name", name}});
            }
            ImGui::SetItemTooltip("Copies this bone and all below it, with pictures, meshes and physics.\nNames with left and right, or l and r, are swapped.");
            ikInspector(index);
            physicsInspector(index);
            ImGui::PopItemWidth();
        }
    }
    ImGui::End();
}

// ---------------------------------------------------------------- chat

std::string Editor::chatContext() const {
    std::string context = "Open file: " + doc_.path().filename().string();
    if (animation()) {
        char time[32];
        SDL_snprintf(time, sizeof time, "%.2f", time_);
        context += "; shown animation: " + animation_ + " at " + time + " s";
    } else {
        context += "; shown: the setup pose";
    }
    if (!selected_.empty()) context += "; selected bone: " + selected_;
    if (!selectedSlot_.empty()) context += "; selected slot: " + selectedSlot_;
    return context;
}

void Editor::sendChat(const std::string& text) {
    static constexpr const char* models[] = {"claude-opus-5-6", "claude-sonnet-5-6", "claude-haiku-5-5"};
    attempt([&] {
        if (doc_.path().empty()) throw std::runtime_error("Save the skeleton first: the chat works on the file.");
        if (doc_.dirty()) doc_.save(doc_.path());
        const auto folder = std::filesystem::absolute(doc_.path()).parent_path();
        agent_.send(text, chatContext(), folder, models[chatModel_]);
        chatUndo_ = doc_.undoCount();
        chatText_.clear();
    });
}

void Editor::undoChat() {
    if (!chatUndo_) return;
    while (doc_.undoCount() > *chatUndo_) undo();
    chatUndo_.reset();
    // The agent reads the file, so it has to match what is shown here.
    save();
}

void Editor::chatPanel() {
    if (ImGui::Begin("Chat")) {
        ImGui::BeginDisabled(agent_.busy());
        ImGui::SetNextItemWidth(130);
        ImGui::Combo("##model", &chatModel_, "Opus 5.6\0Sonnet 5.6\0Haiku 5.5\0");
        ImGui::SameLine();
        if (ImGui::Button("New Chat")) {
            agent_.clear();
            chatUndo_.reset();
        }
        ImGui::EndDisabled();
        ImGui::Separator();

        const float inputHeight = ImGui::GetTextLineHeight() * 4 + ImGui::GetFrameHeightWithSpacing() + 24;
        if (ImGui::BeginChild("messages", {0, -inputHeight})) {
            if (agent_.messages().empty())
                ImGui::TextWrapped("Ask for a change, such as \"make the wave slower and add a blink\". "
                                   "Uses the Claude Code installed on this computer.");
            ImGui::PushTextWrapPos();
            for (const Agent::Message& m : agent_.messages()) {
                ImVec4 color = ImGui::GetStyleColorVec4(ImGuiCol_Text);
                if (m.kind == Agent::Message::Kind::User) color = {1.0f, 0.78f, 0.4f, 1};
                if (m.kind == Agent::Message::Kind::Tool) color = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
                if (m.kind == Agent::Message::Kind::Error) color = {1.0f, 0.5f, 0.5f, 1};
                ImGui::PushStyleColor(ImGuiCol_Text, color);
                ImGui::TextUnformatted(m.text.c_str());
                ImGui::PopStyleColor();
                if (m.kind != Agent::Message::Kind::Tool) ImGui::Spacing();
            }
            ImGui::PopTextWrapPos();
            if (agent_.busy()) ImGui::TextDisabled("Working%.*s", 1 + static_cast<int>(ImGui::GetTime() * 2) % 3, "...");
            if (chatShown_ != agent_.messages().size()) {
                chatShown_ = agent_.messages().size();
                ImGui::SetScrollHereY(1);
            }
        }
        ImGui::EndChild();

        const bool enter = ImGui::InputTextMultiline(
            "##input", &chatText_, {-1, ImGui::GetTextLineHeight() * 4},
            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CtrlEnterForNewLine | ImGuiInputTextFlags_WordWrap);
        const bool empty = chatText_.find_first_not_of(" \n\t") == std::string::npos;
        if (agent_.busy()) {
            if (ImGui::Button("Stop")) agent_.stop();
        } else {
            ImGui::BeginDisabled(empty);
            if ((ImGui::Button(doc_.dirty() ? "Save and Send" : "Send") || enter) && !empty) sendChat(chatText_);
            ImGui::EndDisabled();
            if (chatUndo_ && doc_.undoCount() > *chatUndo_) {
                ImGui::SameLine();
                if (ImGui::Button("Undo Its Changes")) undoChat();
                ImGui::SetItemTooltip("Takes back everything that changed since your last message.");
            }
        }
    }
    ImGui::End();
}

// ---------------------------------------------------------------- timeline

void Editor::showAnimation(const std::string& name, double time) {
    animation_ = name;
    animationName_ = name;
    const Animation* a = animation();
    time_ = a ? std::clamp(snapTime(time), 0.0, a->duration) : 0;
    playing_ = false;
    clearKeys();
}

void Editor::advanceTime() {
    const Animation* a = animation();
    if (!a) {
        if (!animation_.empty()) showAnimation({});  // Removed by undo or delete.
        return;
    }
    if (playing_) {
        time_ += ImGui::GetIO().DeltaTime;
        if (time_ > a->duration) {
            if (loop_) {
                time_ = std::fmod(time_, a->duration);
            } else {
                time_ = a->duration;
                playing_ = false;
            }
        }
    }
    time_ = std::min(snapTime(time_), a->duration);
    if (playing_) physics_.update(doc_.skeleton(), doc_.skeleton().pose(a, time_).bones, ImGui::GetIO().DeltaTime);
    else physics_.reset();
}

Pose Editor::currentPose() const {
    Pose pose = doc_.skeleton().pose(animation(), time_);
    if (playing_) physics_.apply(doc_.skeleton(), pose.bones);
    return pose;
}

ImVec2 Editor::timelineToScreen(double time) const {
    return {static_cast<float>(rulerX_ + time / rulerDuration_ * rulerWidth_), rulerY_};
}

void Editor::timelinePanel() {
    if (ImGui::Begin("Timeline")) {
        timelineToolbar();
        ImGui::Separator();
        // Copied because edits made while drawing replace the document's animation.
        if (const Animation* a = animation()) {
            const Animation current = *a;
            // The key editor's column is always there, so that selecting a key does not
            // resize the dopesheet under the mouse.
            if (ImGui::BeginChild("dopesheet", {-230, 0})) graph_ ? graph(current) : dopesheet(current);
            ImGui::EndChild();
            ImGui::SameLine();
            if (ImGui::BeginChild("key")) keyEditor(current);
            ImGui::EndChild();
        } else {
            ImGui::TextDisabled("Choose or create an animation to set keys.");
        }
    }
    ImGui::End();
}

void Editor::timelineToolbar() {
    ImGui::SetNextItemWidth(160);
    if (ImGui::BeginCombo("##animation", animation() ? animation_.c_str() : "Setup pose")) {
        if (ImGui::Selectable("Setup pose", !animation())) showAnimation({});
        for (size_t i = 0; i < doc_.skeleton().animations.size(); ++i) {
            const std::string name = doc_.skeleton().animations[i].name;
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Selectable(name.c_str(), name == animation_)) showAnimation(name);
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("New")) {
        std::string name = "animation";
        for (int i = 2; doc_.skeleton().findAnimation(name); ++i) name = "animation" + std::to_string(i);
        execute({{"op", "create_animation"}, {"name", name}});
        showAnimation(name);
    }
    if (!animation()) return;

    ImGui::SameLine();
    if (ImGui::Button("Add...")) ImGui::OpenPopup("add key");
    if (ImGui::BeginPopup("add key")) {
        ImGui::SetNextItemWidth(140);
        const bool enter = ImGui::InputText("##event", &eventName_, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if ((ImGui::Button("Event") || enter) && !eventName_.empty()) {
            execute({{"op", "set_event"}, {"animation", animation_}, {"name", eventName_}, {"time", time_}, {"number", 0}, {"text", ""}});
            ImGui::CloseCurrentPopup();
        }
        ImGui::SetItemTooltip("Tells the game that something happens now, such as a footstep.");
        if (ImGui::Selectable("Key the draw order")) {
            Json order = Json::array();
            for (const int slot : currentPose().drawOrder) order.push_back(doc_.skeleton().slots[slot].name);
            execute({{"op", "set_draw_order_key"}, {"animation", animation_}, {"time", time_}, {"order", order}});
        }
        ImGui::SetItemTooltip("Then change it with the arrows in the Slots panel.");
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Delete")) {
        execute({{"op", "delete_animation"}, {"name", animation_}});
        showAnimation({});
        return;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(130);
    ImGui::InputText("##name", &animationName_);
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        const std::string to = animationName_;
        execute({{"op", "rename_animation"}, {"name", animation_}, {"to", to}});
        if (!animation()) animation_ = to;
        animationName_ = animation_;
    } else if (!ImGui::IsItemActive()) {
        animationName_ = animation_;
    }
    ImGui::SameLine();
    if (ImGui::Button(playing_ ? "Pause" : "Play", {60, 0})) playing_ = !playing_;
    ImGui::SameLine();
    ImGui::Checkbox("Loop", &loop_);
    ImGui::SameLine();
    ImGui::Checkbox("Graph", &graph_);
    ImGui::SetItemTooltip("Shows the curves of the selected bone or slot.");
    ImGui::SameLine();
    ImGui::Checkbox("Ghosts", &ghosts_);
    ImGui::SetItemTooltip("Shows the poses shortly before (red) and after (blue) the current one.");
    ImGui::SameLine();
    double duration = animation()->duration;
    ImGui::SetNextItemWidth(80);
    ImGui::InputDouble("Duration", &duration, 0, 0, "%.2f s");
    if (ImGui::IsItemDeactivatedAfterEdit() && duration != animation()->duration)
        execute({{"op", "set_duration"}, {"name", animation_}, {"duration", duration}});
    ImGui::SameLine();
    ImGui::Text("%.2f s", time_);
}

// Time scale at the top of the dopesheet and the graph; dragging along it moves through time.
double Editor::drawRuler(ImDrawList* list, ImVec2 origin, float labelWidth, float bottom, const Animation& a) {
    constexpr float rowHeight = 20, padding = 10;
    rulerX_ = origin.x + labelWidth;
    rulerY_ = origin.y + rowHeight / 2;
    rulerWidth_ = std::max(ImGui::GetContentRegionAvail().x - labelWidth - padding, 50.0f);
    // Keep the scale fixed while a key is dragged past the end and extends the animation.
    if (!keyDragging_) rulerDuration_ = a.duration;
    double step = 0.1;
    while (step / rulerDuration_ * rulerWidth_ < 45) step *= step < 0.15 ? 5 : 2;
    for (int i = 0; i * step <= rulerDuration_ + 1e-9; ++i) {
        const float x = timelineToScreen(i * step).x;
        list->AddLine({x, origin.y}, {x, bottom}, IM_COL32(255, 255, 255, 25));
        char label[16];
        SDL_snprintf(label, sizeof label, "%.1f", i * step);
        list->AddText({x + 3, origin.y}, IM_COL32(170, 170, 180, 255), label);
    }
    const double mouse = std::max(0.0, std::round((ImGui::GetIO().MousePos.x - rulerX_) / rulerWidth_ * rulerDuration_ * 100) / 100);
    ImGui::SetCursorScreenPos({rulerX_ - padding, origin.y});
    ImGui::InvisibleButton("ruler", {rulerWidth_ + 2 * padding, rowHeight});
    if (ImGui::IsItemActive()) {
        playing_ = false;
        time_ = std::min(mouse, a.duration);
    }
    return mouse;
}

ImVec2 Editor::graphToScreen(double time, double value) const {
    return {timelineToScreen(time).x, static_cast<float>(graphBottom_ - (value - graphLow_) / (graphHigh_ - graphLow_) * (graphBottom_ - graphTop_))};
}

// The curves of the selected bone or slot. Keys move in time and value, the handles of the last
// clicked key shape the way to the next one.
void Editor::graph(const Animation& a) {
    constexpr float labelWidth = 110;
    static constexpr ImU32 colors[] = {IM_COL32(240, 110, 100, 255), IM_COL32(120, 210, 120, 255), IM_COL32(110, 170, 250, 255), IM_COL32(245, 190, 90, 255),
                                       IM_COL32(200, 140, 240, 255), IM_COL32(100, 215, 215, 255), IM_COL32(235, 140, 190, 255)};
    const Skeleton& s = doc_.skeleton();
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 origin = ImGui::GetCursorScreenPos(), room = ImGui::GetContentRegionAvail();
    std::vector<const Track*> tracks;
    for (const Track& t : a.tracks)
        if (selectedSlot_.empty() ? !isSlotChannel(t.channel) && s.bones[t.target].name == selected_
                                  : isSlotChannel(t.channel) && s.slots[t.target].name == selectedSlot_)
            tracks.push_back(&t);
    const float bottom = origin.y + std::max(room.y, 80.0f);
    const double mouseTime = drawRuler(list, origin, labelWidth, bottom, a);
    if (tracks.empty()) {
        ImGui::SetCursorScreenPos({rulerX_, origin.y + 40});
        ImGui::TextDisabled("Select a bone or slot that has keys in this animation.");
        return;
    }
    graphTop_ = origin.y + 32;
    graphBottom_ = bottom - 12;
    if (!keyDragging_ && !graphHandle_) {
        double low = 1e30, high = -1e30;
        for (const Track* t : tracks)
            for (int i = 0; i <= 200; ++i) {
                const double v = t->sample(a.duration * i / 200);
                low = std::min(low, v), high = std::max(high, v);
            }
        for (const Track* t : tracks)
            for (const Key& k : t->keys) low = std::min(low, k.value), high = std::max(high, k.value);
        const double space = std::max((high - low) * 0.12, 0.05);
        graphLow_ = low - space, graphHigh_ = high + space;
    }
    double step = 0.01;
    for (int i = 0; step / (graphHigh_ - graphLow_) * (graphBottom_ - graphTop_) < 24; ++i) step *= i % 3 == 1 ? 2.5 : 2;
    for (double v = std::ceil(graphLow_ / step) * step; v <= graphHigh_; v += step) {
        const float y = graphToScreen(0, v).y;
        list->AddLine({rulerX_, y}, {rulerX_ + rulerWidth_, y}, IM_COL32(255, 255, 255, std::abs(v) < step / 2 ? 60 : 18));
        char label[24];
        SDL_snprintf(label, sizeof label, "%g", std::abs(v) < step / 2 ? 0 : std::round(v * 1000) / 1000);
        list->AddText({rulerX_ - 8 - ImGui::CalcTextSize(label).x, y - 8}, IM_COL32(170, 170, 180, 255), label);
    }

    // What is under the mouse: a handle first, then a key.
    std::optional<KeyRef> hit;
    int handle = 0;
    const std::string target = selectedSlot_.empty() ? selected_ : selectedSlot_;
    ImVec2 handles[2]{};
    const Key* active = key_ && key_->target == target ? findKey(*key_) : nullptr;
    const Key* after = nullptr;
    if (active) {
        const Track* t = a.find(targetIndex(key_->target, key_->channel), key_->channel);
        for (const Key& k : t->keys)
            if (k.time > active->time && !after) after = &k;
        if (after && active->curve.type == Curve::Type::Bezier) {
            const auto place = [&](double x, double y) { return graphToScreen(active->time + (after->time - active->time) * x, active->value + (after->value - active->value) * y); };
            handles[0] = place(active->curve.x1, active->curve.y1);
            handles[1] = place(active->curve.x2, active->curve.y2);
            for (int i = 0; i < 2; ++i)
                if (std::hypot(handles[i].x - io.MousePos.x, handles[i].y - io.MousePos.y) < 8) handle = i + 1;
        } else {
            after = nullptr;
        }
    }
    float nearest = 9;
    for (size_t row = 0; row < tracks.size(); ++row) {
        const Track& t = *tracks[row];
        const ImU32 color = colors[row % std::size(colors)];
        const float y = origin.y + 28 + 18 * static_cast<float>(row);
        list->AddRectFilled({origin.x + 2, y + 4}, {origin.x + 12, y + 14}, color);
        list->AddText({origin.x + 17, y}, ImGui::GetColorU32(ImGuiCol_Text), channelName(t.channel));
        ImVec2 last = graphToScreen(0, t.sample(0));
        const int points = std::max(2, static_cast<int>(rulerWidth_ / 2));
        for (int i = 1; i <= points; ++i) {
            const double time = a.duration * i / points;
            const ImVec2 next = graphToScreen(time, t.sample(time));
            list->AddLine(last, next, color, 1.8f);
            last = next;
        }
        for (const Key& k : t.keys) {
            const ImVec2 at = graphToScreen(k.time, k.value);
            const KeyRef ref{target, t.channel, k.time};
            const bool selected = std::find(keys_.begin(), keys_.end(), ref) != keys_.end();
            list->AddNgonFilled(at, 6, selected ? IM_COL32(255, 255, 255, 255) : color, 4);
            if (const float d = std::hypot(at.x - io.MousePos.x, at.y - io.MousePos.y); d < nearest) nearest = d, hit = ref;
        }
    }
    if (after)
        for (int i = 0; i < 2; ++i) {
            const Key& anchor = i ? *after : *active;
            list->AddLine(graphToScreen(anchor.time, anchor.value), handles[i], IM_COL32(255, 190, 70, 160));
            list->AddCircleFilled(handles[i], 5, IM_COL32(255, 190, 70, 255));
        }

    const bool over = io.MousePos.x > rulerX_ - 12 && io.MousePos.y > origin.y + 20 && io.MousePos.y < bottom;
    if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsWindowHovered()) {
        playing_ = false;
        if (handle) {
            graphHandle_ = handle;
        } else if (hit) {
            const bool selected = std::find(keys_.begin(), keys_.end(), *hit) != keys_.end();
            if (io.KeyShift && selected) {
                std::erase(keys_, *hit);
                key_ = keys_.empty() ? std::nullopt : std::optional(keys_.back());
            } else {
                if (!selected && !io.KeyShift) keys_.clear();
                if (!selected) keys_.push_back(*hit);
                key_ = hit;
                time_ = hit->time;
                keyDragging_ = true;
                keyStart_ = keys_;
                keyGrab_ = hit->time;
                dragWorld_ = {io.MousePos.x, io.MousePos.y};
                keyValues_.clear();
                for (const KeyRef& k : keys_) {
                    const Key* key = findKey(k);
                    keyValues_.push_back(key ? key->value : 0);
                }
            }
        } else {
            box_ = io.MousePos;
            if (!io.KeyShift) clearKeys();
        }
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        if (keyDragging_ || graphHandle_) doc_.endMerge();
        keyDragging_ = false;
        graphHandle_ = 0;
    }
    const double perPixel = (graphHigh_ - graphLow_) / (graphBottom_ - graphTop_);
    if (graphHandle_ && active && after && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0)) {
        Curve c = active->curve;
        const double x = std::clamp(((io.MousePos.x - rulerX_) / rulerWidth_ * rulerDuration_ - active->time) / (after->time - active->time), 0.0, 1.0);
        const double value = graphHigh_ - (io.MousePos.y - graphTop_) * perPixel, rise = after->value - active->value;
        // Between two equal values a curve has no height, so only the timing can be shaped.
        const double y = std::abs(rise) > 1e-9 ? std::clamp((value - active->value) / rise, -4.0, 5.0) : graphHandle_ == 1 ? c.y1 : c.y2;
        (graphHandle_ == 1 ? c.x1 : c.x2) = round2(x);
        (graphHandle_ == 1 ? c.y1 : c.y2) = round2(y);
        Json set = keyCommand("set_key");
        set["value"] = active->value;
        set["curve"] = {c.x1, c.y1, c.x2, c.y2};
        execute(set, "graph.handle");
    } else if (keyDragging_ && keyStart_.size() == keys_.size() && keyValues_.size() == keys_.size() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        // Shift keeps the drag straight.
        const double dx = io.MousePos.x - dragWorld_.x, dy = io.MousePos.y - dragWorld_.y;
        if (!io.KeyShift || std::abs(dx) >= std::abs(dy)) moveKeys(mouseTime - keyGrab_);
        if (!io.KeyShift || std::abs(dy) > std::abs(dx)) {
            Json commands = Json::array();
            for (size_t i = 0; i < keys_.size(); ++i) {
                Json set = keyCommand("set_key", keys_[i]);
                set["value"] = std::round((keyValues_[i] - dy * perPixel) * 1000) / 1000;
                commands.push_back(std::move(set));
            }
            attempt([&] { doc_.executeAll(commands, "timeline.move"); });
        }
    }
    if (box_) {
        const ImVec2 m = io.MousePos, low{std::min(box_->x, m.x), std::min(box_->y, m.y)}, high{std::max(box_->x, m.x), std::max(box_->y, m.y)};
        list->AddRectFilled(low, high, IM_COL32(255, 190, 70, 30));
        list->AddRect(low, high, IM_COL32(255, 190, 70, 160));
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            for (const Track* t : tracks)
                for (const Key& k : t->keys) {
                    const ImVec2 at = graphToScreen(k.time, k.value);
                    const KeyRef ref{target, t->channel, k.time};
                    if (at.x >= low.x && at.x <= high.x && at.y >= low.y && at.y <= high.y && std::find(keys_.begin(), keys_.end(), ref) == keys_.end())
                        keys_.push_back(ref);
                }
            if (!keys_.empty()) key_ = keys_.back();
            box_.reset();
        }
    }
    const float x = timelineToScreen(time_).x;
    list->AddLine({x, origin.y}, {x, bottom}, IM_COL32(255, 90, 90, 255), 1.5f);
    ImGui::SetCursorScreenPos({origin.x, bottom - 1});
    ImGui::Dummy({1, 1});
}

void Editor::dopesheet(const Animation& a) {
    constexpr float labelWidth = 170, rowHeight = 20, padding = 10;
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    rulerX_ = origin.x + labelWidth;
    rulerY_ = origin.y + rowHeight / 2;
    rulerWidth_ = std::max(ImGui::GetContentRegionAvail().x - labelWidth - padding, 50.0f);
    // Keep the scale fixed while a key is dragged past the end and extends the animation.
    if (!keyDragging_) rulerDuration_ = a.duration;
    const bool discrete = !a.deforms.empty() || !a.attachments.empty() || !a.drawOrders.empty() || !a.events.empty();
    const float bottom = origin.y + rowHeight * static_cast<float>(a.tracks.size() + 1 + (discrete ? 1 : 0));
    const auto toTime = [&](float x) {
        return std::max(0.0, std::round((x - rulerX_) / rulerWidth_ * rulerDuration_ * 100) / 100);
    };

    drawRuler(list, origin, labelWidth, bottom, a);

    for (size_t row = 0; row < a.tracks.size(); ++row) {
        const Track& track = a.tracks[row];
        const bool ofSlot = isSlotChannel(track.channel);
        const std::string target =
            ofSlot ? doc_.skeleton().slots[track.target].name : doc_.skeleton().bones[track.target].name;
        const auto selectTarget = [&] { (ofSlot ? selectedSlot_ : (selectedSlot_.clear(), selected_)) = target; };
        const float y = origin.y + rowHeight * static_cast<float>(row + 1);
        if (target == (ofSlot ? selectedSlot_ : selected_))
            list->AddRectFilled({origin.x, y}, {rulerX_ + rulerWidth_ + padding, y + rowHeight},
                                IM_COL32(255, 190, 70, 22));
        ImGui::PushID(static_cast<int>(row));
        ImGui::SetCursorScreenPos({origin.x, y});
        if (ImGui::InvisibleButton("label", {labelWidth - padding, rowHeight})) selectTarget();
        list->PushClipRect({origin.x, y}, {origin.x + labelWidth - padding, y + rowHeight}, true);
        list->AddText({origin.x + 4, y + 2}, ImGui::GetColorU32(ImGuiCol_Text),
                      (target + "  " + channelName(track.channel)).c_str());
        list->PopClipRect();
        for (size_t i = 0; i < track.keys.size(); ++i) {
            const double time = track.keys[i].time;
            const KeyRef ref{target, track.channel, time};
            const bool selected = std::find(keys_.begin(), keys_.end(), ref) != keys_.end();
            const float x = timelineToScreen(time).x;
            ImGui::PushID(static_cast<int>(i));
            ImGui::SetCursorScreenPos({x - 6, y + 4});
            ImGui::InvisibleButton("key", {12, 12});
            if (ImGui::IsItemActivated()) {
                playing_ = false;
                selectTarget();
                // Shift adds and removes; a click on a selected key keeps the others, to drag them.
                if (ImGui::GetIO().KeyShift && selected) {
                    std::erase(keys_, ref);
                    key_ = keys_.empty() ? std::nullopt : std::optional(keys_.back());
                } else {
                    if (!selected && !ImGui::GetIO().KeyShift) keys_.clear();
                    if (!selected) keys_.push_back(ref);
                    key_ = ref;
                }
                time_ = time;
            }
            ImGui::PopID();
            list->AddNgonFilled({x, y + rowHeight / 2}, 6,
                                selected ? IM_COL32(255, 190, 70, 255) : IM_COL32(140, 190, 235, 255), 4);
        }
        ImGui::PopID();
    }

    if (discrete) {
        // One shared row: images, draw order and events. Hover for details, right click to delete.
        const float y = origin.y + rowHeight * static_cast<float>(a.tracks.size() + 1);
        list->AddText({origin.x + 4, y + 2}, ImGui::GetColorU32(ImGuiCol_Text), "deform, switches, events");
        int id = 0;
        const auto marker = [&](double time, ImU32 color, const std::string& label, const Json& remove) {
            const float x = timelineToScreen(time).x;
            ImGui::PushID(100000 + id++);
            ImGui::SetCursorScreenPos({x - 6, y + 4});
            ImGui::InvisibleButton("marker", {12, 12}, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", label.c_str());
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) time_ = time;
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) execute(remove);
            ImGui::PopID();
            list->AddRectFilled({x - 4, y + 6}, {x + 4, y + 14}, color);
        };
        for (const AttachmentKey& k : a.attachments) {
            const std::string& slot = doc_.skeleton().slots[k.slot].name;
            marker(k.time, IM_COL32(130, 210, 150, 255), slot + ": " + (k.attachment.empty() ? "(none)" : k.attachment),
                   {{"op", "delete_attachment_key"}, {"animation", animation_}, {"slot", slot}, {"time", k.time}});
        }
        for (const DeformTrack& t : a.deforms) {
            const std::string& slot = doc_.skeleton().slots[t.slot].name;
            for (const DeformKey& k : t.keys)
                marker(k.time, IM_COL32(240, 200, 110, 255), slot + ": deform",
                       {{"op", "delete_deform_key"}, {"animation", animation_}, {"slot", slot},
                        {"attachment", t.attachment}, {"time", k.time}});
        }
        for (const DrawOrderKey& k : a.drawOrders)
            marker(k.time, IM_COL32(200, 150, 230, 255), "draw order",
                   {{"op", "delete_draw_order_key"}, {"animation", animation_}, {"time", k.time}});
        for (const EventKey& k : a.events)
            marker(k.time, IM_COL32(240, 130, 130, 255), "event: " + k.name,
                   {{"op", "delete_event"}, {"animation", animation_}, {"name", k.name}, {"time", k.time}});
    }

    // Dragging is tracked here, not per item, because a key's item id changes as keys reorder.
    const bool overRows = mouse.x > rulerX_ - padding && mouse.y > origin.y + rowHeight;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && overRows) {
        const bool onKey = ImGui::IsAnyItemActive() || (key_ && std::abs(mouse.x - timelineToScreen(key_->time).x) <= 6 && ImGui::IsAnyItemHovered());
        if (onKey && key_ && std::abs(mouse.x - timelineToScreen(key_->time).x) <= 6) {
            keyDragging_ = true;
            keyStart_ = keys_;
            keyGrab_ = key_->time;
        } else if (!onKey) {
            box_ = mouse;
            if (!ImGui::GetIO().KeyShift) clearKeys();
        }
    }
    if (keyDragging_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        keyDragging_ = false;
        doc_.endMerge();
    }
    if (keyDragging_ && key_ && keyStart_.size() == keys_.size() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) moveKeys(toTime(mouse.x) - keyGrab_);
    if (box_) {
        const ImVec2 low{std::min(box_->x, mouse.x), std::min(box_->y, mouse.y)}, high{std::max(box_->x, mouse.x), std::max(box_->y, mouse.y)};
        list->AddRectFilled(low, high, IM_COL32(255, 190, 70, 30));
        list->AddRect(low, high, IM_COL32(255, 190, 70, 160));
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            for (size_t row = 0; row < a.tracks.size(); ++row) {
                const float y = origin.y + rowHeight * (static_cast<float>(row) + 1.5f);
                if (y < low.y || y > high.y) continue;
                const Track& t = a.tracks[row];
                for (const Key& k : t.keys) {
                    const float x = timelineToScreen(k.time).x;
                    const KeyRef ref{isSlotChannel(t.channel) ? doc_.skeleton().slots[t.target].name : doc_.skeleton().bones[t.target].name, t.channel, k.time};
                    if (x >= low.x && x <= high.x && std::find(keys_.begin(), keys_.end(), ref) == keys_.end()) keys_.push_back(ref);
                }
            }
            if (!keys_.empty()) key_ = keys_.back();
            box_.reset();
        }
    }

    const float x = timelineToScreen(time_).x;
    list->AddLine({x, origin.y}, {x, bottom}, IM_COL32(255, 90, 90, 255), 1.5f);
    ImGui::SetCursorScreenPos({origin.x, bottom});
    ImGui::Dummy({1, 1});
}

void Editor::keyEditor(const Animation& a) {
    if (!key_) {
        ImGui::TextDisabled("Select a key to edit it.\nDrag a box to select several.");
        ImGui::BeginDisabled(copied_.empty());
        if (ImGui::Button("Paste")) pasteKeys(false);
        ImGui::SameLine();
        if (ImGui::Button("Paste Mirrored")) pasteKeys(true);
        ImGui::EndDisabled();
        return;
    }
    // Keys that undo or another edit removed are no longer selected.
    if (!keyDragging_) std::erase_if(keys_, [&](const KeyRef& k) { return !findKey(k); });
    if (keys_.size() > 1) ImGui::TextDisabled("%d keys selected", static_cast<int>(keys_.size()));
    const Track* track = a.find(targetIndex(key_->target, key_->channel), key_->channel);
    const Key* found = nullptr;
    if (track)
        for (const Key& k : track->keys)
            if (k.time == key_->time) found = &k;
    if (!found) {  // Removed by undo or by another edit.
        if (!keyDragging_) keys_.empty() ? key_.reset() : void(key_ = keys_.back());
        return;
    }
    Key key = *found;
    const auto apply = [&](const char* mergeKey) {
        const Curve& c = key.curve;
        Json command = keyCommand("set_key");
        command["value"] = key.value;
        if (c.type == Curve::Type::Linear) command["curve"] = "linear";
        if (c.type == Curve::Type::Stepped) command["curve"] = "stepped";
        if (c.type == Curve::Type::Bezier) command["curve"] = {c.x1, c.y1, c.x2, c.y2};
        execute(command, mergeKey);
    };

    ImGui::PushItemWidth(-60);
    if (ImGui::DragScalar("Value", ImGuiDataType_Double, &key.value, isFactor(key_->channel) ? 0.01f : 0.5f,
                          nullptr, nullptr, "%.2f") &&
        std::isfinite(key.value))
        apply("key.value");
    if (ImGui::IsItemDeactivated()) doc_.endMerge();
    int type = static_cast<int>(key.curve.type);
    if (ImGui::Combo("Curve", &type, "Linear\0Stepped\0Bezier\0")) {
        key.curve.type = static_cast<Curve::Type>(type);
        apply("");
    }
    ImGui::PopItemWidth();

    // Curve preview; the two handles can be dragged when the curve is a Bezier.
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const float size = std::min(room.x, room.y) - 24;
    if (size < 40) return;
    ImGui::SetCursorPos({ImGui::GetCursorPosX() + 12, ImGui::GetCursorPosY() + 12});
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* list = ImGui::GetWindowDrawList();
    const auto point = [&](double x, double y) {
        return ImVec2(static_cast<float>(p.x + x * size), static_cast<float>(p.y + (1 - y) * size));
    };
    list->AddRect(p, {p.x + size, p.y + size}, IM_COL32(255, 255, 255, 50));
    ImVec2 last = point(0, 0);
    for (int i = 1; i <= 64; ++i) {
        const ImVec2 next = point(i / 64.0, key.curve.evaluate(i / 64.0));
        list->AddLine(last, next, IM_COL32(140, 190, 235, 255), 2);
        last = next;
    }
    ImGui::Dummy({size, size});
    if (key.curve.type != Curve::Type::Bezier) return;
    const auto handle = [&](const char* id, double& x, double& y, ImVec2 anchor) {
        const ImVec2 at = point(x, y);
        ImGui::SetCursorScreenPos({at.x - 7, at.y - 7});
        ImGui::InvisibleButton(id, {14, 14});
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0)) {
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            x = std::clamp(round2((mouse.x - p.x) / size), 0.0, 1.0);
            y = std::clamp(round2(1 - (mouse.y - p.y) / size), -1.0, 2.0);
            apply(id);
        }
        if (ImGui::IsItemDeactivated()) doc_.endMerge();
        list->AddLine(anchor, at, IM_COL32(255, 190, 70, 140));
        list->AddCircleFilled(at, 5, IM_COL32(255, 190, 70, 255));
    };
    handle("key.handle1", key.curve.x1, key.curve.y1, point(0, 0));
    handle("key.handle2", key.curve.x2, key.curve.y2, point(1, 1));
    ImGui::SetCursorScreenPos({p.x, p.y + size});
    ImGui::Dummy({size, 1});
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

int Editor::boneAt(ImVec2 mouse, const std::vector<Bone>& bones, const std::vector<Affine>& world) const {
    int best = -1;
    float bestDistance = kPickRadius;
    for (size_t i = 0; i < world.size(); ++i) {
        const ImVec2 a = worldToScreen({world[i].x, world[i].y});
        const ImVec2 b = worldToScreen(world[i].apply({bones[i].length, 0}));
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

        Pose pose = currentPose();
        std::vector<Affine> world = worldTransforms(pose.bones);
        if (fitFrames_ > 0) {
            --fitFrames_;
            fitView(pose, world);
        }
        int hoveredBone = -1;
        if (hovered && !dragging_) {
            hoveredBone = boneAt(io.MousePos, pose.bones, world);
            const int slot = hoveredBone < 0 ? slotAt(io.MousePos, pose, world) : -1;
            if (slot >= 0) hoveredBone = doc_.skeleton().slots[slot].bone;
        }
        if (tool_ == Tool::Deform) handleDeform(pose, world, hovered);
        else if (tool_ == Tool::Weights) handleWeights(pose, world, hovered);
        else if (tool_ == Tool::Mesh) handleMesh(pose, world, hovered);
        else handleTool(pose.bones, world, hoveredBone, hovered);
        pose = currentPose();  // The tool may have edited the skeleton.
        world = worldTransforms(pose.bones);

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
        if (const Animation* a = animation(); a && ghosts_ && !playing_)
            for (int i = 3; i >= 1; --i)
                for (const int side : {-1, 1}) {
                    double time = time_ + side * i * 0.1;
                    if (loop_) time = std::fmod(time + a->duration * 100, a->duration);
                    else if (time < 0 || time > a->duration) continue;
                    const Pose other = doc_.skeleton().pose(a, time);
                    const double strength = 0.26 - 0.06 * i;
                    drawSlots(list, other, worldTransforms(other.bones), side < 0 ? Color{1, 0.45, 0.45, strength} : Color{0.45, 0.65, 1, strength});
                }
        drawSlots(list, pose, world);
        drawSkeleton(list, pose.bones, world, hoveredBone < static_cast<int>(world.size()) ? hoveredBone : -1);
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
        toolButton("Deform (R)", Tool::Deform);
        toolButton("Mesh (T)", Tool::Mesh);
        toolButton("Weights (P)", Tool::Weights);
        ImGui::TextDisabled("%.0f%%   %s", zoom_ * 100, animation() ? animation_.c_str() : "setup pose");
        // Options of the current tool, on a line of their own.
        ImGui::SetCursorScreenPos({viewPos_.x + 10, viewPos_.y + 40});
        if (tool_ == Tool::Weights) {
            int brush = static_cast<int>(brush_);
            ImGui::RadioButton("Add", &brush, 0);
            ImGui::SameLine();
            ImGui::RadioButton("Remove", &brush, 1);
            ImGui::SameLine();
            ImGui::RadioButton("Smooth", &brush, 2);
            brush_ = static_cast<Brush>(brush);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(110);
            ImGui::SliderFloat("Strength", &strength_, 0.05f, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SameLine();
        }
        if (tool_ == Tool::Mesh) ImGui::TextDisabled("Click adds or selects a point, dragging moves it, Alt-click or Delete takes it out");
        if (tool_ == Tool::Deform || tool_ == Tool::Weights) {
            ImGui::SetNextItemWidth(110);
            ImGui::SliderFloat("Radius", &deformRadius_, 1, 400, "%.0f", ImGuiSliderFlags_Logarithmic);
        }
    }
    ImGui::End();
}

void Editor::drawRender(int frames) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    const Animation* a = animation();
    const ImVec2 cell{viewport->Size.x / static_cast<float>(frames), viewport->Size.y};
    viewSize_ = cell;
    fitView(doc_.skeleton().pose(nullptr, 0), doc_.skeleton().worldTransforms());
    for (int i = 0; i < frames; ++i) {
        const double time = frames > 1 && a ? a->duration * i / (frames - 1) : time_;
        const Pose pose = doc_.skeleton().pose(a, time);
        const std::vector<Affine> world = worldTransforms(pose.bones);
        viewPos_ = {viewport->Pos.x + cell.x * static_cast<float>(i), viewport->Pos.y};
        list->PushClipRect(viewPos_, {viewPos_.x + cell.x, viewPos_.y + cell.y}, true);
        drawSlots(list, pose, world);
        if (doc_.skeleton().slots.empty()) drawSkeleton(list, pose.bones, world, -1);
        char label[32];
        SDL_snprintf(label, sizeof label, "%.2f s", time);
        if (a) list->AddText({viewPos_.x + 8, viewPos_.y + 6}, IM_COL32(170, 170, 180, 255), label);
        list->PopClipRect();
    }
}

const Attachment* Editor::shownAttachment(const Pose& pose, int slot) const {
    return doc_.skeleton().attachment(slot, pose.slots[slot].attachment, skin_);
}

void Editor::drawSlots(ImDrawList* list, const Pose& pose, const std::vector<Affine>& world, const Color& ghost) {
    const Skeleton& s = doc_.skeleton();
    for (const int index : pose.drawOrder) {
        const Attachment* a = shownAttachment(pose, index);
        if (!a) continue;
        const ImageCache::Image& image = images_.get(doc_.path().parent_path() / a->image);
        const std::vector<Vec2> points = s.worldPoints(index, *a, pose, world);
        const Mesh mesh = a->geometry();
        if (!image.texture) {
            for (const auto& t : mesh.triangles)
                list->AddTriangle(worldToScreen(points[t[0]]), worldToScreen(points[t[1]]), worldToScreen(points[t[2]]),
                                  IM_COL32(230, 90, 90, 200));
            continue;
        }
        const Color& c = pose.slots[index].color;
        const auto channel = [&](int i) { return static_cast<float>(c[i] * ghost[i] * (i < 3 ? c[3] * ghost[3] : 1)); };
        const ImU32 tint = ImGui::ColorConvertFloat4ToU32({channel(0), channel(1), channel(2), channel(3)});
        list->AddCallback(setBlend, reinterpret_cast<void*>(static_cast<intptr_t>(s.slots[index].blend)));
        list->PushTexture(static_cast<ImTextureID>(image.texture));
        const std::vector<DrawPoint> corners = s.drawPoints(index, pose, world, skin_);
        const int count = static_cast<int>(corners.size());
        list->PrimReserve(count, count);
        for (const DrawPoint& p : corners)
            list->PrimVtx(worldToScreen(p.position), {static_cast<float>(p.texture.x), static_cast<float>(p.texture.y)}, tint);
        list->PopTexture();
    }
    list->AddCallback(ImGui::GetPlatformIO().DrawCallback_ResetRenderState, nullptr);
    if (ghost[3] < 1) return;
    if (tool_ == Tool::Weights) drawWeights(list, pose, world);
    if (const int index = s.findSlot(selectedSlot_); index >= 0) {
        if (const Attachment* a = shownAttachment(pose, index)) {
            const std::vector<Vec2> points = s.worldPoints(index, *a, pose, world);
            const ImU32 color = IM_COL32(255, 190, 70, a->hasMesh() ? 110 : 200);
            for (const auto& t : a->geometry().triangles)
                for (int i = 0; i < 3; ++i) {
                    if (!a->hasMesh() && t[i] + t[(i + 1) % 3] == 2 && t[i] != 1) continue;  // The rectangle's diagonal.
                    list->AddLine(worldToScreen(points[t[i]]), worldToScreen(points[t[(i + 1) % 3]]), color, 1.5f);
                }
            if (a->hasMesh())
                for (size_t i = 0; i < points.size(); ++i) {
                    const bool chosen = tool_ == Tool::Mesh && static_cast<int>(i) == meshPoint_;
                    list->AddCircleFilled(worldToScreen(points[i]), chosen ? 5.0f : 3.0f, chosen ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 190, 70, 255));
                }
        }
    }
    if ((tool_ == Tool::Deform || tool_ == Tool::Weights) && !selectedSlot_.empty())
        list->AddCircle(ImGui::GetIO().MousePos, static_cast<float>(deformRadius_ * zoom_), IM_COL32(255, 255, 255, 60));
}

int Editor::slotAt(ImVec2 screen, const Pose& pose, const std::vector<Affine>& world) const {
    for (auto it = pose.drawOrder.rbegin(); it != pose.drawOrder.rend(); ++it) {
        const Attachment* a = shownAttachment(pose, *it);
        if (!a) continue;
        const std::vector<Vec2> points = doc_.skeleton().worldPoints(*it, *a, pose, world);
        for (const auto& t : a->geometry().triangles)
            if (ImTriangleContainsPoint(worldToScreen(points[t[0]]), worldToScreen(points[t[1]]),
                                        worldToScreen(points[t[2]]), screen))
                return *it;
    }
    return -1;
}

void Editor::fitView(const Pose& pose, const std::vector<Affine>& world) {
    if (world.empty()) return;
    Vec2 min{world[0].x, world[0].y}, max = min;
    const auto include = [&](Vec2 p) {
        min = {std::min(min.x, p.x), std::min(min.y, p.y)};
        max = {std::max(max.x, p.x), std::max(max.y, p.y)};
    };
    for (size_t i = 0; i < world.size(); ++i) {
        include({world[i].x, world[i].y});
        include(world[i].apply({pose.bones[i].length, 0}));
    }
    for (size_t i = 0; i < pose.slots.size(); ++i)
        if (const Attachment* a = shownAttachment(pose, static_cast<int>(i)))
            for (const Vec2 p : doc_.skeleton().worldPoints(static_cast<int>(i), *a, pose, world)) include(p);
    center_ = {(min.x + max.x) / 2, (min.y + max.y) / 2};
    zoom_ = std::clamp(0.75 * std::min(viewSize_.x / std::max(max.x - min.x, 1.0),
                                       viewSize_.y / std::max(max.y - min.y, 1.0)),
                       0.05, 50.0);
}

void Editor::handleTool(const std::vector<Bone>& bones, const std::vector<Affine>& world, int hovered, bool viewHovered) {
    const Vec2 mouse = screenToWorld(ImGui::GetIO().MousePos);
    const int index = doc_.skeleton().find(selected_);
    // Transform of the selected bone's parent; edits happen in this space.
    Affine parent;
    if (index >= 0 && bones[index].parent >= 0) parent = world[bones[index].parent];

    const auto mouseAngle = [&] {
        const Vec2 p = parent.inverse().apply(mouse);
        const Bone& bone = bones[index];
        return std::atan2(p.y - bone.y, p.x - bone.x) * kDegrees;
    };

    if (viewHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        playing_ = false;
        clearKeys();
        selectedSlot_.clear();
        if (tool_ == Tool::Create) {
            showAnimation({});  // Bones are created in the setup pose.
            dragging_ = true;
            dragWorld_ = mouse;
        } else if (tool_ == Tool::Select || index < 0) {
            selected_ = hovered >= 0 ? bones[hovered].name : "";
        } else if (hovered >= 0 && hovered != index) {
            selected_ = bones[hovered].name;
        } else if (parent.invertible()) {
            dragging_ = true;
            dragGrab_ = {world[index].x - mouse.x, world[index].y - mouse.y};
            dragAngle_ = mouseAngle();
            dragRotation_ = bones[index].rotation;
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
        editBone({{Channel::X, round2(p.x)}, {Channel::Y, round2(p.y)}}, "viewport.move");
    } else if (tool_ == Tool::Rotate) {
        // Accumulate small steps so that turning past 180 degrees does not jump.
        const double angle = mouseAngle();
        dragRotation_ += std::remainder(angle - dragAngle_, 360.0);
        dragAngle_ = angle;
        editBone({{Channel::Rotation, round2(dragRotation_)}}, "viewport.rotate");
    }
}

void Editor::drawSkeleton(ImDrawList* list, const std::vector<Bone>& bones, const std::vector<Affine>& world, int hovered) const {
    const int selected = doc_.skeleton().find(selected_);
    for (int i = 0; i < static_cast<int>(world.size()); ++i) {
        const Bone& bone = bones[i];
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
            // Clockwise and in one piece: ImGui smooths edges outwards only in that order.
            list->AddQuadFilled(a, right, b, left, color);
        }
        list->AddCircleFilled(a, 4, IM_COL32(25, 25, 30, 255));
        list->AddCircle(a, 4, color, 0, 2);
        if (i == selected || i == hovered)
            list->AddText({a.x + 10, a.y - 20}, IM_COL32(255, 255, 255, 230), bone.name.c_str());
    }
}

}  // namespace kukla
