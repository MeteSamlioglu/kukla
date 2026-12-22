#include "document.h"

#include "mesh.h"
#include "mirror.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <fstream>
#include <functional>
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

int slotOrFail(const Skeleton& s, const std::string& name) {
    const int index = s.findSlot(name);
    if (index < 0) fail("no slot named '" + name + "'");
    return index;
}

Skin& skinOrFail(Skeleton& s, const std::string& name) {
    for (Skin& skin : s.skins)
        if (skin.name == name) return skin;
    fail("no skin named '" + name + "'");
}

// The bone or slot that a track of this channel animates.
int targetAt(const Skeleton& s, const Json& json, Channel channel) {
    if (isSlotChannel(channel)) {
        if (json.contains("bone")) fail(std::string("'") + channelName(channel) + "' is a slot channel");
        return slotOrFail(s, stringAt(json, "slot"));
    }
    if (json.contains("slot")) fail(std::string("'") + channelName(channel) + "' is a bone channel");
    return boneOrFail(s, stringAt(json, "bone"));
}

std::string targetName(const Skeleton& s, const Track& t) {
    return isSlotChannel(t.channel) ? s.slots[t.target].name : s.bones[t.target].name;
}

void readSlot(const Skeleton& s, const Json& json, Slot& slot) {
    if (json.contains("bone")) slot.bone = boneOrFail(s, stringAt(json, "bone"));
    if (json.contains("attachment")) slot.attachment = stringAt(json, "attachment");
    if (json.contains("blend")) {
        const std::string name = stringAt(json, "blend");
        bool ok = false;
        for (Blend b : {Blend::Normal, Blend::Additive, Blend::Multiply, Blend::Screen}) {
            if (name != blendName(b)) continue;
            slot.blend = b;
            ok = true;
        }
        if (!ok) fail("unknown blend '" + name + "'");
    }
    if (json.contains("color")) {
        const Json& c = json["color"];
        if (!c.is_array() || c.size() != 4) fail("'color' must be [r,g,b,a]");
        for (size_t i = 0; i < 4; ++i) {
            if (!c[i].is_number() || !(c[i].get<double>() >= 0 && c[i].get<double>() <= 1))
                fail("color values must be in [0, 1]");
            slot.color[i] = c[i];
        }
    }
}

// Apart from the other fields, because a file may name a slot that comes later.
void readClip(Skeleton& s, const Json& json, int slot) {
    if (!json.contains("clip")) return;
    const std::string name = stringAt(json, "clip");
    const int clip = name.empty() ? -1 : s.findSlot(name);
    if (!name.empty() && clip < 0) fail("no slot named '" + name + "'");
    if (clip == slot) fail("a slot cannot be cut to its own shape");
    s.slots[slot].clip = clip;
}

void addSlot(Skeleton& s, const Json& json) {
    Slot slot;
    slot.name = stringAt(json, "name");
    if (slot.name.empty()) fail("slot name must not be empty");
    if (s.findSlot(slot.name) >= 0) fail("a slot named '" + slot.name + "' already exists");
    stringAt(json, "bone");  // Required here, optional in set_slot.
    readSlot(s, json, slot);
    s.slots.push_back(std::move(slot));
    // A new slot is drawn on top in existing draw order keys as well.
    for (Animation& a : s.animations)
        for (DrawOrderKey& k : a.drawOrders) k.order.push_back(static_cast<int>(s.slots.size()) - 1);
}

int findIk(const Skeleton& s, const std::string& name) {
    for (size_t i = 0; i < s.iks.size(); ++i)
        if (s.iks[i].name == name) return static_cast<int>(i);
    return -1;
}

void readIk(const Skeleton& s, const Json& json, IkConstraint& ik) {
    if (json.contains("bone")) ik.bone = boneOrFail(s, stringAt(json, "bone"));
    if (json.contains("target")) ik.target = boneOrFail(s, stringAt(json, "target"));
    if (json.contains("chain")) {
        const double chain = numberAt(json, "chain");
        if (chain != 1 && chain != 2) fail("'chain' must be 1 or 2");
        ik.chain = static_cast<int>(chain);
    }
    if (json.contains("bendUp")) {
        if (!json["bendUp"].is_boolean()) fail("'bendUp' must be true or false");
        ik.bendUp = json["bendUp"];
    }
    if (json.contains("mix")) {
        ik.mix = numberAt(json, "mix");
        if (ik.mix < 0 || ik.mix > 1) fail("'mix' must be in [0, 1]");
    }
    if (ik.chain == 2 && s.bones[ik.bone].parent < 0) fail("a chain of 2 needs a bone with a parent");
    const int top = ik.chain == 2 ? s.bones[ik.bone].parent : ik.bone;
    for (int b = ik.target; b >= 0; b = s.bones[b].parent)
        if (b == top) fail("the target must not move with the bones it controls");
}

void addIk(Skeleton& s, const Json& json) {
    IkConstraint ik;
    ik.name = stringAt(json, "name");
    if (ik.name.empty()) fail("IK name must not be empty");
    if (findIk(s, ik.name) >= 0) fail("an IK named '" + ik.name + "' already exists");
    stringAt(json, "bone");
    stringAt(json, "target");
    readIk(s, json, ik);
    s.iks.push_back(std::move(ik));
}

struct PhysicsField {
    const char* name;
    double PhysicsConstraint::*member;
    double low, high;
};
constexpr PhysicsField kPhysicsFields[] = {
    {"stiffness", &PhysicsConstraint::stiffness, 0, 5000}, {"damping", &PhysicsConstraint::damping, 0, 100},
    {"inertia", &PhysicsConstraint::inertia, 0, 1},        {"gravity", &PhysicsConstraint::gravity, -1000, 1000},
    {"limit", &PhysicsConstraint::limit, 0, 180},          {"mix", &PhysicsConstraint::mix, 0, 1}};

PhysicsConstraint* findPhysics(Skeleton& s, int bone) {
    for (PhysicsConstraint& p : s.physics)
        if (p.bone == bone) return &p;
    return nullptr;
}

