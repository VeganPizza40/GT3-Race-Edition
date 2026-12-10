#include "race/clut_animations.h"

#include <cmath>
namespace gt3r::race {

void ClutAnimations::add(render::GpuModel* model, std::vector<gtm1::ClutSet>&& sets) {
    if (model && !sets.empty()) models_.push_back({model, std::move(sets)});
}

size_t ClutAnimations::animations() const {
    size_t n = 0;
    for (const Model& m : models_)
        for (const gtm1::ClutSet& s : m.sets) n += s.textures.player().animations().size();
    return n;
}

size_t ClutAnimations::textures() const {
    size_t n = 0;
    for (const Model& m : models_)
        for (const gtm1::ClutSet& s : m.sets) n += s.textures.records().size();
    return n;
}

void ClutAnimations::restart(float countdown) {
    for (Model& m : models_)
        for (gtm1::ClutSet& s : m.sets) {
            s.textures.player().reset();
            s.textures.player().start_signal(countdown);
        }
}

void ClutAnimations::animate(float seconds) {
    for (Model& m : models_)
        for (gtm1::ClutSet& s : m.sets) s.textures.player().update(seconds);
}

void ClutAnimations::periods(std::vector<float>& out) const {
    for (const Model& m : models_)
        for (const gtm1::ClutSet& s : m.sets)
            for (const Tex1::ClutAnimation& a : s.textures.player().animations()) {
                if (a.group != 0 || a.mode > 1 || a.frames.size() < 2) continue;
                float sum = 0;
                bool held = false;
                for (const Tex1::ClutAnimation::Frame& f : a.frames) held = held || f.seconds < 0, sum += std::abs(f.seconds);
                if (held || sum <= 0) continue;
                // A ping-pong passes its end frames once a cycle and the others twice.
                if (a.mode == 1) sum = 2 * sum - std::abs(a.frames.front().seconds) - std::abs(a.frames.back().seconds);
                out.push_back(sum);
            }
}

std::vector<ClutPlayer> ClutAnimations::state() const {
    std::vector<ClutPlayer> s;
    for (const Model& m : models_)
        for (const gtm1::ClutSet& c : m.sets) s.push_back(c.textures.player());
    return s;
}

void ClutAnimations::set_state(const std::vector<ClutPlayer>& s) {
    size_t i = 0;
    for (Model& m : models_)
        for (gtm1::ClutSet& c : m.sets)
            if (i < s.size()) c.textures.player() = s[i++];
}

void ClutAnimations::upload() {
    for (Model& m : models_) {
        std::vector<render::GpuModel::TextureUpdate> updates;
        for (gtm1::ClutSet& s : m.sets)
            for (u32 r : s.textures.refresh()) updates.push_back({size_t(s.first) + r, s.textures.rgba(r)});
        if (!updates.empty()) m.gpu->update_textures(updates);
    }
}

} // namespace gt3r::race
