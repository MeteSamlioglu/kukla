#pragma once

#include <filesystem>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "skeleton.h"

namespace kukla {

using Json = nlohmann::ordered_json;

// All parsing and command errors are reported as std::runtime_error.
Json toJson(const Skeleton& skeleton);
Skeleton fromJson(const Json& json);

// An open skeleton file. Every edit, from the UI or from an agent, is a JSON
// command passed to execute(), so both get the same validation and undo.
//
//   {"op":"create_bone","name":"arm","parent":"body","length":80,"rotation":30}
//   {"op":"set_bone","name":"arm","rotation":45}
//   {"op":"rename_bone","name":"arm","to":"arm_left"}
//   {"op":"delete_bone","name":"arm"}            (also deletes its descendants)
class Document {
public:
    const Skeleton& skeleton() const { return skeleton_; }

    // Throws and leaves the document unchanged if the command is invalid.
    // Consecutive commands with the same non-empty mergeKey share one undo step.
    void execute(const Json& command, const std::string& mergeKey = {});
    // All or nothing, as one undo step.
    void executeAll(const Json& commands);
    void endMerge() { mergeKey_.clear(); }

    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    void undo();
    void redo();

    void load(const std::filesystem::path& path);
    void save(const std::filesystem::path& path);
    const std::filesystem::path& path() const { return path_; }
    bool dirty() const { return toJson(skeleton_) != saved_; }

private:
    void commit(Skeleton next, const std::string& mergeKey);

    Skeleton skeleton_;
    std::vector<Skeleton> undo_, redo_;
    std::string mergeKey_;
    std::filesystem::path path_;
    Json saved_ = toJson({});
};

}  // namespace kukla