void setPhysics(Skeleton& s, const Json& json) {
    PhysicsConstraint next;
    next.bone = boneOrFail(s, stringAt(json, "bone"));
    PhysicsConstraint* existing = findPhysics(s, next.bone);
    if (existing) next = *existing;
    for (const PhysicsField& f : kPhysicsFields) {
        if (!json.contains(f.name)) continue;
        const double value = numberAt(json, f.name);
        if (value < f.low || value > f.high) fail(std::string("'") + f.name + "' is out of range");
        next.*(f.member) = value;
    }
    if (existing) *existing = next;
    else s.physics.push_back(next);
}

struct AttachmentField {
    const char* name;
    double Attachment::*member;
    double fallback;
};
constexpr AttachmentField kAttachmentFields[] = {
    {"x", &Attachment::x, 0},           {"y", &Attachment::y, 0},
    {"rotation", &Attachment::rotation, 0}, {"scaleX", &Attachment::scaleX, 1},
    {"scaleY", &Attachment::scaleY, 1}, {"width", &Attachment::width, 0},
    {"height", &Attachment::height, 0},
};

std::vector<Vec2> pointsFrom(const Json& json, const char* key) {
    const auto it = json.find(key);
    const auto isPoint = [](const Json& p) {
        return p.is_array() && p.size() == 2 && p[0].is_number() && p[1].is_number() &&
               std::isfinite(p[0].get<double>()) && std::isfinite(p[1].get<double>());
    };
    if (it == json.end() || !it->is_array() || !std::all_of(it->begin(), it->end(), isPoint))
        fail(std::string("'") + key + "' must be an array of [x,y]");
    std::vector<Vec2> points;
    for (const Json& p : *it) points.push_back({p[0], p[1]});
    return points;
}

Json pointsToJson(const std::vector<Vec2>& points) {
    Json json = Json::array();
    for (const Vec2 p : points) json.push_back({p.x, p.y});
    return json;
}

// Reads one {"bone": weight} entry per point; normalized here.
std::vector<std::vector<Influence>> weightsFrom(const Skeleton& s, const Json& json, size_t count) {
    std::vector<std::vector<Influence>> result;
    if (!json.contains("weights")) fail("'weights' is required");
    const Json& weights = json["weights"];
    if (!weights.is_array() || weights.size() != count) fail("'weights' must have one entry per point");
    for (const Json& w : weights) {
        objectOrFail(w, "weight entry");
        std::vector<Influence> influences;
        double sum = 0;
        for (const auto& [bone, value] : w.items()) {
            if (!value.is_number() || !(value.get<double>() >= 0) || !std::isfinite(value.get<double>()))
                fail("weights must be numbers of at least 0");
            if (value == 0) continue;
            influences.push_back({boneOrFail(s, bone), value});
            sum += value.get<double>();
        }
        // Leave weights that already add up alone, so that saving and loading changes nothing.
        if (std::abs(sum - 1) > 1e-9)
            for (Influence& i : influences) i.weight /= sum;
        result.push_back(std::move(influences));
    }
    return result;
}

// Reads points, triangles and weights ({"bone": weight} per point; normalized here).
Mesh meshFrom(const Skeleton& s, const Json& json) {
    Mesh mesh;
    mesh.points = pointsFrom(json, "points");
    if (mesh.points.size() < 3) fail("a mesh needs at least 3 points");
    if (!json.contains("triangles") || !json["triangles"].is_array() || json["triangles"].empty())
        fail("'triangles' must be a non-empty array");
    for (const Json& t : json["triangles"]) {
        if (!t.is_array() || t.size() != 3) fail("a triangle must be three point indices");
        std::array<int, 3> triangle{};
        for (size_t i = 0; i < 3; ++i) {
            if (!t[i].is_number_integer() || t[i] < 0 || t[i] >= mesh.points.size()) fail("triangle index out of range");
            triangle[i] = t[i];
        }
        mesh.triangles.push_back(triangle);
    }
    if (!json.contains("weights")) return mesh;
    mesh.weights = weightsFrom(s, json, mesh.points.size());
    return mesh;
}

Json toJson(const Skeleton& s, const Mesh& mesh) {
    Json json{{"points", pointsToJson(mesh.points)}, {"triangles", mesh.triangles}};
    if (mesh.weights.empty()) return json;
    Json& weights = json["weights"] = Json::array();
    for (const auto& influences : mesh.weights) {
        Json entry = Json::object();
        for (const Influence& i : influences) entry[s.bones[i.bone].name] = i.weight;
        weights.push_back(std::move(entry));
    }
    return json;
}

Mesh gridMesh(const Attachment& a, int columns, int rows) {
    Mesh mesh;
    for (int y = 0; y <= rows; ++y)
        for (int x = 0; x <= columns; ++x)
            mesh.points.push_back({a.width * (static_cast<double>(x) / columns - 0.5),
                                   a.height * (static_cast<double>(y) / rows - 0.5)});
    for (int y = 0; y < rows; ++y)
        for (int x = 0; x < columns; ++x) {
            const int i = y * (columns + 1) + x, up = i + columns + 1;
            mesh.triangles.push_back({i, i + 1, up + 1});
            mesh.triangles.push_back({i, up + 1, up});
        }
    return mesh;
}

// Weights that fall off with the distance to each bone in the setup pose.
void autoWeights(const Skeleton& s, int slot, Attachment& a, const std::vector<int>& bones) {
    const std::vector<Affine> world = s.worldTransforms();
    const Affine toWorld = world[s.slots[slot].bone] * a.placement();
    a.mesh.weights.clear();
    for (const Vec2 local : a.mesh.points) {
        const Vec2 p = toWorld.apply(local);
        std::vector<Influence> all;
        for (const int bone : bones) {
            const Vec2 from{world[bone].x, world[bone].y}, to = world[bone].apply({s.bones[bone].length, 0});
            const double dx = to.x - from.x, dy = to.y - from.y, length2 = dx * dx + dy * dy;
            const double t = length2 > 0 ? std::clamp(((p.x - from.x) * dx + (p.y - from.y) * dy) / length2, 0.0, 1.0) : 0;
            const double distance = std::hypot(p.x - from.x - t * dx, p.y - from.y - t * dy);
            all.push_back({bone, 1 / std::pow(distance + 1, 4)});
        }
        std::sort(all.begin(), all.end(), [](const Influence& l, const Influence& r) { return l.weight > r.weight; });
        if (all.size() > 4) all.resize(4);
        double sum = 0;
        for (const Influence& i : all) sum += i.weight;
        std::erase_if(all, [&](const Influence& i) { return i.weight / sum < 0.01; });
        sum = 0;
        for (const Influence& i : all) sum += i.weight;
        for (Influence& i : all) i.weight /= sum;
        a.mesh.weights.push_back(std::move(all));
    }
}

