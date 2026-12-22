#include "skeleton.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kukla {

bool Affine::invertible() const { return std::abs(determinant()) > 1e-9; }

Affine Affine::inverse() const {
    const double k = 1.0 / determinant();
    Affine r{d * k, -b * k, -c * k, a * k, 0, 0};
    r.x = -(r.a * x + r.b * y);
    r.y = -(r.c * x + r.d * y);
    return r;
}

Affine operator*(const Affine& p, const Affine& l) {
    const Vec2 origin = p.apply({l.x, l.y});
    return {p.a * l.a + p.b * l.c, p.a * l.b + p.b * l.d,
            p.c * l.a + p.d * l.c, p.c * l.b + p.d * l.d,
            origin.x, origin.y};
}

Affine Bone::local() const {
    constexpr double rad = std::numbers::pi / 180.0;
    const double xAxis = (rotation + shearX) * rad;
    const double yAxis = (rotation + 90 + shearY) * rad;
    return {std::cos(xAxis) * scaleX, std::cos(yAxis) * scaleY,
            std::sin(xAxis) * scaleX, std::sin(yAxis) * scaleY, x, y};
}

int Skeleton::find(const std::string& name) const {
    for (size_t i = 0; i < bones.size(); ++i)
        if (bones[i].name == name) return static_cast<int>(i);
    return -1;
}

const Animation* Skeleton::findAnimation(const std::string& name) const {
    for (const Animation& a : animations)
        if (a.name == name) return &a;
    return nullptr;
}

Pose Skeleton::pose(const Animation* animation, double time) const {
    Pose posed;
    posed.bones = bones;
    for (const Slot& slot : slots) {
        posed.drawOrder.push_back(static_cast<int>(posed.slots.size()));
        posed.slots.push_back({slot.color, slot.attachment, {}});
    }
    if (!animation) {
        for (const IkConstraint& ik : iks) applyIk(ik, posed.bones);
        return posed;
    }
    for (const Track& track : animation->tracks) {
        double& target = isSlotChannel(track.channel)
                             ? posed.slots[track.target].color[colorIndex(track.channel)]
                             : posed.bones[track.target].*boneMember(track.channel);
        if (isFactor(track.channel)) target *= track.sample(time);
        else target += track.sample(time);
    }
    for (Pose::SlotState& slot : posed.slots)
        for (double& c : slot.color) c = std::clamp(c, 0.0, 1.0);
    for (const AttachmentKey& key : animation->attachments)
        if (key.time <= time) posed.slots[key.slot].attachment = key.attachment;
    for (const DeformTrack& track : animation->deforms)
        if (posed.slots[track.slot].attachment == track.attachment)
            posed.slots[track.slot].deform = track.sample(time);
    for (const IkConstraint& ik : iks) applyIk(ik, posed.bones);
    for (const DrawOrderKey& key : animation->drawOrders)
        if (key.time <= time) posed.drawOrder = key.order;
    return posed;
}

void applyIk(const IkConstraint& ik, std::vector<Bone>& bones) {
    std::vector<Affine> world = worldTransforms(bones);
    const Vec2 target{world[ik.target].x, world[ik.target].y};

    // Turns a bone so that the world point `from`, which moves with it, lies towards `to`.
    const auto turn = [&](int index, Vec2 from, Vec2 to) {
        Bone& bone = bones[index];
        const Affine parent = bone.parent >= 0 ? world[bone.parent] : Affine{};
        if (!parent.invertible()) return;
        const Vec2 a = parent.inverse().apply(from), b = parent.inverse().apply(to);
        const double angle = std::atan2(b.y - bone.y, b.x - bone.x) - std::atan2(a.y - bone.y, a.x - bone.x);
        bone.rotation += std::remainder(angle, 2 * std::numbers::pi) * 180 / std::numbers::pi * ik.mix;
    };
    const auto distance = [](Vec2 a, Vec2 b) { return std::hypot(a.x - b.x, a.y - b.y); };
    const auto tip = [&] { return world[ik.bone].apply({bones[ik.bone].length, 0}); };

    if (ik.chain == 2) {
        const int upper = bones[ik.bone].parent;
        const Vec2 start{world[upper].x, world[upper].y}, joint{world[ik.bone].x, world[ik.bone].y};
        const double first = distance(start, joint), second = distance(joint, tip()), reach = distance(start, target);
        if (first < 1e-9 || reach < 1e-9) return;
        // Law of cosines; the clamp straightens the chain when the target is out of reach.
        const double cosine = (first * first + reach * reach - second * second) / (2 * first * reach);
        const double bend = std::acos(std::clamp(cosine, -1.0, 1.0)) * (ik.bendUp ? 1 : -1);
        const double angle = std::atan2(target.y - start.y, target.x - start.x) + bend;
        turn(upper, joint, {start.x + std::cos(angle) * first, start.y + std::sin(angle) * first});
        world = worldTransforms(bones);
    }
    if (distance(tip(), {world[ik.bone].x, world[ik.bone].y}) > 1e-9) turn(ik.bone, tip(), target);
}

