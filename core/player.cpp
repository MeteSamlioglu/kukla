#include "player.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <utility>

namespace kukla {
namespace {

double mix(double a, double b, double t) { return a + (b - a) * t; }

}  // namespace

Player::Entry Player::entry(const std::string& name, bool loop, double fade) const {
    Entry e;
    e.animation = skeleton_->findAnimation(name);
    if (!e.animation) throw std::runtime_error("no animation named '" + name + "'");
    e.loop = loop;
    e.fade = fade;
    return e;
}

void Player::start(Layer& layer, Entry entry) {
    if (entry.weight() >= 1) layer.entries.clear();
    layer.entries.push_back(entry);
}

void Player::play(int layer, const std::string& animation, bool loop, double fade) {
    const Entry e = entry(animation, loop, fade);
    layers_[layer].queue.clear();
    start(layers_[layer], e);
}

void Player::queue(int layer, const std::string& animation, bool loop, double fade) {
    const Entry e = entry(animation, loop, fade);
    Layer& l = layers_[layer];
    if (l.entries.empty() || !l.entries.back().animation) start(l, e);
    else l.queue.push_back(e);
}

void Player::stop(int layer, double fade) {
    Layer& l = layers_[layer];
    l.queue.clear();
    if (l.entries.empty()) return;
    Entry empty;
    empty.fade = fade;
    start(l, empty);
}

std::vector<Player::Event> Player::update(double seconds) {
    std::vector<Event> events;
    if (!std::isfinite(seconds) || seconds < 0) return events;
    const double step = seconds * timeScale_;
    for (auto& [index, layer] : layers_) {
        double rest = step;
        // Each pass runs the newest entry to the end of the step, of its loop or of itself.
        while (!layer.entries.empty()) {
            Entry& e = layer.entries.back();
            const double length = e.animation ? e.animation->duration : 0;
            const bool first = !e.started;
            if (e.animation && first)
                events.push_back({Event::Type::Started, index, e.animation->name, {}});
            e.started = true;

            const bool finished = e.animation && !e.loop && e.time >= length && !first;
            const double part = e.animation && !finished ? std::min(rest, length - e.time) : rest;
            const double from = e.time, to = e.time + part;
            for (Entry& other : layer.entries) {
                other.fadeTime += part;
                if (&other == &e || !other.animation) continue;
                other.time += part;
                if (other.loop) other.time = std::fmod(other.time, other.animation->duration);
            }
            rest -= part;
            if (!e.animation || finished) break;

            // Keys at the start of a loop belong to it; the others fire when passed.
            for (const EventKey& key : e.animation->events)
                if ((key.time > from || (key.time == 0 && e.atStart && (first || part > 0))) && key.time <= to)
                    events.push_back({Event::Type::Key, index, e.animation->name, key});
            if (first || part > 0) e.atStart = false;
            e.time = to;
            if (e.time < length) break;

            e.time = length;
            events.push_back({Event::Type::Completed, index, e.animation->name, {}});
            if (!layer.queue.empty()) {
                const Entry next = layer.queue.front();
                layer.queue.erase(layer.queue.begin());
                start(layer, next);
            } else if (e.loop) {
                e.time = 0;
                e.atStart = true;
            } else {
                break;
            }
            if (rest <= 0) break;
        }
        // Drop everything that is fully covered.
        while (layer.entries.size() > 1 && layer.entries.back().weight() >= 1)
            layer.entries.erase(layer.entries.begin());
        if (!layer.entries.empty() && !layer.entries.back().animation && layer.entries.back().weight() >= 1)
            layer.entries.clear();
    }
    if (!skeleton_->physics.empty()) physics_.update(*skeleton_, animate().bones, step);
    return events;
}

Pose Player::pose() const {
    Pose pose = animate();
    physics_.apply(*skeleton_, pose.bones);
    return pose;
}

Pose Player::animate() const {
    using Property = std::pair<int, Channel>;  // Target index and channel.
    std::map<Property, double> values;
    const auto identity = [](Channel c) { return isFactor(c) ? 1.0 : 0.0; };
    Pose pose;
    pose.bones = skeleton_->bones;
    for (const Slot& slot : skeleton_->slots) {
        pose.drawOrder.push_back(static_cast<int>(pose.slots.size()));
        pose.slots.push_back({slot.color, slot.attachment, {}});
    }

    for (const auto& [index, layer] : layers_) {
        std::set<Property> keyed;
        for (const Entry& e : layer.entries)
            if (e.animation)
                for (const Track& t : e.animation->tracks) keyed.insert({t.target, t.channel});

        for (const Property& property : keyed) {
            const auto [target, channel] = property;
            const auto found = values.find(property);
            const double below = found != values.end() ? found->second : identity(channel);
            // An additive layer mixes on its own and is then combined with what is below.
            const double base = layer.additive ? identity(channel) : below;
            double value = base;
            for (const Entry& e : layer.entries) {
                const Track* track = e.animation ? e.animation->find(target, channel) : nullptr;
                value = mix(value, track ? track->sample(e.time) : base, e.weight());
            }
            value = mix(base, value, layer.alpha);
            if (layer.additive) value = isFactor(channel) ? below * value : below + value;
            values[property] = value;
        }
        // Images and draw order cannot blend: they switch halfway through a fade.
        for (const Entry& e : layer.entries) {
            if (!e.animation || e.weight() * layer.alpha < 0.5) continue;
            for (const AttachmentKey& key : e.animation->attachments)
                if (key.time <= e.time) pose.slots[key.slot].attachment = key.attachment;
            for (const DrawOrderKey& key : e.animation->drawOrders)
                if (key.time <= e.time) pose.drawOrder = key.order;
        }
    }

    // Mesh deformation of the attachment that ended up visible, mixed like the values above.
    for (size_t slot = 0; slot < pose.slots.size(); ++slot) {
        std::vector<Vec2>& below = pose.slots[slot].deform;
        for (const auto& [index, layer] : layers_) {
            std::vector<const DeformTrack*> tracks;
            size_t size = below.size();
            for (const Entry& e : layer.entries) {
                tracks.push_back(e.animation ? e.animation->findDeform(static_cast<int>(slot), pose.slots[slot].attachment)
                                             : nullptr);
                if (tracks.back()) size = tracks.back()->keys.front().offsets.size();
            }
            if (std::all_of(tracks.begin(), tracks.end(), [](const DeformTrack* t) { return !t; })) continue;
            below.resize(size);
            const std::vector<Vec2> base = layer.additive ? std::vector<Vec2>(size) : below;
            std::vector<Vec2> value = base;
            for (size_t e = 0; e < tracks.size(); ++e) {
                const std::vector<Vec2> target = tracks[e] ? tracks[e]->sample(layer.entries[e].time) : base;
                for (size_t i = 0; i < size; ++i)
                    value[i] = {mix(value[i].x, target[i].x, layer.entries[e].weight()),
                                mix(value[i].y, target[i].y, layer.entries[e].weight())};
            }
            for (size_t i = 0; i < size; ++i) {
                const Vec2 v{mix(base[i].x, value[i].x, layer.alpha), mix(base[i].y, value[i].y, layer.alpha)};
                below[i] = layer.additive ? Vec2{below[i].x + v.x, below[i].y + v.y} : v;
            }
        }
    }

    for (const auto& [property, value] : values) {
        const auto [target, channel] = property;
        double& out = isSlotChannel(channel) ? pose.slots[target].color[colorIndex(channel)]
                                             : pose.bones[target].*boneMember(channel);
        if (isFactor(channel)) out *= value;
        else out += value;
    }
    for (Pose::SlotState& slot : pose.slots)
        for (double& c : slot.color) c = std::clamp(c, 0.0, 1.0);
    for (const IkConstraint& ik : skeleton_->iks) applyIk(ik, pose.bones);
    return pose;
}

}  // namespace kukla