// Adds, moves or deletes one mesh point. Weights and deform keys follow.
void editMeshPoint(Skeleton& s, const Json& command, const std::string& op, int slot, Attachment& a) {
    if (!a.hasMesh()) fail("'" + a.name + "' has no mesh");
    for (auto& point : a.mesh.weights)
        if (point.empty()) point.push_back({s.slots[slot].bone, 1});
    const auto deforms = [&](const auto& change) {
        for (Animation& animation : s.animations)
            for (DeformTrack& t : animation.deforms)
                if (t.slot == slot && t.attachment == a.name)
                    for (DeformKey& key : t.keys) change(key.offsets);
    };
    const auto place = [&] {
        const std::vector<Vec2> point = pointsFrom(Json{{"point", Json::array({command.contains("point") ? command["point"] : Json()})}}, "point");
        return point.front();
    };
    if (op == "add_mesh_point") {
        checkKeys(command, {"op", "slot", "skin", "name", "point", "snap"});
        std::vector<Influence> mix;
        if (insertPoint(a.mesh, place(), command.contains("snap") ? numberAt(command, "snap") : 1, mix) < 0)
            fail("the point is not inside the mesh, or there is one already");
        deforms([&](std::vector<Vec2>& offsets) {
            Vec2 sum;
            for (const Influence& i : mix) sum.x += offsets[i.bone].x * i.weight, sum.y += offsets[i.bone].y * i.weight;
            offsets.push_back(sum);
        });
        return;
    }
    const double index = numberAt(command, "index");
    if (index != std::floor(index) || index < 0 || index >= static_cast<double>(a.mesh.points.size())) fail("'index' is not a point of the mesh");
    const int i = static_cast<int>(index);
    if (op == "move_mesh_point") {
        checkKeys(command, {"op", "slot", "skin", "name", "index", "point"});
        if (!canMovePoint(a.mesh, i, place())) fail("the mesh would fold over there");
        a.mesh.points[i] = place();
    } else {
        checkKeys(command, {"op", "slot", "skin", "name", "index"});
        if (!removePoint(a.mesh, i)) fail("a mesh needs at least one triangle");
        deforms([&](std::vector<Vec2>& offsets) { offsets.erase(offsets.begin() + i); });
    }
}

// The number of points that deform keys of this attachment must have; 0 without a mesh.
size_t meshSize(const Skeleton& s, int slot, const std::string& attachment) {
    for (const Skin& skin : s.skins)
        if (const Attachment* a = skin.find(slot, attachment); a && a->hasMesh()) return a->mesh.points.size();
    return 0;
}

// Deform keys must keep fitting the mesh; refuse edits that would orphan them.
void checkDeforms(const Skeleton& s) {
    for (const Animation& a : s.animations)
        for (const DeformTrack& t : a.deforms)
            if (meshSize(s, t.slot, t.attachment) != t.keys.front().offsets.size())
                fail("animation '" + a.name + "' has deform keys for the old mesh of '" + t.attachment +
                     "'; delete them first");
}

void readAttachment(const Json& json, Attachment& a) {
    if (json.contains("image")) a.image = stringAt(json, "image");
    for (const AttachmentField& f : kAttachmentFields)
        if (json.contains(f.name)) a.*(f.member) = numberAt(json, f.name);
    if (a.image.empty()) fail("'image' is required");
    if (a.width <= 0 || a.height <= 0) fail("'width' and 'height' must be positive");
}

// Applies a new slot numbering; -1 drops the slot and everything that refers to it.
void remapSlots(Skeleton& s, const std::vector<int>& remap) {
    for (Slot& slot : s.slots)
        if (slot.clip >= 0) slot.clip = remap[slot.clip];
    std::vector<Slot> slots(s.slots.size());
    size_t count = 0;
    for (size_t i = 0; i < remap.size(); ++i) {
        if (remap[i] < 0) continue;
        slots[remap[i]] = s.slots[i];
        ++count;
    }
    slots.resize(count);
    s.slots = std::move(slots);
    for (Skin& skin : s.skins) {
        std::erase_if(skin.entries, [&](const Skin::Entry& e) { return remap[e.slot] < 0; });
        for (Skin::Entry& e : skin.entries) e.slot = remap[e.slot];
    }
    for (Animation& a : s.animations) {
        std::erase_if(a.tracks, [&](const Track& t) { return isSlotChannel(t.channel) && remap[t.target] < 0; });
        for (Track& t : a.tracks)
            if (isSlotChannel(t.channel)) t.target = remap[t.target];
        std::erase_if(a.deforms, [&](const DeformTrack& t) { return remap[t.slot] < 0; });
        for (DeformTrack& t : a.deforms) t.slot = remap[t.slot];
        std::erase_if(a.attachments, [&](const AttachmentKey& k) { return remap[k.slot] < 0; });
        for (AttachmentKey& k : a.attachments) k.slot = remap[k.slot];
        for (DrawOrderKey& k : a.drawOrders) {
            std::erase_if(k.order, [&](int slot) { return remap[slot] < 0; });
            for (int& slot : k.order) slot = remap[slot];
        }
        if (s.slots.empty()) a.drawOrders.clear();
    }
}

void deleteSlots(Skeleton& s, const std::function<bool(const Slot&)>& doomed) {
    std::vector<int> remap;
    int next = 0;
    for (const Slot& slot : s.slots) remap.push_back(doomed(slot) ? -1 : next++);
    remapSlots(s, remap);
}

