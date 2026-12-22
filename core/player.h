#pragma once

#include <map>
#include <string>
#include <vector>

#include "physics.h"
#include "skeleton.h"

namespace kukla {

// Plays animations of one character: layers, crossfades, queues and events.
//
// Layers are applied from low to high. A layer replaces what is below it, but only for
// the properties its animation has keys for; an additive layer is added on top instead.
// The skeleton must outlive the player and must not be edited while it is in use.
class Player {
public:
    struct Event {
        enum class Type { Started, Completed, Key };  // Completed: once per finished loop.
        Type type;
        int layer;
        std::string animation;
        EventKey key;  // For Type::Key.
    };

    explicit Player(const Skeleton& skeleton) : skeleton_(&skeleton) {}

    // Starts now, fading from whatever the layer shows over `fade` seconds, and clears the
    // layer's queue. Throws std::runtime_error for an unknown animation.
    void play(int layer, const std::string& animation, bool loop, double fade = 0);
    // Starts when the current animation, or its current loop, ends.
    void queue(int layer, const std::string& animation, bool loop, double fade = 0);
    // Fades the layer out.
    void stop(int layer, double fade = 0);

    void setAlpha(int layer, double alpha) { layers_[layer].alpha = alpha; }
    void setAdditive(int layer, bool additive) { layers_[layer].additive = additive; }
    void setTimeScale(double scale) { timeScale_ = scale > 0 ? scale : 0; }

    // Advances time and returns what happened, in order.
    std::vector<Event> update(double seconds);
    Pose pose() const;
    // Bones with physics stop swinging, for example after the character was put somewhere else.
    void resetPhysics() { physics_.reset(); }

private:
    struct Entry {
        const Animation* animation = nullptr;  // Null fades the layer out.
        bool loop = false;
        double time = 0;
        double fade = 0, fadeTime = 0;
        bool started = false;
        bool atStart = true;  // Keys at time 0 of this loop have not fired yet.

        double weight() const { return fade > 0 && fadeTime < fade ? fadeTime / fade : 1; }
    };
    struct Layer {
        std::vector<Entry> entries;  // Oldest first; each one covers those before it.
        std::vector<Entry> queue;
        double alpha = 1;
        bool additive = false;
    };

    Entry entry(const std::string& animation, bool loop, double fade) const;
    static void start(Layer& layer, Entry entry);

    Pose animate() const;  // Without physics.

    const Skeleton* skeleton_;
    Physics physics_;
    std::map<int, Layer> layers_;
    double timeScale_ = 1;
};

}  // namespace kukla
