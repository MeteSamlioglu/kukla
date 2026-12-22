#pragma once

#include <filesystem>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "skeleton.h"

namespace kukla {

using Json = nlohmann::ordered_json;

// Key times are stored in steps of 0.1 ms, so equal times compare equal.
double snapTime(double time);

// All parsing and command errors are reported as std::runtime_error.
Json toJson(const Skeleton& skeleton);
Skeleton fromJson(const Json& json);

// An open skeleton file. Every edit, from the UI or from an agent, is a JSON
// command passed to execute(), so both get the same validation and undo.
//
//   {"op":"create_bone","name":"arm","parent":"body","length":80,"rotation":30}
//   {"op":"set_bone","name":"arm","rotation":45}
//   {"op":"rename_bone","name":"arm","to":"arm_left"}
//   {"op":"mirror_bone","name":"arm_left"}       (copies it and all below to the other side, with pictures)
//   {"op":"delete_bone","name":"arm"}            (also deletes its descendants)
//
//   {"op":"create_animation","name":"idle","duration":2}
//   {"op":"rename_animation","name":"idle","to":"wait"}
//   {"op":"set_duration","name":"idle","duration":3}
//   {"op":"delete_animation","name":"idle"}
//
//   {"op":"create_ik","name":"foot","bone":"shin","target":"foot_target","chain":2,"bendUp":true,"mix":1}
//   {"op":"set_ik","name":"foot", ...same fields}  {"op":"delete_ik","name":"foot"}
//
//   {"op":"set_physics","bone":"hair","stiffness":120,"damping":9,"inertia":0.5,"gravity":0,"limit":60,"mix":1}
//                                                (adds or updates)
//   {"op":"delete_physics","bone":"hair"}
//
//   {"op":"create_slot","name":"arm","bone":"arm","attachment":"arm","blend":"normal","color":[1,1,1,1]}
//   {"op":"set_slot","name":"arm", ...same fields, "clip":"other slot"}   (cut to its shape; "" for none)
//   {"op":"rename_slot","name":"arm","to":"arm_left"}
//   {"op":"move_slot","name":"arm","to":0}       (position in the draw order, 0 is the back)
//   {"op":"delete_slot","name":"arm"}
//   {"op":"create_skin","name":"winter"} {"op":"delete_skin","name":"winter"}
//   {"op":"set_attachment","slot":"arm","skin":"default","name":"arm","image":"images/arm.png",
//    "width":40,"height":90,"x":0,"y":0,"rotation":0,"scaleX":1,"scaleY":1}   (adds or updates)
//   {"op":"delete_attachment","slot":"arm","skin":"default","name":"arm"}
//   {"op":"grid_mesh","slot":"arm","skin":"default","name":"arm","columns":2,"rows":6}
//   {"op":"set_mesh","slot":"arm","name":"arm","points":[[x,y],...],"triangles":[[0,1,2],...],
//    "weights":[{"arm":0.7,"forearm":0.3},...]}   (points in image pixels from its center, Y up)
//   {"op":"auto_weights","slot":"arm","name":"arm","bones":["arm","forearm"]}
//   {"op":"set_weights","slot":"arm","name":"arm","weights":[{"arm":0.7,"forearm":0.3},...]}
//   {"op":"add_mesh_point","slot":"arm","name":"arm","point":[x,y]}   (weights and deform keys are filled in)
//   {"op":"move_mesh_point","slot":"arm","name":"arm","index":3,"point":[x,y]}
//   {"op":"delete_mesh_point","slot":"arm","name":"arm","index":3}
//   {"op":"delete_mesh","slot":"arm","name":"arm"}
//
//   {"op":"set_attachment_key","animation":"idle","slot":"eye","time":1,"attachment":"closed"}
//   {"op":"set_deform_key","animation":"idle","slot":"arm","attachment":"arm","time":1,
//    "offsets":[[dx,dy],...],"curve":"linear"}    (one offset per mesh point)
//   {"op":"set_draw_order_key","animation":"idle","time":1,"order":["body","arm"]}
//   {"op":"set_event","animation":"idle","time":1,"name":"step","number":0,"text":""}
//   delete_attachment_key, delete_deform_key, delete_draw_order_key and delete_event undo those.
//
// Key values are relative to the setup pose (scale and color: factor, others: offset).
// Bone channels: x y rotation scaleX scaleY shearX shearY. Slot channels, given with
// "slot" in place of "bone": red green blue alpha. A curve shapes the way to the
// next key: "linear", "stepped" or Bezier handles [x1,y1,x2,y2].
//   {"op":"set_key","animation":"idle","bone":"arm","channel":"rotation",
//    "time":0.5,"value":20,"curve":[0.4,0,0.6,1]}     (adds or replaces the key)
//   {"op":"move_key","animation":"idle","bone":"arm","channel":"rotation","time":0.5,"to":0.7}
//   {"op":"delete_key","animation":"idle","bone":"arm","channel":"rotation","time":0.5}
class Document {
public:
    const Skeleton& skeleton() const { return skeleton_; }

    // Throws and leaves the document unchanged if the command is invalid.
    // Consecutive commands with the same non-empty mergeKey share one undo step.
    void execute(const Json& command, const std::string& mergeKey = {});
    // All or nothing, as one undo step.
    void executeAll(const Json& commands, const std::string& mergeKey = {});
    void endMerge() { mergeKey_.clear(); }

    size_t undoCount() const { return undo_.size(); }
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    void undo();
    void redo();

    void load(const std::filesystem::path& path);
    void save(const std::filesystem::path& path);
    // True once after another program changed the open file.
    bool changedOnDisk();
    // Takes over the file's content as one undoable step.
    void reload();
    const std::filesystem::path& path() const { return path_; }
    bool dirty() const { return toJson(skeleton_) != saved_; }

private:
    void commit(Skeleton next, const std::string& mergeKey);

    Skeleton skeleton_;
    std::vector<Skeleton> undo_, redo_;
    std::string mergeKey_;
    std::filesystem::path path_;
    std::filesystem::file_time_type modified_{};
    Json saved_ = toJson({});
};

}  // namespace kukla