std::vector<int> orderFrom(const Skeleton& s, const Json& json) {
    if (!json.is_array()) fail("'order' must be an array of slot names");
    std::vector<int> order;
    for (const Json& name : json) {
        if (!name.is_string()) fail("'order' must be an array of slot names");
        const int slot = slotOrFail(s, name.get<std::string>());
        if (std::find(order.begin(), order.end(), slot) != order.end()) fail("slot listed twice in 'order'");
        order.push_back(slot);
    }
    if (order.size() != s.slots.size()) fail("'order' must list every slot");
    return order;
}

Json orderToJson(const Skeleton& s, const std::vector<int>& order) {
    Json names = Json::array();
    for (int slot : order) names.push_back(s.slots[slot].name);
    return names;
}

EventKey eventFrom(const Json& json) {
    EventKey e{timeAt(json, "time"), stringAt(json, "name"), 0, {}};
    if (e.name.empty()) fail("event name must not be empty");
    if (json.contains("number")) e.number = numberAt(json, "number");
    if (json.contains("text")) e.text = stringAt(json, "text");
    return e;
}

// Inserts after the keys with the same or an earlier time.
template <class K>
void insertByTime(std::vector<K>& keys, K key) {
    const auto at = std::upper_bound(keys.begin(), keys.end(), key.time,
                                     [](double t, const K& k) { return t < k.time; });
    keys.insert(at, std::move(key));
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
    const Channel channel = channelAt(command);
    const int target = targetAt(s, command, channel);
    const double time = timeAt(command, "time");
    const auto track = std::find_if(animation.tracks.begin(), animation.tracks.end(), [&](const Track& t) {
        return t.target == target && t.channel == channel;
    });
    const auto findKey = [&]() -> Key* {
        if (track == animation.tracks.end()) return nullptr;
        for (Key& k : track->keys)
            if (k.time == time) return &k;
        return nullptr;
    };
    Key* existing = findKey();

    if (op == "set_key") {
        checkKeys(command, {"op", "animation", "bone", "slot", "channel", "time", "value", "curve"});
        Key key = existing ? *existing : Key{};
        key.time = time;
        key.value = numberAt(command, "value");
        if (command.contains("curve")) key.curve = curveFrom(command["curve"]);
        if (track == animation.tracks.end()) animation.tracks.push_back({target, channel, {key}});
        else insertKey(*track, key);
        animation.duration = std::max(animation.duration, time);
        return;
    }
    if (!existing) fail("no key at that time");
    if (op == "move_key") {
        checkKeys(command, {"op", "animation", "bone", "slot", "channel", "time", "to"});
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
        checkKeys(command, {"op", "animation", "bone", "slot", "channel", "time"});
        track->keys.erase(track->keys.begin() + (existing - track->keys.data()));
        if (track->keys.empty()) animation.tracks.erase(track);
    }
}

// Attachment, draw order and event keys.
void applyDiscreteKeyCommand(Skeleton& s, const Json& command, const std::string& op) {
    Animation& a = animationOrFail(s, stringAt(command, "animation"));
    const double time = timeAt(command, "time");
    size_t erased = 0;
    if (op == "set_attachment_key" || op == "delete_attachment_key") {
        const int slot = slotOrFail(s, stringAt(command, "slot"));
        erased = std::erase_if(a.attachments, [&](const AttachmentKey& k) { return k.slot == slot && k.time == time; });
        if (op == "set_attachment_key") {
            checkKeys(command, {"op", "animation", "time", "slot", "attachment"});
            insertByTime(a.attachments, {time, slot, stringAt(command, "attachment")});
        } else {
            checkKeys(command, {"op", "animation", "time", "slot"});
        }
    } else if (op == "set_deform_key" || op == "delete_deform_key") {
        const int slot = slotOrFail(s, stringAt(command, "slot"));
        const std::string name = stringAt(command, "attachment");
        const auto track = std::find_if(a.deforms.begin(), a.deforms.end(), [&](const DeformTrack& t) {
            return t.slot == slot && t.attachment == name;
        });
        DeformKey key;
        key.time = time;
        if (track != a.deforms.end())
            erased = std::erase_if(track->keys, [&](const DeformKey& k) {
                if (k.time == time) key.curve = k.curve;
                return k.time == time;
            });
        if (op == "set_deform_key") {
            checkKeys(command, {"op", "animation", "time", "slot", "attachment", "offsets", "curve"});
            key.offsets = pointsFrom(command, "offsets");
            if (key.offsets.empty() || key.offsets.size() != meshSize(s, slot, name))
                fail("'offsets' must have one entry per point of the mesh");
            if (command.contains("curve")) key.curve = curveFrom(command["curve"]);
            if (track == a.deforms.end()) a.deforms.push_back({slot, name, {key}});
            else insertByTime(track->keys, key);
        } else {
            checkKeys(command, {"op", "animation", "time", "slot", "attachment"});
            if (track != a.deforms.end() && track->keys.empty()) a.deforms.erase(track);
        }
    } else if (op == "set_draw_order_key" || op == "delete_draw_order_key") {
        erased = std::erase_if(a.drawOrders, [&](const DrawOrderKey& k) { return k.time == time; });
        if (op == "set_draw_order_key") {
            checkKeys(command, {"op", "animation", "time", "order"});
            if (!command.contains("order")) fail("'order' is required");
            insertByTime(a.drawOrders, {time, orderFrom(s, command["order"])});
        } else {
            checkKeys(command, {"op", "animation", "time"});
        }
    } else {
        const std::string name = stringAt(command, "name");
        erased = std::erase_if(a.events, [&](const EventKey& k) { return k.time == time && k.name == name; });
        if (op == "set_event") {
            checkKeys(command, {"op", "animation", "time", "name", "number", "text"});
            insertByTime(a.events, eventFrom(command));
        } else {
            checkKeys(command, {"op", "animation", "time", "name"});
        }
    }
    if (op.starts_with("delete") && erased == 0) fail("no key at that time");
    if (op.starts_with("set")) a.duration = std::max(a.duration, time);
}

double lastKeyTime(const Animation& animation) {
    double last = 0;
    for (const Track& t : animation.tracks) last = std::max(last, t.keys.back().time);
    for (const DeformTrack& t : animation.deforms) last = std::max(last, t.keys.back().time);
    if (!animation.attachments.empty()) last = std::max(last, animation.attachments.back().time);
    if (!animation.drawOrders.empty()) last = std::max(last, animation.drawOrders.back().time);
    if (!animation.events.empty()) last = std::max(last, animation.events.back().time);
    return last;
}

