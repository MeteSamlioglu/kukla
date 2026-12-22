#pragma once

#include <imgui.h>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "agent.h"
#include "document.h"
#include "images.h"
#include "physics.h"

struct SDL_Window;

namespace kukla {

class Editor {
public:
    enum class Tool { Select, Move, Rotate, Create, Deform, Weights, Mesh };
    enum class Brush { Add, Remove, Smooth };

    explicit Editor(SDL_Window* window);

    void open(const std::filesystem::path& path);
    // Files dropped on the window: opens a skeleton, adds an image or imports layers.
    void drop(const std::vector<std::filesystem::path>& paths);
    // Adds a Photoshop file's layers, or images exported from one canvas, at their places. The
    // canvas stands on the X axis, centered. Images go to a new folder next to the skeleton.
    void importLayers(const std::vector<std::filesystem::path>& paths);
    // Draws only the character over the whole window: `frames` poses side by side, evenly
    // spread over the shown animation, or the current pose when frames is 1.
    void drawRender(int frames);
    void draw();         // Call once per frame, inside an ImGui frame.
    void requestQuit();  // Asks about unsaved changes first.
    bool shouldQuit() const { return quit_; }

    void sendChat(const std::string& text);
    const Agent& agent() const { return agent_; }
    void undoChat();  // Takes back every change since the last chat message.
    const Document& document() const { return doc_; }
    const std::string& selection() const { return selected_; }
    void select(const std::string& bone) { selected_ = bone; }
    void selectSlot(const std::string& slot) { selectedSlot_ = slot; }
    void setDeformRadius(float radius) { deformRadius_ = radius; }
    void setBrush(Brush brush, float strength) { brush_ = brush, strength_ = strength; }
    void setPaintBone(const std::string& bone) { paintBone_ = bone; }
    void setTool(Tool tool) { tool_ = tool; }
    // Works on the selected keys. Pasting starts at the shown time; keys of a single bone go to the
    // selected bone, and mirrored ones to the other side.
    size_t selectedKeys() const { return keys_.size(); }
    void selectAllKeys();
    void showGraph(bool on) { graph_ = on; }
    void showGhosts(bool on) { ghosts_ = on; }
    ImVec2 graphToScreen(double time, double value) const;
    void copyKeys();
    void pasteKeys(bool mirrored);
    // Shows an animation at a time; an empty name shows the setup pose.
    void showAnimation(const std::string& name, double time = 0);
    double time() const { return time_; }
    // Screen position of a time on the timeline ruler.
    ImVec2 timelineToScreen(double time) const;
    ImVec2 worldToScreen(Vec2 world) const;

private:
    enum class Dialog { Open, Save, Image, Layers };
    // Shared with SDL's file dialog callback, which may outlive the editor.
    struct DialogResult {
        std::mutex mutex;
        std::optional<std::pair<Dialog, std::vector<std::filesystem::path>>> paths;
        std::string error;
    };

    void execute(const Json& command, const std::string& mergeKey = {});
    // Edits bone properties given as final posed values. In setup mode this changes the
    // setup pose, in animation mode it sets keys at the current time.
    void editBone(const std::vector<std::pair<Channel, double>>& values, const std::string& mergeKey);
    void attempt(const std::function<void()>& action);
    void undo();
    void redo();
    void createChild();
    void deleteSelected();
    std::string uniqueName() const;

    void showDialog(Dialog dialog);
    void pollDialog();
    void save();
    void confirmDiscard(std::function<void()> next);

    void shortcuts();
    void menuBar();
    void dockspace();
    const Animation* animation() const { return doc_.skeleton().findAnimation(animation_); }
    Pose currentPose() const;
    struct KeyRef {
        std::string target;  // Bone or slot name, depending on the channel.
        Channel channel = Channel::Rotation;
        double time = 0;
        bool operator==(const KeyRef&) const = default;
    };
    struct CopiedKey {
        KeyRef from;  // Time counts from the first copied key.
        double value = 0;
        Curve curve;
    };
    Json keyCommand(const char* op) const { return keyCommand(op, *key_); }
    Json keyCommand(const char* op, const KeyRef& key) const;
    const Key* findKey(const KeyRef& key) const;
    void clearKeys() { key_.reset(), keys_.clear(); }
    void moveKeys(double by);  // From where they were when the drag began.
    int targetIndex(const std::string& name, Channel channel) const;
    void watchFile();
    void addImage(const std::filesystem::path& path);
    void slotsPanel();
    void chatPanel();
    std::string chatContext() const;
    void slotInspector();
    void ikInspector(int bone);
    void physicsInspector(int bone);
    void meshInspector(const Slot& slot, const Attachment& attachment, const std::string& skin);
    void handleDeform(const Pose& pose, const std::vector<Affine>& world, bool viewHovered);
    void weightInspector(const Slot& slot, const Attachment& attachment, const Json& command);
    void handleWeights(const Pose& pose, const std::vector<Affine>& world, bool viewHovered);
    void handleMesh(const Pose& pose, const std::vector<Affine>& world, bool viewHovered);
    int meshPointAt(ImVec2 screen, const Pose& pose, const std::vector<Affine>& world) const;
    void traceMeshOf(const Slot& slot, const Attachment& attachment, const Json& command);
    void drawWeights(ImDrawList* list, const Pose& pose, const std::vector<Affine>& world) const;
    const Attachment* shownAttachment(const Pose& pose, int slot) const;
    // A ghost is a pale, tinted pose without any of the editing marks.
    void drawSlots(ImDrawList* list, const Pose& pose, const std::vector<Affine>& world, const Color& ghost = {1, 1, 1, 1});
    int slotAt(ImVec2 screen, const Pose& pose, const std::vector<Affine>& world) const;
    void advanceTime();
    void timelinePanel();
    void timelineToolbar();
    void dopesheet(const Animation& animation);
    void graph(const Animation& animation);
    double drawRuler(ImDrawList* list, ImVec2 origin, float labelWidth, float bottom, const Animation& animation);
    void keyEditor(const Animation& animation);
    void treePanel();
    void treeNode(int index);
    void inspectorPanel();
    void viewportPanel();
    void drawSkeleton(ImDrawList* list, const std::vector<Bone>& bones, const std::vector<Affine>& world, int hovered) const;
    void fitView(const Pose& pose, const std::vector<Affine>& world);
    void handleTool(const std::vector<Bone>& bones, const std::vector<Affine>& world, int hovered, bool viewHovered);
    void modals();
    void updateTitle();

