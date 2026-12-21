#include "lint.h"

#include <cmath>

namespace kukla {

std::vector<Problem> lint(const Skeleton& s, const std::filesystem::path& folder) {
    constexpr double kMaxTurn = 1440;  // Degrees per second.
    std::vector<Problem> problems;
    const auto add = [&](bool error, std::string where, std::string message) {
        problems.push_back({error, std::move(where), std::move(message)});
    };
    const auto exists = [&](int slot, const std::string& name) {
        if (name.empty()) return true;
        for (const Skin& skin : s.skins)
            if (skin.find(slot, name)) return true;
        return false;
    };

    for (size_t i = 0; i < s.slots.size(); ++i)
        if (!exists(static_cast<int>(i), s.slots[i].attachment))
            add(true, "slot " + s.slots[i].name, "no skin has the attachment '" + s.slots[i].attachment + "'");
    for (const Skin& skin : s.skins)
        for (const Skin::Entry& e : skin.entries) {
            std::error_code ec;
            if (!std::filesystem::is_regular_file(folder / e.attachment.image, ec))
                add(true, "skin " + skin.name + ", slot " + s.slots[e.slot].name, "missing image " + e.attachment.image);
        }
    for (const Bone& b : s.bones)
        if (b.scaleX == 0 || b.scaleY == 0) add(false, "bone " + b.name, "setup scale is 0, so it cannot be animated");

    for (const Animation& a : s.animations) {
        const std::string where = "animation " + a.name;
        if (a.tracks.empty() && a.deforms.empty() && a.attachments.empty() && a.drawOrders.empty() && a.events.empty())
            add(false, where, "has no keys");
        for (const Track& t : a.tracks) {
            const std::string name =
                (isSlotChannel(t.channel) ? s.slots[t.target].name : s.bones[t.target].name) + "." + channelName(t.channel);
            if (std::abs(t.sample(0) - t.sample(a.duration)) > 0.01)
                add(false, where, name + " differs between start and end, so it jumps when looped");
            if (t.channel != Channel::Rotation) continue;
            for (size_t i = 1; i < t.keys.size(); ++i) {
                const Key &from = t.keys[i - 1], &to = t.keys[i];
                if (from.curve.type == Curve::Type::Stepped) continue;
                if (std::abs(to.value - from.value) / (to.time - from.time) > kMaxTurn)
                    add(false, where, name + " turns very fast before " + std::to_string(to.time) + " s");
            }
        }
        for (const AttachmentKey& k : a.attachments)
            if (!exists(k.slot, k.attachment))
                add(true, where, "slot " + s.slots[k.slot].name + " switches to the missing attachment '" + k.attachment + "'");
    }
    return problems;
}

}  // namespace kukla