const Json& arrayOrEmpty(const Json& json, const char* key) {
    static const Json empty = Json::array();
    if (!json.contains(key)) return empty;
    if (!json[key].is_array()) fail(std::string("'") + key + "' must be an array");
    for (const Json& item : json[key]) objectOrFail(item, key);
    return json[key];
}

Animation animationFrom(const Skeleton& s, const Json& json) {
    objectOrFail(json, "animation");
    checkKeys(json, {"name", "duration", "tracks", "deforms", "attachments", "drawOrders", "events"});
    Animation a;
    a.name = stringAt(json, "name");
    checkNewAnimationName(s, a.name);
    a.duration = durationAt(json);
    for (const Json& t : arrayOrEmpty(json, "tracks")) {
        checkKeys(t, {"bone", "slot", "channel", "keys"});
        const Channel channel = channelAt(t);
        Track track{targetAt(s, t, channel), channel, {}};
        if (a.find(track.target, track.channel)) fail("duplicate track");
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
    for (const Json& t : arrayOrEmpty(json, "deforms")) {
        checkKeys(t, {"slot", "attachment", "keys"});
        DeformTrack track{slotOrFail(s, stringAt(t, "slot")), stringAt(t, "attachment"), {}};
        if (a.findDeform(track.slot, track.attachment)) fail("duplicate deform track");
        for (const Json& k : arrayOrEmpty(t, "keys")) {
            checkKeys(k, {"time", "offsets", "curve"});
            DeformKey key{timeAt(k, "time"), pointsFrom(k, "offsets"), {}};
            if (key.offsets.empty() || key.offsets.size() != meshSize(s, track.slot, track.attachment))
                fail("'offsets' must have one entry per point of the mesh");
            if (k.contains("curve")) key.curve = curveFrom(k["curve"]);
            if (!track.keys.empty() && key.time <= track.keys.back().time) fail("keys must be in increasing time order");
            track.keys.push_back(std::move(key));
        }
        if (track.keys.empty()) fail("'keys' must be a non-empty array");
        a.deforms.push_back(std::move(track));
    }
    for (const Json& k : arrayOrEmpty(json, "attachments")) {
        checkKeys(k, {"time", "slot", "attachment"});
        insertByTime(a.attachments, {timeAt(k, "time"), slotOrFail(s, stringAt(k, "slot")), stringAt(k, "attachment")});
    }
    for (const Json& k : arrayOrEmpty(json, "drawOrders")) {
        checkKeys(k, {"time", "order"});
        if (!k.contains("order")) fail("'order' is required");
        insertByTime(a.drawOrders, {timeAt(k, "time"), orderFrom(s, k["order"])});
    }
    for (const Json& k : arrayOrEmpty(json, "events")) {
        checkKeys(k, {"time", "name", "number", "text"});
        insertByTime(a.events, eventFrom(k));
    }
    if (lastKeyTime(a) > a.duration) fail("key after the end of animation '" + a.name + "'");
    return a;
}

void writeCurve(Json& key, const Curve& c) {
    if (c.type == Curve::Type::Stepped) key["curve"] = "stepped";
    if (c.type == Curve::Type::Bezier) key["curve"] = {c.x1, c.y1, c.x2, c.y2};
}

Json toJson(const Skeleton& s, const Animation& a) {
    Json tracks = Json::array();
    for (const Track& t : a.tracks) {
        Json keys = Json::array();
        for (const Key& k : t.keys) {
            Json key{{"time", k.time}, {"value", k.value}};
            writeCurve(key, k.curve);
            keys.push_back(std::move(key));
        }
        tracks.push_back({{isSlotChannel(t.channel) ? "slot" : "bone", targetName(s, t)},
                          {"channel", channelName(t.channel)},
                          {"keys", std::move(keys)}});
    }
    Json json{{"name", a.name}, {"duration", a.duration}, {"tracks", std::move(tracks)}};
    for (const DeformTrack& t : a.deforms) {
        Json keys = Json::array();
        for (const DeformKey& k : t.keys) {
            Json key{{"time", k.time}, {"offsets", pointsToJson(k.offsets)}};
            writeCurve(key, k.curve);
            keys.push_back(std::move(key));
        }
        json["deforms"].push_back({{"slot", s.slots[t.slot].name}, {"attachment", t.attachment}, {"keys", std::move(keys)}});
    }
    for (const AttachmentKey& k : a.attachments)
        json["attachments"].push_back({{"time", k.time}, {"slot", s.slots[k.slot].name}, {"attachment", k.attachment}});
    for (const DrawOrderKey& k : a.drawOrders)
        json["drawOrders"].push_back({{"time", k.time}, {"order", orderToJson(s, k.order)}});
    for (const EventKey& k : a.events) {
        Json event{{"time", k.time}, {"name", k.name}};
        if (k.number != 0) event["number"] = k.number;
        if (!k.text.empty()) event["text"] = k.text;
        json["events"].push_back(std::move(event));
    }
    return json;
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
        std::erase_if(a.tracks, [&](const Track& t) { return !isSlotChannel(t.channel) && remap[t.target] < 0; });
        for (Track& t : a.tracks)
            if (!isSlotChannel(t.channel)) t.target = remap[t.target];
    }
    deleteSlots(s, [&](const Slot& slot) { return remap[slot.bone] < 0; });
    for (Slot& slot : s.slots) slot.bone = remap[slot.bone];
    std::erase_if(s.iks, [&](const IkConstraint& ik) { return remap[ik.bone] < 0 || remap[ik.target] < 0; });
    std::erase_if(s.physics, [&](const PhysicsConstraint& p) { return remap[p.bone] < 0; });
    for (PhysicsConstraint& p : s.physics) p.bone = remap[p.bone];
    for (IkConstraint& ik : s.iks) {
        ik.bone = remap[ik.bone];
        ik.target = remap[ik.target];
    }
    for (Skin& skin : s.skins)
        for (Skin::Entry& e : skin.entries)
            for (auto& influences : e.attachment.mesh.weights) {
                std::erase_if(influences, [&](const Influence& i) { return remap[i.bone] < 0; });
                double sum = 0;
                for (Influence& i : influences) {
                    i.bone = remap[i.bone];
                    sum += i.weight;
                }
                for (Influence& i : influences) i.weight /= sum;
            }
}