    Vec2 screenToWorld(ImVec2 screen) const;
    int boneAt(ImVec2 screen, const std::vector<Bone>& bones, const std::vector<Affine>& world) const;

    SDL_Window* window_;
    Document doc_;
    std::string selected_;
    std::string selectedSlot_;  // When set, Properties shows this slot instead of the bone.
    std::string skin_ = kDefaultSkin;
    ImageCache images_;
    Agent agent_;
    std::string chatText_;
    int chatModel_ = 0;
    size_t chatShown_ = 0;               // Messages already scrolled to.
    std::optional<size_t> chatUndo_;     // Undo depth when the last message was sent.
    double watched_ = 0;
    Tool tool_ = Tool::Select;
    bool quit_ = false;

    // Viewport camera: world point at the panel's center, and pixels per unit.
    Vec2 center_{0, 150};
    double zoom_ = 2;
    ImVec2 viewPos_{}, viewSize_{};
    int fitFrames_ = 0;  // Fit the skeleton while the layout settles after opening a file.

    bool dragging_ = false;
    Vec2 dragWorld_{};       // World position where the drag started.
    Vec2 dragGrab_{};        // Move tool: bone origin minus mouse, in world space.
    double dragAngle_ = 0;   // Rotate tool: last mouse angle, in parent space.
    double dragRotation_ = 0;

    // Animation mode. An empty name means setup mode.
    std::string animation_;
    double time_ = 0;
    bool playing_ = false, loop_ = true, ghosts_ = false;
    Physics physics_;  // Runs while playing; a paused pose is the plain animation.
    float rulerX_ = 0, rulerY_ = 0, rulerWidth_ = 1;
    double rulerDuration_ = 1;
    int meshColumns_ = 3, meshRows_ = 3;
    float meshSpacing_ = 0;  // 0 until chosen: then it follows the size of the image.
    int meshPoint_ = -1;     // Mesh tool: the point last clicked.
    float deformRadius_ = 30;
    // Deform tool: how strongly each mesh point follows the mouse, and where it started.
    std::vector<double> deformPull_;
    std::vector<Vec2> deformStart_;
    // Weights tool: the bone being painted, and the stroke so far.
    std::string paintBone_;
    Brush brush_ = Brush::Add;
    float strength_ = 0.5f;
    std::vector<std::vector<Influence>> weightStart_;
    std::vector<double> weightPull_;
    std::optional<KeyRef> key_;     // The key last clicked: shown in the key editor.
    std::vector<KeyRef> keys_;      // All selected keys, key_ among them.
    std::vector<KeyRef> keyStart_;  // Where the selected keys were when a drag began.
    double keyGrab_ = 0;
    std::vector<CopiedKey> copied_;
    // Graph: the shown value range, which stays put while something is dragged.
    bool graph_ = false;
    double graphLow_ = 0, graphHigh_ = 1;
    float graphTop_ = 0, graphBottom_ = 1;
    std::vector<double> keyValues_;  // Of the selected keys when a drag began.
    int graphHandle_ = 0;            // 1 or 2 while a curve handle is dragged.
    std::string eventName_ = "event";
    std::optional<ImVec2> box_;     // Corner where a selection box was started.
    bool keyDragging_ = false;
    std::string animationName_;

    std::string renameFor_, renameText_;
    std::string error_;
    std::function<void()> afterDiscard_;
    bool openDiscard_ = false;
    std::shared_ptr<DialogResult> dialog_ = std::make_shared<DialogResult>();
    std::string title_;
};

}  // namespace kukla