int Skeleton::findSlot(const std::string& name) const {
    for (size_t i = 0; i < slots.size(); ++i)
        if (slots[i].name == name) return static_cast<int>(i);
    return -1;
}

const Skin* Skeleton::findSkin(const std::string& name) const {
    for (const Skin& s : skins)
        if (s.name == name) return &s;
    return nullptr;
}

const Attachment* Skeleton::attachment(int slot, const std::string& name, const std::string& skin) const {
    if (name.empty()) return nullptr;
    if (const Skin* s = findSkin(skin))
        if (const Attachment* a = s->find(slot, name)) return a;
    return skins.front().find(slot, name);
}

const Attachment* Skin::find(int slot, const std::string& attachment) const {
    for (const Entry& e : entries)
        if (e.slot == slot && e.attachment.name == attachment) return &e.attachment;
    return nullptr;
}

Affine Attachment::placement() const {
    Bone placement;
    placement.x = x;
    placement.y = y;
    placement.rotation = rotation;
    placement.scaleX = scaleX;
    placement.scaleY = scaleY;
    return placement.local();
}

Mesh Attachment::geometry() const {
    if (hasMesh()) return mesh;
    const double w = width / 2, h = height / 2;
    return {{{-w, -h}, {w, -h}, {w, h}, {-w, h}}, {{0, 1, 2}, {0, 2, 3}}, {}};
}

std::vector<Affine> Skeleton::pointTransforms(int slot, const Attachment& a,
                                              const std::vector<Affine>& world) const {
    const Affine placement = a.placement();
    const int own = slots[slot].bone;
    const size_t count = a.hasMesh() ? a.mesh.points.size() : 4;
    std::vector<Affine> result(count, world[own] * placement);
    if (a.mesh.weights.empty()) return result;

    // How each bone moved since the setup pose, in which the mesh was attached to it.
    const std::vector<Affine> setup = worldTransforms();
    std::vector<Affine> moved(bones.size());
    for (size_t i = 0; i < bones.size(); ++i)
        moved[i] = setup[i].invertible() ? world[i] * setup[i].inverse() : world[own] * setup[own].inverse();
    const Affine base = setup[own] * placement;
    for (size_t i = 0; i < count; ++i) {
        if (a.mesh.weights[i].empty()) continue;
        Affine sum{0, 0, 0, 0, 0, 0};
        for (const Influence& w : a.mesh.weights[i]) {
            const Affine m = moved[w.bone] * base;
            sum.a += m.a * w.weight;
            sum.b += m.b * w.weight;
            sum.c += m.c * w.weight;
            sum.d += m.d * w.weight;
            sum.x += m.x * w.weight;
            sum.y += m.y * w.weight;
        }
        result[i] = sum;
    }
    return result;
}

std::vector<Vec2> Skeleton::worldPoints(int slot, const Attachment& a, const Pose& pose,
                                        const std::vector<Affine>& world) const {
    std::vector<Vec2> points = a.geometry().points;
    const std::vector<Affine> transforms = pointTransforms(slot, a, world);
    const std::vector<Vec2>& deform = pose.slots[slot].deform;
    const bool deformed = a.hasMesh() && deform.size() == points.size();
    for (size_t i = 0; i < points.size(); ++i) {
        Vec2 p = points[i];
        if (deformed) p = {p.x + deform[i].x, p.y + deform[i].y};
        points[i] = transforms[i].apply(p);
    }
    return points;
}

namespace {

double side(Vec2 a, Vec2 b, Vec2 p) { return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x); }

// The part of a convex shape that lies left of the line from a to b.
std::vector<DrawPoint> cut(const std::vector<DrawPoint>& shape, Vec2 a, Vec2 b) {
    std::vector<DrawPoint> out;
    for (size_t i = 0; i < shape.size(); ++i) {
        const DrawPoint &p = shape[i], &q = shape[(i + 1) % shape.size()];
        const double sp = side(a, b, p.position), sq = side(a, b, q.position);
        if (sp >= 0) out.push_back(p);
        if ((sp > 0 && sq < 0) || (sp < 0 && sq > 0)) {
            const double t = sp / (sp - sq);
            const auto mix = [t](Vec2 u, Vec2 v) { return Vec2{u.x + (v.x - u.x) * t, u.y + (v.y - u.y) * t}; };
            out.push_back({mix(p.position, q.position), mix(p.texture, q.texture)});
        }
    }
    return out;
}

}  // namespace