void applyCommand(Skeleton& s, const Json& command);

// Copies a bone with everything on and below it to the other side.
void mirrorBone(Skeleton& s, const Json& command) {
    checkKeys(command, {"op", "name"});
    const int top = boneOrFail(s, stringAt(command, "name"));
    const Skeleton before = s;
    std::vector<bool> copied(before.bones.size());
    std::map<std::string, std::string> names;
    copied[top] = true;
    for (size_t i = 0; i < before.bones.size(); ++i) {
        if (before.bones[i].parent >= 0 && copied[before.bones[i].parent]) copied[i] = true;
        if (!copied[i]) continue;
        std::string name = mirrorName(before.bones[i].name);
        if (name == before.bones[i].name) name += "_mirror";
        if (before.find(name) >= 0) fail("there is already a bone named '" + name + "'");
        names[before.bones[i].name] = name;
    }
    for (size_t i = 0; i < before.bones.size(); ++i) {
        if (!copied[i]) continue;
        Bone bone = before.bones[i];
        const std::string name = names[bone.name];
        std::string parent = bone.parent >= 0 ? before.bones[bone.parent].name : "";
        if (static_cast<int>(i) == top) {
            // A hand goes to the other arm if there is one, an arm stays on the body.
            if (!parent.empty() && before.find(mirrorName(parent)) >= 0) parent = mirrorName(parent);
            bone = mirroredTop(before, top, parent.empty() ? -1 : before.find(parent));
        } else {
            bone.y = -bone.y, bone.rotation = -bone.rotation, bone.shearX = -bone.shearX, bone.shearY = -bone.shearY;
            parent = names[parent];
        }
        Json create{{"op", "create_bone"}, {"name", name}};
        if (!parent.empty()) create["parent"] = parent;
        for (const Field& f : kFields) create[f.name] = std::round(bone.*(f.member) * 10000) / 10000;
        applyCommand(s, create);
        for (const PhysicsConstraint& p : before.physics) {
            if (p.bone != static_cast<int>(i)) continue;
            Json physics{{"op", "set_physics"}, {"bone", name}};
            for (const PhysicsField& f : kPhysicsFields) physics[f.name] = p.*(f.member);
            applyCommand(s, physics);
        }
    }
    std::map<int, std::string> slotNames;
    for (size_t i = 0; i < before.slots.size(); ++i) {
        const Slot& slot = before.slots[i];
        if (!copied[slot.bone]) continue;
        std::string name = mirrorName(slot.name);
        if (name == slot.name) name += "_mirror";
        const std::string base = name;
        for (int n = 2; s.findSlot(name) >= 0; ++n) name = base + std::to_string(n);
        Json create{{"op", "create_slot"}, {"name", name}, {"bone", names[before.bones[slot.bone].name]}, {"blend", blendName(slot.blend)}, {"color", slot.color}};
        if (!slot.attachment.empty()) create["attachment"] = slot.attachment;
        applyCommand(s, create);
        slotNames[static_cast<int>(i)] = name;
        for (const Skin& skin : before.skins)
            for (const Skin::Entry& e : skin.entries) {
                if (e.slot != static_cast<int>(i)) continue;
                const Attachment& a = e.attachment;
                applyCommand(s, {{"op", "set_attachment"}, {"slot", name}, {"skin", skin.name}, {"name", a.name}, {"image", a.image}, {"width", a.width},
                          {"height", a.height}, {"x", a.x}, {"y", -a.y}, {"rotation", -a.rotation}, {"scaleX", a.scaleX}, {"scaleY", -a.scaleY}});
                if (!a.hasMesh()) continue;
                Json mesh = toJson(before, a.mesh);
                if (mesh.contains("weights"))
                    for (Json& point : mesh["weights"]) {
                        Json other = Json::object();
                        for (const auto& [bone, weight] : point.items()) other[names.contains(bone) ? names[bone] : bone] = weight;
                        point = std::move(other);
                    }
                mesh["op"] = "set_mesh";
                mesh["slot"] = name;
                mesh["skin"] = skin.name;
                mesh["name"] = a.name;
                applyCommand(s, mesh);
            }
    }
    for (const auto& [from, name] : slotNames)
        if (const int clip = before.slots[from].clip; clip >= 0)
            applyCommand(s, {{"op", "set_slot"}, {"name", name}, {"clip", slotNames.contains(clip) ? slotNames[clip] : before.slots[clip].name}});
}

