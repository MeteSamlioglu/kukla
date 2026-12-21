#include "document.h"

#include <cmath>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace kukla {
namespace {

constexpr int kVersion = 1;

struct Field {
    const char* name;
    double Bone::*member;
    double fallback;
};
constexpr Field kFields[] = {
    {"length", &Bone::length, 0},   {"x", &Bone::x, 0},
    {"y", &Bone::y, 0},             {"rotation", &Bone::rotation, 0},
    {"scaleX", &Bone::scaleX, 1},   {"scaleY", &Bone::scaleY, 1},
    {"shearX", &Bone::shearX, 0},   {"shearY", &Bone::shearY, 0},
};

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

std::string stringAt(const Json& json, const char* key) {
    const auto it = json.find(key);
    if (it == json.end() || !it->is_string()) fail(std::string("'") + key + "' must be a string");
    return it->get<std::string>();
}

const Json& objectOrFail(const Json& json, const char* what) {
    if (!json.is_object()) fail(std::string(what) + " must be an object");
    return json;
}

// Reads the numeric fields; any key that is neither a field nor in `known` is an error.
void readFields(const Json& json, Bone& bone, std::initializer_list<const char*> known) {
    for (const auto& [key, value] : json.items()) {
        const Field* field = nullptr;
        for (const Field& f : kFields)
            if (key == f.name) field = &f;
        if (field) {
            if (!value.is_number()) fail("'" + key + "' must be a number");
            const double number = value.get<double>();
            if (!std::isfinite(number)) fail("'" + key + "' must be finite");
            bone.*(field->member) = number;
            continue;
        }
        bool ok = false;
        for (const char* k : known) ok = ok || key == k;
        if (!ok) fail("unknown field '" + key + "'");
    }
    if (bone.length < 0) fail("'length' must not be negative");
}

int boneOrFail(const Skeleton& s, const std::string& name) {
    const int index = s.find(name);
    if (index < 0) fail("no bone named '" + name + "'");
    return index;
}

void checkNewName(const Skeleton& s, const std::string& name) {
    if (name.empty()) fail("bone name must not be empty");
    if (s.find(name) >= 0) fail("a bone named '" + name + "' already exists");
}

void addBone(Skeleton& s, const Json& json, std::initializer_list<const char*> known) {
    Bone bone;
    bone.name = stringAt(json, "name");
    checkNewName(s, bone.name);
    if (json.contains("parent")) bone.parent = boneOrFail(s, stringAt(json, "parent"));
    readFields(json, bone, known);
    s.bones.push_back(std::move(bone));
}

void deleteBone(Skeleton& s, int index) {
    std::vector<int> remap(s.bones.size(), -1);
    std::vector<Bone> kept;
    for (int i = 0; i < static_cast<int>(s.bones.size()); ++i) {
        const int parent = s.bones[i].parent;
        if (i == index || (parent >= 0 && remap[parent] < 0)) continue;
        remap[i] = static_cast<int>(kept.size());
        kept.push_back(s.bones[i]);
        if (parent >= 0) kept.back().parent = remap[parent];
    }
    s.bones = std::move(kept);
}

void apply(Skeleton& s, const Json& command) {
    objectOrFail(command, "command");
    const std::string op = stringAt(command, "op");
    if (op == "create_bone") {
        addBone(s, command, {"op", "name", "parent"});
    } else if (op == "set_bone") {
        readFields(command, s.bones[boneOrFail(s, stringAt(command, "name"))], {"op", "name"});
    } else if (op == "rename_bone") {
        const int index = boneOrFail(s, stringAt(command, "name"));
        const std::string to = stringAt(command, "to");
        if (to == s.bones[index].name) return;
        checkNewName(s, to);
        s.bones[index].name = to;
    } else if (op == "delete_bone") {
        deleteBone(s, boneOrFail(s, stringAt(command, "name")));
    } else {
        fail("unknown op '" + op + "'");
    }
}

}  // namespace

Json toJson(const Skeleton& skeleton) {
    Json bones = Json::array();
    for (const Bone& bone : skeleton.bones) {
        Json b;
        b["name"] = bone.name;
        if (bone.parent >= 0) b["parent"] = skeleton.bones[bone.parent].name;
        for (const Field& f : kFields)
            if (bone.*(f.member) != f.fallback) b[f.name] = bone.*(f.member);
        bones.push_back(std::move(b));
    }
    return {{"format", "kukla"}, {"version", kVersion}, {"bones", std::move(bones)}};
}

Skeleton fromJson(const Json& json) {
    objectOrFail(json, "file");
    if (stringAt(json, "format") != "kukla") fail("not a kukla file");
    if (!json.contains("version") || json["version"] != kVersion) fail("unsupported file version");
    if (!json.contains("bones") || !json["bones"].is_array()) fail("'bones' must be an array");
    // Refuse what this version cannot represent: saving would silently drop it.
    for (const auto& [key, value] : json.items())
        if (key != "format" && key != "version" && key != "bones") fail("unknown field '" + key + "'");
    Skeleton s;
    for (const Json& b : json["bones"]) addBone(s, objectOrFail(b, "bone"), {"name", "parent"});
    return s;
}

void Document::commit(Skeleton next, const std::string& mergeKey) {
    if (toJson(next) == toJson(skeleton_)) return;
    if (mergeKey.empty() || mergeKey != mergeKey_) undo_.push_back(std::move(skeleton_));
    skeleton_ = std::move(next);
    redo_.clear();
    mergeKey_ = mergeKey;
}

void Document::execute(const Json& command, const std::string& mergeKey) {
    Skeleton next = skeleton_;
    apply(next, command);
    commit(std::move(next), mergeKey);
}

void Document::executeAll(const Json& commands) {
    if (!commands.is_array()) fail("commands must be an array");
    Skeleton next = skeleton_;
    for (size_t i = 0; i < commands.size(); ++i) {
        try {
            apply(next, commands[i]);
        } catch (const std::exception& e) {
            fail("command " + std::to_string(i) + ": " + e.what());
        }
    }
    commit(std::move(next), {});
}

void Document::undo() {
    if (undo_.empty()) return;
    redo_.push_back(std::exchange(skeleton_, std::move(undo_.back())));
    undo_.pop_back();
    endMerge();
}

void Document::redo() {
    if (redo_.empty()) return;
    undo_.push_back(std::exchange(skeleton_, std::move(redo_.back())));
    redo_.pop_back();
    endMerge();
}

void Document::load(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) fail("cannot open " + path.string());
    Skeleton loaded = fromJson(Json::parse(in));
    *this = Document{};
    skeleton_ = std::move(loaded);
    saved_ = toJson(skeleton_);
    path_ = path;
}

void Document::save(const std::filesystem::path& path) {
    const Json json = toJson(skeleton_);
    const std::string text = json.dump(2) + "\n";
    // Write next to the target and rename, so a failed write never truncates the file.
    std::filesystem::path temp = path;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary);
        out << text;
        out.close();
        if (!out) fail("cannot write " + temp.string());
    }
    std::filesystem::rename(temp, path);
    saved_ = json;
    path_ = path;
}

}  // namespace kukla