std::vector<DrawPoint> Skeleton::drawPoints(int slot, const Pose& pose, const std::vector<Affine>& world, const std::string& skin) const {
    const Attachment* a = attachment(slot, pose.slots[slot].attachment, skin);
    if (!a) return {};
    const Mesh mesh = a->geometry();
    const std::vector<Vec2> points = worldPoints(slot, *a, pose, world);
    std::vector<DrawPoint> result;
    for (const auto& t : mesh.triangles)
        for (const int i : t) result.push_back({points[i], {mesh.points[i].x / a->width + 0.5, 0.5 - mesh.points[i].y / a->height}});
    const int mask = slots[slot].clip;
    if (mask < 0) return result;

    // Every triangle is cut to every triangle of the mask; those do not overlap each other.
    const Attachment* m = attachment(mask, pose.slots[mask].attachment, skin);
    if (!m) return {};
    const std::vector<Vec2> shape = worldPoints(mask, *m, pose, world);
    const Mesh maskMesh = m->geometry();
    std::vector<DrawPoint> clipped;
    for (size_t i = 0; i + 2 < result.size(); i += 3)
        for (const auto& t : maskMesh.triangles) {
            std::array<Vec2, 3> c{shape[t[0]], shape[t[1]], shape[t[2]]};
            const double area = side(c[0], c[1], c[2]);
            if (std::abs(area) < 1e-9) continue;
            if (area < 0) std::swap(c[1], c[2]);  // Mirrored.
            std::vector<DrawPoint> part(result.begin() + static_cast<long>(i), result.begin() + static_cast<long>(i) + 3);
            for (int k = 0; k < 3 && part.size() >= 3; ++k) part = cut(part, c[k], c[(k + 1) % 3]);
            for (size_t k = 2; k < part.size(); ++k) clipped.insert(clipped.end(), {part[0], part[k - 1], part[k]});
        }
    return clipped;
}

std::vector<Vec2> DeformTrack::sample(double time) const {
    if (time <= keys.front().time) return keys.front().offsets;
    if (time >= keys.back().time) return keys.back().offsets;
    const auto next = std::upper_bound(keys.begin(), keys.end(), time,
                                       [](double t, const DeformKey& k) { return t < k.time; });
    const DeformKey& a = *(next - 1);
    const double t = a.curve.evaluate((time - a.time) / (next->time - a.time));
    std::vector<Vec2> result = a.offsets;
    for (size_t i = 0; i < result.size(); ++i) {
        result[i].x += (next->offsets[i].x - result[i].x) * t;
        result[i].y += (next->offsets[i].y - result[i].y) * t;
    }
    return result;
}

const DeformTrack* Animation::findDeform(int slot, const std::string& attachment) const {
    for (const DeformTrack& t : deforms)
        if (t.slot == slot && t.attachment == attachment) return &t;
    return nullptr;
}

const char* blendName(Blend blend) {
    static constexpr const char* names[] = {"normal", "additive", "multiply", "screen"};
    return names[static_cast<int>(blend)];
}

const char* channelName(Channel channel) {
    static constexpr const char* names[] = {"x",      "y",      "rotation", "scaleX",
                                            "scaleY", "shearX", "shearY",   "red",
                                            "green",  "blue",   "alpha"};
    return names[static_cast<int>(channel)];
}

double Bone::*boneMember(Channel channel) {
    static constexpr double Bone::*members[] = {&Bone::x,      &Bone::y,      &Bone::rotation,
                                                &Bone::scaleX, &Bone::scaleY, &Bone::shearX,
                                                &Bone::shearY};
    return members[static_cast<int>(channel)];
}

double Curve::evaluate(double t) const {
    if (type == Type::Linear) return t;
    if (type == Type::Stepped) return t < 1 ? 0 : 1;
    if (t <= 0 || t >= 1) return std::clamp(t, 0.0, 1.0);
    const auto bezier = [](double p1, double p2, double s) {
        const double r = 1 - s;
        return 3 * r * r * s * p1 + 3 * r * s * s * p2 + s * s * s;
    };
    // x(s) never decreases because x1 and x2 are in [0, 1], so bisection finds s.
    double low = 0, high = 1;
    for (int i = 0; i < 40; ++i) {
        const double mid = (low + high) / 2;
        (bezier(x1, x2, mid) < t ? low : high) = mid;
    }
    return bezier(y1, y2, (low + high) / 2);
}

double Track::sample(double time) const {
    if (time <= keys.front().time) return keys.front().value;
    if (time >= keys.back().time) return keys.back().value;
    const auto next = std::upper_bound(keys.begin(), keys.end(), time,
                                       [](double t, const Key& k) { return t < k.time; });
    const Key& a = *(next - 1);
    const double t = (time - a.time) / (next->time - a.time);
    return a.value + (next->value - a.value) * a.curve.evaluate(t);
}

const Track* Animation::find(int target, Channel channel) const {
    for (const Track& t : tracks)
        if (t.target == target && t.channel == channel) return &t;
    return nullptr;
}

std::vector<Affine> worldTransforms(const std::vector<Bone>& bones) {
    std::vector<Affine> world;
    world.reserve(bones.size());
    for (const Bone& bone : bones)
        world.push_back(bone.parent < 0 ? bone.local() : world[bone.parent] * bone.local());
    return world;
}

}  // namespace kukla
