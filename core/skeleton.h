#pragma once

#include <array>
#include <string>
#include <vector>

namespace kukla {

struct Vec2 {
    double x = 0, y = 0;
};

// 2D affine transform. (a, c) is the X axis, (b, d) the Y axis. Y points up.
struct Affine {
    double a = 1, b = 0, c = 0, d = 1, x = 0, y = 0;

    Vec2 apply(Vec2 p) const { return {a * p.x + b * p.y + x, c * p.x + d * p.y + y}; }
    double determinant() const { return a * d - b * c; }
    bool invertible() const;
    Affine inverse() const;  // Requires invertible().
};

Affine operator*(const Affine& parent, const Affine& local);

// Setup pose of one bone, relative to its parent. Angles are in degrees.
struct Bone {
    std::string name;
    int parent = -1;  // Index into Skeleton::bones, -1 for a root.
    double length = 0;
    double x = 0, y = 0;
    double rotation = 0;
    double scaleX = 1, scaleY = 1;
    double shearX = 0, shearY = 0;

    Affine local() const;
};

enum class Blend { Normal, Additive, Multiply, Screen };
const char* blendName(Blend blend);

using Color = std::array<double, 4>;  // RGBA, 0 to 1, not premultiplied.

// A place on a bone where one attachment at a time is drawn.
struct Slot {
    std::string name;
    int bone = 0;
    Color color{1, 1, 1, 1};
    Blend blend = Blend::Normal;
    std::string attachment;  // Shown in the setup pose; empty for none.
    int clip = -1;  // Slot whose shape this one is cut to, such as the white of an eye; -1 for none.
};

struct Influence {
    int bone = 0;
    double weight = 0;
};

// Points on an image, in its pixels with the origin at its center and Y up. The position
// is also the texture coordinate, so a mesh in the setup pose looks like the plain image.
struct Mesh {
    std::vector<Vec2> points;
    std::vector<std::array<int, 3>> triangles;
    // Per point, the bones that move it, with weights that add up to 1. Empty when the whole
    // mesh, or an empty entry when that point, simply follows the slot's bone.
    std::vector<std::vector<Influence>> weights;
};

// An image, centered on (x, y) in the slot's bone space.
struct Attachment {
    std::string name;
    std::string image;  // Path relative to the skeleton file.
    double x = 0, y = 0;
    double rotation = 0;
    double scaleX = 1, scaleY = 1;
    double width = 0, height = 0;

    Mesh mesh;  // Without points, the image is drawn as a plain rectangle.

    bool hasMesh() const { return !mesh.points.empty(); }
    Affine placement() const;  // From image space to the slot's bone space.
    // The mesh, or the image's rectangle as two triangles.
    Mesh geometry() const;
};

inline constexpr const char* kDefaultSkin = "default";

struct Skin {
    struct Entry {
        int slot = 0;
        Attachment attachment;
    };
    std::string name;
    std::vector<Entry> entries;

    const Attachment* find(int slot, const std::string& attachment) const;
};

// Animatable properties of bones and, from Red on, of slots. Key values are relative to
// the setup pose: scale and color are factors, everything else is an offset.
enum class Channel { X, Y, Rotation, ScaleX, ScaleY, ShearX, ShearY, Red, Green, Blue, Alpha };
inline constexpr Channel kChannels[] = {
    Channel::X,      Channel::Y,      Channel::Rotation, Channel::ScaleX, Channel::ScaleY, Channel::ShearX,
    Channel::ShearY, Channel::Red,    Channel::Green,    Channel::Blue,   Channel::Alpha};
const char* channelName(Channel channel);
inline bool isSlotChannel(Channel c) { return c >= Channel::Red; }
inline bool isFactor(Channel c) {
    return c == Channel::ScaleX || c == Channel::ScaleY || isSlotChannel(c);
}
double Bone::*boneMember(Channel channel);  // Bone channels only.
inline int colorIndex(Channel c) { return static_cast<int>(c) - static_cast<int>(Channel::Red); }

// Shape of the interpolation from one key to the next.
struct Curve {
    enum class Type { Linear, Stepped, Bezier };
    Type type = Type::Linear;
    // Bezier handles in the unit square, from (0,0) to (1,1). x1 and x2 are in [0, 1].
    double x1 = 0.25, y1 = 0, x2 = 0.75, y2 = 1;

    double evaluate(double t) const;  // t in [0, 1].
};

struct Key {
    double time = 0;
    double value = 0;
    Curve curve;
};

struct Track {
    int target = 0;  // Bone index, or slot index for slot channels.
    Channel channel = Channel::Rotation;
    std::vector<Key> keys;  // Sorted by time, never empty, no two at the same time.

