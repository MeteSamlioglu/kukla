#include "document.h"

#include <algorithm>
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

double numberAt(const Json& json, const char* key) {
    const auto it = json.find(key);
    if (it == json.end() || !it->is_number() || !std::isfinite(it->get<double>()))
        fail(std::string("'") + key + "' must be a finite number");
    return it->get<double>();
}

void checkKeys(const Json& json, std::initializer_list<const char*> known) {
    for (const auto& [key, value] : json.items())
        if (std::none_of(known.begin(), known.end(), [&](const char* k) { return key == k; }))
            fail("unknown field '" + key + "'");
}

double timeAt(const Json& json, const char* key) {
    const double time = snapTime(numberAt(json, key));
    if (time < 0) fail(std::string("'") + key + "' must not be negative");
    return time;
}

double durationAt(const Json& json) {
    const double duration = timeAt(json, "duration");
    if (duration <= 0) fail("'duration' must be positive");
    return duration;
}

Curve curveFrom(const Json& json) {
    Curve c;
    if (json == "linear") return c;
    if (json == "stepped") {
        c.type = Curve::Type::Stepped;
        return c;
    }
    if (!json.is_array() || json.size() != 4 ||
        !std::all_of(json.begin(), json.end(), [](const Json& v) {
            return v.is_number() && std::isfinite(v.get<double>());
        }))
        fail("'curve' must be \"linear\", \"stepped\" or [x1,y1,x2,y2]");
    c = {Curve::Type::Bezier, json[0], json[1], json[2], json[3]};
    if (c.x1 < 0 || c.x1 > 1 || c.x2 < 0 || c.x2 > 1) fail("curve x values must be in [0, 1]");
    return c;
}

Channel channelAt(const Json& json) {
    const std::string name = stringAt(json, "channel");
    for (Channel c : kChannels)
        if (name == channelName(c)) return c;
    fail("unknown channel '" + name + "'");
}

Animation& animationOrFail(Skeleton& s, const std::string& name) {
    for (Animation& a : s.animations)
        if (a.name == name) return a;
    fail("no animation named '" + name + "'");
}

void checkNewAnimationName(const Skeleton& s, const std::string& name) {
    if (name.empty()) fail("animation name must not be empty");
    if (s.findAnimation(name)) fail("an animation named '" + name + "' already exists");
}

void insertKey(Track& track, const Key& key) {
    const auto it = std::lower_bound(track.keys.begin(), track.keys.end(), key.time,
                                     [](const Key& k, double t) { return k.time < t; });
    if (it != track.keys.end() && it->time == key.time) *it = key;
    else track.keys.insert(it, key);
}

// Commands on keys: set_key, move_key, delete_key.
void applyKeyCommand(Skeleton& s, const Json& command, const std::string& op) {
    Animation& animation = animationOrFail(s, stringAt(command, "animation"));
    const int bone = boneOrFail(s, stringAt(command, "bone"));
    const Channel channel = channelAt(command);
    const double time = timeAt(command, "time");
    const auto track = std::find_if(animation.tracks.begin(), animation.tracks.end(), [&](const Track& t) {
        return t.bone == bone && t.channel == channel;
    });
    const auto findKey = [&]() -> Key* {
        if (track == animation.tracks.end()) return nullptr;
        for (Key& k : track->keys)
            if (k.time == time) return &k;
        return nullptr;
    };
    Key* existing = findKey();

    if (op == "set_key") {
        checkKeys(command, {"op", "animation", "bone", "channel", "time", "value", "curve"});
        Key key = existing ? *existing : Key{};
        key.time = time;
        key.value = numberAt(command, "value");
        if (command.contains("curve")) key.curve = curveFrom(command["curve"]);
        if (track == animation.tracks.end()) animation.tracks.push_back({bone, channel, {key}});
        else insertKey(*track, key);
        animation.duration = std::max(animation.duration, time);
        return;
    }
    if (!existing) fail("no key at that time");
    if (op == "move_key") {
        checkKeys(command, {"op", "animation", "bone", "channel", "time", "to"});
        const double to = timeAt(command, "to");
        if (to == time) return;
        for (const Key& k : track->keys)
            if (k.time == to) fail("there is already a key at the new time");
        Key key = *existing;
        key.time = to;
        track->keys.erase(track->keys.begin() + (existing - track->keys.data()));
        insertKey(*track, key);
        animation.duration = std::max(animation.duration, to);
    } else {
        checkKeys(command, {"op", "animation", "bone", "channel", "time"});
        track->keys.erase(track->keys.begin() + (existing - track->keys.data()));
        if (track->keys.empty()) animation.tracks.erase(track);
    }
}

double lastKeyTime(const Animation& animation) {
    double last = 0;
    for (const Track& t : animation.tracks) last = std::max(last, t.keys.back().time);
    return last;
}