void applyCommand(Skeleton& s, const Json& command) {
    objectOrFail(command, "command");
    const std::string op = stringAt(command, "op");
    if (op == "create_bone") {
        addBone(s, command, {"op", "name", "parent"});
    } else if (op == "set_bone") {
        readFields(command, s.bones[boneOrFail(s, stringAt(command, "name"))], {"op", "name"});
    } else if (op == "mirror_bone") {
        mirrorBone(s, command);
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
    } else if (op == "create_ik") {
        checkKeys(command, {"op", "name", "bone", "target", "chain", "bendUp", "mix"});
        addIk(s, command);
    } else if (op == "set_ik" || op == "delete_ik") {
        const int index = findIk(s, stringAt(command, "name"));
        if (index < 0) fail("no IK named '" + stringAt(command, "name") + "'");
        if (op == "set_ik") {
            checkKeys(command, {"op", "name", "bone", "target", "chain", "bendUp", "mix"});
            readIk(s, command, s.iks[index]);
        } else {
            checkKeys(command, {"op", "name"});
            s.iks.erase(s.iks.begin() + index);
        }
    } else if (op == "set_physics") {
        checkKeys(command, {"op", "bone", "stiffness", "damping", "inertia", "gravity", "limit", "mix"});
        setPhysics(s, command);
    } else if (op == "delete_physics") {
        checkKeys(command, {"op", "bone"});
        const int bone = boneOrFail(s, stringAt(command, "bone"));
        if (!findPhysics(s, bone)) fail("bone '" + stringAt(command, "bone") + "' has no physics");
        std::erase_if(s.physics, [&](const PhysicsConstraint& p) { return p.bone == bone; });
    } else if (op == "create_slot") {
        checkKeys(command, {"op", "name", "bone", "attachment", "blend", "color"});
        addSlot(s, command);
    } else if (op == "set_slot") {
        checkKeys(command, {"op", "name", "bone", "attachment", "blend", "color", "clip"});
        readSlot(s, command, s.slots[slotOrFail(s, stringAt(command, "name"))]);
        readClip(s, command, slotOrFail(s, stringAt(command, "name")));
    } else if (op == "rename_slot") {
        checkKeys(command, {"op", "name", "to"});
        const int slot = slotOrFail(s, stringAt(command, "name"));
        const std::string to = stringAt(command, "to");
        if (to == s.slots[slot].name) return;
        if (to.empty()) fail("slot name must not be empty");
        if (s.findSlot(to) >= 0) fail("a slot named '" + to + "' already exists");
        s.slots[slot].name = to;
    } else if (op == "move_slot") {
        checkKeys(command, {"op", "name", "to"});
        const int from = slotOrFail(s, stringAt(command, "name"));
        const double to = numberAt(command, "to");
        const int count = static_cast<int>(s.slots.size());
        if (to != std::floor(to) || to < 0 || to >= count) fail("'to' must be a position in the draw order");
        std::vector<int> order;
        for (int i = 0; i < count; ++i)
            if (i != from) order.push_back(i);
        order.insert(order.begin() + static_cast<int>(to), from);
        std::vector<int> remap(count);
        for (int i = 0; i < count; ++i) remap[order[i]] = i;
        remapSlots(s, remap);
    } else if (op == "delete_slot") {
        checkKeys(command, {"op", "name"});
        const std::string name = s.slots[slotOrFail(s, stringAt(command, "name"))].name;
        deleteSlots(s, [&](const Slot& slot) { return slot.name == name; });
    } else if (op == "create_skin") {
        checkKeys(command, {"op", "name"});
        const std::string name = stringAt(command, "name");
        if (name.empty()) fail("skin name must not be empty");
        if (s.findSkin(name)) fail("a skin named '" + name + "' already exists");
        s.skins.push_back({name, {}});
    } else if (op == "delete_skin") {
        checkKeys(command, {"op", "name"});
        const std::string name = skinOrFail(s, stringAt(command, "name")).name;
        if (name == kDefaultSkin) fail("the default skin cannot be deleted");
        std::erase_if(s.skins, [&](const Skin& skin) { return skin.name == name; });
    } else if (op == "set_attachment" || op == "delete_attachment") {
        const int slot = slotOrFail(s, stringAt(command, "slot"));
        const std::string name = stringAt(command, "name");
        if (name.empty()) fail("attachment name must not be empty");
        Skin& skin = skinOrFail(s, command.contains("skin") ? stringAt(command, "skin") : kDefaultSkin);
        const auto entry = std::find_if(skin.entries.begin(), skin.entries.end(), [&](const Skin::Entry& e) {
            return e.slot == slot && e.attachment.name == name;
        });
        if (op == "delete_attachment") {
            checkKeys(command, {"op", "slot", "skin", "name"});
            if (entry == skin.entries.end()) fail("no attachment named '" + name + "'");
            skin.entries.erase(entry);
            checkDeforms(s);
            return;
        }
        checkKeys(command, {"op", "slot", "skin", "name", "image", "x", "y", "rotation", "scaleX", "scaleY", "width", "height"});
        Attachment a = entry == skin.entries.end() ? Attachment{} : entry->attachment;
        a.name = name;
        readAttachment(command, a);
        if (entry == skin.entries.end()) skin.entries.push_back({slot, a});
        else entry->attachment = a;
    } else if (op == "set_mesh" || op == "grid_mesh" || op == "auto_weights" || op == "set_weights" || op == "delete_mesh" ||
               op == "add_mesh_point" || op == "move_mesh_point" || op == "delete_mesh_point") {
        const int slot = slotOrFail(s, stringAt(command, "slot"));
        const std::string name = stringAt(command, "name");
        Skin& skin = skinOrFail(s, command.contains("skin") ? stringAt(command, "skin") : kDefaultSkin);
        Attachment* a = nullptr;
        for (Skin::Entry& e : skin.entries)
            if (e.slot == slot && e.attachment.name == name) a = &e.attachment;
        if (!a) fail("no attachment named '" + name + "' in skin '" + skin.name + "'");
        if (op == "set_mesh") {
            checkKeys(command, {"op", "slot", "skin", "name", "points", "triangles", "weights"});
            a->mesh = meshFrom(s, command);
        } else if (op == "grid_mesh") {
            checkKeys(command, {"op", "slot", "skin", "name", "columns", "rows"});
            const double columns = numberAt(command, "columns"), rows = numberAt(command, "rows");
            for (const double n : {columns, rows})
                if (n != std::floor(n) || n < 1 || n > 50) fail("'columns' and 'rows' must be whole numbers from 1 to 50");
            a->mesh = gridMesh(*a, static_cast<int>(columns), static_cast<int>(rows));
        } else if (op == "add_mesh_point" || op == "move_mesh_point" || op == "delete_mesh_point") {
            editMeshPoint(s, command, op, slot, *a);
        } else if (op == "set_weights") {
            checkKeys(command, {"op", "slot", "skin", "name", "weights"});
            if (!a->hasMesh()) fail("'" + name + "' has no mesh");
            a->mesh.weights = weightsFrom(s, command, a->mesh.points.size());
        } else if (op == "auto_weights") {
            checkKeys(command, {"op", "slot", "skin", "name", "bones"});
            if (!a->hasMesh()) fail("'" + name + "' has no mesh");
            if (!command.contains("bones") || !command["bones"].is_array() || command["bones"].empty())
                fail("'bones' must be a non-empty array of bone names");
            std::vector<int> bones;
            for (const Json& bone : command["bones"]) {
                if (!bone.is_string()) fail("'bones' must be a non-empty array of bone names");
                const int index = boneOrFail(s, bone.get<std::string>());
                if (std::find(bones.begin(), bones.end(), index) == bones.end()) bones.push_back(index);
            }
            autoWeights(s, slot, *a, bones);
        } else {
            checkKeys(command, {"op", "slot", "skin", "name"});
            a->mesh = {};
        }
        checkDeforms(s);
    } else if (op == "set_attachment_key" || op == "delete_attachment_key" || op == "set_draw_order_key" ||
               op == "set_deform_key" || op == "delete_deform_key" || op == "delete_draw_order_key" || op == "set_event" || op == "delete_event") {
        applyDiscreteKeyCommand(s, command, op);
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
    for (const IkConstraint& ik : skeleton.iks) {
        Json j{{"name", ik.name}, {"bone", skeleton.bones[ik.bone].name}, {"target", skeleton.bones[ik.target].name},
               {"chain", ik.chain}};
        if (!ik.bendUp) j["bendUp"] = false;
        if (ik.mix != 1) j["mix"] = ik.mix;
        json["iks"].push_back(std::move(j));
    }
    for (const PhysicsConstraint& p : skeleton.physics) {
        Json j{{"bone", skeleton.bones[p.bone].name}};
        for (const PhysicsField& f : kPhysicsFields) j[f.name] = p.*(f.member);
        json["physics"].push_back(std::move(j));
    }
    for (const Slot& slot : skeleton.slots) {
        Json j{{"name", slot.name}, {"bone", skeleton.bones[slot.bone].name}};
        if (!slot.attachment.empty()) j["attachment"] = slot.attachment;
        if (slot.blend != Blend::Normal) j["blend"] = blendName(slot.blend);
        if (slot.color != Color{1, 1, 1, 1}) j["color"] = slot.color;
        if (slot.clip >= 0) j["clip"] = skeleton.slots[slot.clip].name;
        json["slots"].push_back(std::move(j));
    }
    for (const Skin& skin : skeleton.skins) {
        if (skin.name == kDefaultSkin && skin.entries.empty()) continue;
        Json attachments = Json::array();
        for (const Skin::Entry& e : skin.entries) {
            Json j{{"slot", skeleton.slots[e.slot].name}, {"name", e.attachment.name}, {"image", e.attachment.image}};
            for (const AttachmentField& f : kAttachmentFields)
                if (e.attachment.*(f.member) != f.fallback) j[f.name] = e.attachment.*(f.member);
            if (e.attachment.hasMesh()) j["mesh"] = toJson(skeleton, e.attachment.mesh);
            attachments.push_back(std::move(j));
        }
        json["skins"].push_back({{"name", skin.name}, {"attachments", std::move(attachments)}});
    }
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
    checkKeys(json, {"format", "version", "bones", "iks", "physics", "slots", "skins", "animations"});
    Skeleton s;
    for (const Json& b : json["bones"]) addBone(s, objectOrFail(b, "bone"), {"name", "parent"});
    for (const Json& ik : arrayOrEmpty(json, "iks")) {
        checkKeys(ik, {"name", "bone", "target", "chain", "bendUp", "mix"});
        addIk(s, ik);
    }
    for (const Json& p : arrayOrEmpty(json, "physics")) {
        checkKeys(p, {"bone", "stiffness", "damping", "inertia", "gravity", "limit", "mix"});
        if (findPhysics(s, boneOrFail(s, stringAt(p, "bone")))) fail("bone '" + stringAt(p, "bone") + "' has physics twice");
        setPhysics(s, p);
    }
    for (const Json& slot : arrayOrEmpty(json, "slots")) {
        checkKeys(slot, {"name", "bone", "attachment", "blend", "color", "clip"});
        addSlot(s, slot);
    }
    for (size_t i = 0; i < s.slots.size(); ++i) readClip(s, json["slots"][i], static_cast<int>(i));
    for (const Json& j : arrayOrEmpty(json, "skins")) {
        checkKeys(j, {"name", "attachments"});
        const std::string name = stringAt(j, "name");
        if (name.empty()) fail("skin name must not be empty");
        if (name != kDefaultSkin) {
            if (s.findSkin(name)) fail("a skin named '" + name + "' already exists");
            s.skins.push_back({name, {}});
        }
        Skin& skin = skinOrFail(s, name);
        for (const Json& a : arrayOrEmpty(j, "attachments")) {
            checkKeys(a, {"slot", "name", "image", "x", "y", "rotation", "scaleX", "scaleY", "width", "height", "mesh"});
            Skin::Entry entry{slotOrFail(s, stringAt(a, "slot")), {}};
            entry.attachment.name = stringAt(a, "name");
            if (entry.attachment.name.empty()) fail("attachment name must not be empty");
            if (skin.find(entry.slot, entry.attachment.name)) fail("duplicate attachment");
            readAttachment(a, entry.attachment);
            if (a.contains("mesh")) {
                checkKeys(objectOrFail(a["mesh"], "mesh"), {"points", "triangles", "weights"});
                entry.attachment.mesh = meshFrom(s, a["mesh"]);
            }
            skin.entries.push_back(std::move(entry));
        }
    }
    for (const Json& a : arrayOrEmpty(json, "animations")) s.animations.push_back(animationFrom(s, a));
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
    applyCommand(next, command);
    commit(std::move(next), mergeKey);
}

void Document::executeAll(const Json& commands, const std::string& mergeKey) {
    if (!commands.is_array()) fail("commands must be an array");
    Skeleton next = skeleton_;
    for (size_t i = 0; i < commands.size(); ++i) {
        try {
            applyCommand(next, commands[i]);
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
    changedOnDisk();
}

bool Document::changedOnDisk() {
    std::error_code ec;
    const auto modified = std::filesystem::last_write_time(path_, ec);
    if (path_.empty() || ec || modified == modified_) return false;
    modified_ = modified;
    return true;
}

void Document::reload() {
    std::ifstream in(path_);
    if (!in) fail("cannot open " + path_.string());
    Skeleton loaded = fromJson(Json::parse(in));
    saved_ = toJson(loaded);
    commit(std::move(loaded), {});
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
    changedOnDisk();  // Remember our own write.
}

}  // namespace kukla