    double sample(double time) const;  // Holds the first and last key outside their range.
};

// Discrete keys, in effect from their time until the next key.
struct AttachmentKey {
    double time = 0;
    int slot = 0;
    std::string attachment;  // Empty hides the slot.
};
struct DeformKey {
    double time = 0;
    std::vector<Vec2> offsets;  // One per mesh point, in image space.
    Curve curve;
};
// Moves the points of one mesh. Applies to every skin's attachment of that name with the
// same number of points.
struct DeformTrack {
    int slot = 0;
    std::string attachment;
    std::vector<DeformKey> keys;  // Sorted by time, never empty, all the same size.

    std::vector<Vec2> sample(double time) const;
};
struct DrawOrderKey {
    double time = 0;
    std::vector<int> order;  // Every slot once, back to front.
};
struct EventKey {
    double time = 0;
    std::string name;
    double number = 0;
    std::string text;
};

struct Animation {
    std::string name;
    double duration = 1;  // Seconds. No key lies after it.
    std::vector<Track> tracks;
    std::vector<DeformTrack> deforms;
    // Each sorted by time.
    std::vector<AttachmentKey> attachments;
    std::vector<DrawOrderKey> drawOrders;
    std::vector<EventKey> events;

    const Track* find(int target, Channel channel) const;
    const DeformTrack* findDeform(int slot, const std::string& attachment) const;
};

// Requires every parent to come before its children.
std::vector<Affine> worldTransforms(const std::vector<Bone>& bones);

// Turns a bone, and with chain 2 also its parent, so that its tip reaches a target bone.
struct IkConstraint {
    std::string name;
    int bone = 0;
    int target = 0;       // Never one of the turned bones or below them.
    int chain = 1;        // 1 or 2.
    bool bendUp = true;   // Chain 2: which side the joint bends to.
    double mix = 1;       // 0 leaves the animation as it is, 1 reaches fully.
};

// Turns the bones of one constraint. Lengths are exact unless a parent is stretched unevenly.
void applyIk(const IkConstraint& ik, std::vector<Bone>& bones);

// Lets a bone lag behind and swing while the game runs. At most one per bone.
struct PhysicsConstraint {
    int bone = 0;
    double stiffness = 120;  // How hard it is pulled back to its animated place.
    double damping = 9;      // How quickly the swinging dies down.
    double inertia = 0.5;    // How much of the movement of its start throws it: 0 none, 1 all.
    double gravity = 0;      // Pulls the tip down, in lengths of the bone per second squared.
    double limit = 60;       // Largest turn away from the animated place, in degrees.
    double mix = 1;
};

struct DrawPoint {
    Vec2 position;  // In the world.
    Vec2 texture;   // 0 to 1, from the top left of the image.
};

struct Pose {
    std::vector<Bone> bones;
    struct SlotState {
        Color color;
        std::string attachment;
        std::vector<Vec2> deform;  // Offsets for the shown attachment; may be empty.
    };
    std::vector<SlotState> slots;
    std::vector<int> drawOrder;  // Slot indices, back to front.
};

// Invariants: a parent always comes before its children in `bones`, and the first skin
// is the default skin.
struct Skeleton {
    std::vector<Bone> bones;
    std::vector<Slot> slots;  // In setup draw order, back to front.
    std::vector<Skin> skins{{kDefaultSkin, {}}};
    std::vector<IkConstraint> iks;  // Applied in this order after the animation.
    std::vector<PhysicsConstraint> physics;  // Applied last, by the Physics class.
    std::vector<Animation> animations;

    int find(const std::string& name) const;  // Bone index, -1 when missing.
    int findSlot(const std::string& name) const;
    const Skin* findSkin(const std::string& name) const;
    // Looks in the given skin first, then in the default skin.
    const Attachment* attachment(int slot, const std::string& name, const std::string& skin) const;
    const Animation* findAnimation(const std::string& name) const;
    // The animation applied to the setup pose; just the setup pose when it is null.
    Pose pose(const Animation* animation, double time) const;
    // For each point of attachment.geometry(), the transform from image space to the world.
    std::vector<Affine> pointTransforms(int slot, const Attachment& attachment,
                                        const std::vector<Affine>& world) const;
    // The points of attachment.geometry() in the world, deformed and moved by the bones.
    std::vector<Vec2> worldPoints(int slot, const Attachment& attachment, const Pose& pose,
                                  const std::vector<Affine>& world) const;
    // What to draw for a slot in this pose: corners of triangles, three by three, already cut to
    // the shape of its clip slot. Nothing when the slot is empty or its clip slot shows nothing.
    std::vector<DrawPoint> drawPoints(int slot, const Pose& pose, const std::vector<Affine>& world, const std::string& skin) const;
    std::vector<Affine> worldTransforms() const { return kukla::worldTransforms(bones); }
};

}  // namespace kukla