Animation animationFrom(const Skeleton& s, const Json& json) {
    objectOrFail(json, "animation");
    checkKeys(json, {"name", "duration", "tracks"});
    Animation a;
    a.name = stringAt(json, "name");
    checkNewAnimationName(s, a.name);
    a.duration = durationAt(json);
    if (!json.contains("tracks")) return a;
    if (!json["tracks"].is_array()) fail("'tracks' must be an array");
    for (const Json& t : json["tracks"]) {
        objectOrFail(t, "track");
        checkKeys(t, {"bone", "channel", "keys"});
        Track track{boneOrFail(s, stringAt(t, "bone")), channelAt(t), {}};
        if (a.find(track.bone, track.channel)) fail("duplicate track");
        if (!t.contains("keys") || !t["keys"].is_array() || t["keys"].empty())
            fail("'keys' must be a non-empty array");
        for (const Json& k : t["keys"]) {
            objectOrFail(k, "key");
            checkKeys(k, {"time", "value", "curve"});
            Key key{timeAt(k, "time"), numberAt(k, "value"), {}};
            if (k.contains("curve")) key.curve = curveFrom(k["curve"]);
            if (!track.keys.empty() && key.time <= track.keys.back().time)
                fail("keys must be in increasing time order");
            if (key.time > a.duration) fail("key after the end of animation '" + a.name + "'");
            track.keys.push_back(key);
        }
        a.tracks.push_back(std::move(track));
    }
    return a;
}

Json toJson(const Skeleton& s, const Animation& a) {
    Json tracks = Json::array();
    for (const Track& t : a.tracks) {
        Json keys = Json::array();
        for (const Key& k : t.keys) {
            Json key{{"time", k.time}, {"value", k.value}};
            const Curve& c = k.curve;
            if (c.type == Curve::Type::Stepped) key["curve"] = "stepped";
            if (c.type == Curve::Type::Bezier) key["curve"] = {c.x1, c.y1, c.x2, c.y2};
            keys.push_back(std::move(key));
        }
        tracks.push_back({{"bone", s.bones[t.bone].name},
                          {"channel", channelName(t.channel)},
                          {"keys", std::move(keys)}});
    }
    return {{"name", a.name}, {"duration", a.duration}, {"tracks", std::move(tracks)}};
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
    for (Animation& a : s.animations) {
        std::erase_if(a.tracks, [&](const Track& t) { return remap[t.bone] < 0; });
        for (Track& t : a.tracks) t.bone = remap[t.bone];
    }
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
        checkKeys(command, {"op", "name", "to"});
        const std::string to = stringAt(command, "to");
        if (to == s.bones[index].name) return;
        checkNewName(s, to);
        s.bones[index].name = to;
    } else if (op == "delete_bone") {
        checkKeys(command, {"op", "name"});
        deleteBone(s, boneOrFail(s, stringAt(command, "name")));
    } else if (op == "create_animation") {
        checkKeys(command, {"op", "name", "duration"});
        Animation a;
        a.name = stringAt(command, "name");
        checkNewAnimationName(s, a.name);
        if (command.contains("duration")) a.duration = durationAt(command);
        s.animations.push_back(std::move(a));
    } else if (op == "rename_animation") {
        checkKeys(command, {"op", "name", "to"});
        Animation& a = animationOrFail(s, stringAt(command, "name"));
        const std::string to = stringAt(command, "to");
        if (to == a.name) return;
        checkNewAnimationName(s, to);
        a.name = to;
    } else if (op == "set_duration") {
        checkKeys(command, {"op", "name", "duration"});
        Animation& a = animationOrFail(s, stringAt(command, "name"));
        const double duration = durationAt(command);
        if (duration < lastKeyTime(a)) fail("there are keys after the new duration");
        a.duration = duration;
    } else if (op == "delete_animation") {
        checkKeys(command, {"op", "name"});
        const std::string name = animationOrFail(s, stringAt(command, "name")).name;
        std::erase_if(s.animations, [&](const Animation& a) { return a.name == name; });
    } else if (op == "set_key" || op == "move_key" || op == "delete_key") {
        applyKeyCommand(s, command, op);
    } else {
        fail("unknown op '" + op + "'");
    }
}

}  // namespace

double snapTime(double time) { return std::round(time * 10000) / 10000; }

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
    Json json{{"format", "kukla"}, {"version", kVersion}, {"bones", std::move(bones)}};
    if (!skeleton.animations.empty()) {
        Json& animations = json["animations"] = Json::array();
        for (const Animation& a : skeleton.animations) animations.push_back(toJson(skeleton, a));
    }
    return json;
}

Skeleton fromJson(const Json& json) {
    objectOrFail(json, "file");
    if (stringAt(json, "format") != "kukla") fail("not a kukla file");
    if (!json.contains("version") || json["version"] != kVersion) fail("unsupported file version");
    if (!json.contains("bones") || !json["bones"].is_array()) fail("'bones' must be an array");
    // Refuse what this version cannot represent: saving would silently drop it.
    checkKeys(json, {"format", "version", "bones", "animations"});
    Skeleton s;
    for (const Json& b : json["bones"]) addBone(s, objectOrFail(b, "bone"), {"name", "parent"});
    if (json.contains("animations")) {
        if (!json["animations"].is_array()) fail("'animations' must be an array");
        for (const Json& a : json["animations"]) s.animations.push_back(animationFrom(s, a));
    }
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

void Document::executeAll(const Json& commands, const std::string& mergeKey) {
    if (!commands.is_array()) fail("commands must be an array");
    Skeleton next = skeleton_;
    for (size_t i = 0; i < commands.size(); ++i) {
        try {
            apply(next, commands[i]);
        } catch (const std::exception& e) {
            fail("command " + std::to_string(i) + ": " + e.what());
        }
    }
    commit(std::move(next), mergeKey);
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
