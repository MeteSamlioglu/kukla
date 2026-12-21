#pragma once

#include <imgui.h>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "document.h"

struct SDL_Window;

namespace kukla {

class Editor {
public:
    enum class Tool { Select, Move, Rotate, Create };

    explicit Editor(SDL_Window* window);

    void open(const std::filesystem::path& path);
    void draw();         // Call once per frame, inside an ImGui frame.
    void requestQuit();  // Asks about unsaved changes first.
    bool shouldQuit() const { return quit_; }

    const Document& document() const { return doc_; }
    const std::string& selection() const { return selected_; }
    void select(const std::string& bone) { selected_ = bone; }
    void setTool(Tool tool) { tool_ = tool; }
    ImVec2 worldToScreen(Vec2 world) const;

private:
    enum class Dialog { Open, Save };
    // Shared with SDL's file dialog callback, which may outlive the editor.
    struct DialogResult {
        std::mutex mutex;
        std::optional<std::pair<Dialog, std::string>> path;
        std::string error;
    };

    void execute(const Json& command, const std::string& mergeKey = {});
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
    void treePanel();
    void treeNode(int index);
    void inspectorPanel();
    void viewportPanel();
    void drawSkeleton(ImDrawList* list, const std::vector<Affine>& world, int hovered) const;
    void handleTool(const std::vector<Affine>& world, int hovered, bool viewHovered);
    void modals();
    void updateTitle();

    Vec2 screenToWorld(ImVec2 screen) const;
    int boneAt(ImVec2 screen, const std::vector<Affine>& world) const;

    SDL_Window* window_;
    Document doc_;
    std::string selected_;
    Tool tool_ = Tool::Select;
    bool quit_ = false;

    // Viewport camera: world point at the panel's center, and pixels per unit.
    Vec2 center_{0, 150};
    double zoom_ = 2;
    ImVec2 viewPos_{}, viewSize_{};

    bool dragging_ = false;
    Vec2 dragWorld_{};       // World position where the drag started.
    Vec2 dragGrab_{};        // Move tool: bone origin minus mouse, in world space.
    double dragAngle_ = 0;   // Rotate tool: last mouse angle, in parent space.
    double dragRotation_ = 0;

    std::string renameFor_, renameText_;
    std::string error_;
    std::function<void()> afterDiscard_;
    bool openDiscard_ = false;
    std::shared_ptr<DialogResult> dialog_ = std::make_shared<DialogResult>();
    std::string title_;
};

}  // namespace kukla
