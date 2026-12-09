// The home menu's scenes (Race Edition, Phase 6.2; DebugPreset::scene): a race frozen at one moment, usually its
// field waiting on the grid, seen through a camera fixed to the player's car, with no HUD. Nothing more is
// simulated or heard, but the course's animations (moving nodes, CLUT animations: flags, flashing lights,
// screens) run on, so the picture lives the way the menu's background loop needs.
// (Race screen code map: docs/dev/RACE.md.)

#include "app/screen_race_impl.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gt3r::race_screen {

void RaceScreen::start_scene(App& app) {
    // The moment: scene_at from the start signal (a standing start's hold counted), never before the race begins.
    const double hold = field_ ? std::max(0.0, -field_->race_time()) : std::max(0.0, tt_hold_);
    warp(app, std::max(0.0, hold + preset_.scene_at));
    scene_still_ = vehicle_->state();
    if (const track::Track* t = track_->runtime(); t && !preset_.scene_pos.empty()) {
        float s = 0, lat = 0, turn = 0;
        std::sscanf(preset_.scene_pos.c_str(), "%f:%f:%f", &s, &lat, &turn);
        // The body's height over the road as it stands now (its ride height), kept at the new place.
        const sim::Vec3 was = scene_still_.position;
        const sim::SurfaceHit under = t->probe(was.x, was.z, was.y + 3.0f);
        const float ride = under.hit ? was.y - under.height : 0.5f;
        const track::Pose c = t->centre_pose(s);
        sim::Vec3 p = t->point_at(s, lat);
        const sim::SurfaceHit h = t->probe(p.x, p.z, p.y + 3.0f);
        if (h.hit) p.y = h.height;
        scene_still_.position = {p.x, p.y + ride, p.z};
        const float yaw = c.yaw + turn * 3.14159265f / 180;
        scene_still_.orientation = {std::cos(yaw * 0.5f), 0, std::sin(yaw * 0.5f), 0};
        scene_still_.velocity = {0, 0, 0};
        LOG_INFO("Scene: the car at %.0f m, %.1f m left, at (%.1f, %.1f, %.1f)", s, lat, p.x, p.y, p.z);
    }
    render_state_ = prev_ = scene_still_;
    CustomCamera c;
    c.id = 1, c.name = "Scene", c.mount = CustomCamera::Mount::Body, c.body_roll = 1, c.car = CustomCamera::OwnCar::Shown;
    float v[7] = {0, 1.2f, 6, 0, -5, 40, 0};
    if (!preset_.scene_cam.empty())
        std::sscanf(preset_.scene_cam.c_str(), "%f:%f:%f:%f:%f:%f:%f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]);
    c.offset = {v[0], v[1], v[2]};
    c.yaw = v[3], c.pitch = v[4], c.fov = std::clamp(v[5], CustomCamera::kMinFov, CustomCamera::kMaxFov), c.roll = v[6];
    camera_.set_custom_cameras({c});
    camera_.set_custom_id(c.id);
    camera_.set_mode(CameraMode::Custom);
    camera_.set_intro(false, 1.0f);
    camera_.set_look_back(false);
    camera_.set_look(0, 0);
    bind_camera_car(camera_, camera_car_, car_visual_.get());
    camera_.snap(render_state_);
    camera_.update(render_state_, vehicle_->setup(), PadState{}, 1.0 / 60.0);
    preset_.hud = false;
    silence(app);
    scene_ = true;
    LOG_INFO("Scene: the race at %.2f s, camera %s", field_ ? field_->race_time() : race_time_, preset_.scene_cam.c_str());
}

void RaceScreen::update_scene(App&, double dt) {
    animate_course(float(dt));
    render_state_ = scene_still_;
    camera_.set_track_distance(track_->distance_of(render_state_.position));
    camera_.set_lap(lap_count());
    bind_camera_car(camera_, camera_car_, car_visual_.get());
    camera_.update(render_state_, vehicle_->setup(), PadState{}, dt);
}

std::vector<double> RaceScreen::scene_loop_candidates() const {
    if (preset_.scene_loop > 0) return {preset_.scene_loop};
    std::vector<float> p;
    if (course_scene_) course_scene_->clut_periods(p);
    wet_.clut_animations().periods(p);
    billboards_.clut_animations().periods(p);
    std::vector<double> out;
    for (float q : p)
        if (std::none_of(out.begin(), out.end(), [&](double o) { return std::abs(o - q) < 1e-4; })) out.push_back(q);
    if (out.empty()) return out;
    // The shortest multiple of the longest cycle every other one divides (to a frame's rounding, 1/120 s).
    const double longest = *std::max_element(out.begin(), out.end());
    for (int k = 2; longest * k <= 12.0; ++k) {
        const double t = longest * k;
        if (std::all_of(p.begin(), p.end(), [&](float q) { return std::abs(t - std::round(t / q) * q) < 1.0 / 120; })) {
            out.push_back(t);
            break;
        }
    }
    std::sort(out.begin(), out.end());
    std::string list;
    for (double q : out) list += (list.empty() ? "" : ", ") + std::to_string(q);
    LOG_INFO("Scene: %zu animations; the loops to try (s): %s", p.size(), list.c_str());
    return out;
}

namespace {
class Hosted final : public HostedScene {
public:
    explicit Hosted(const std::string& keys) : race_(parse_preset(keys)) {}
    void update(App& app, double dt) override { race_.update(app, dt); }
    void render(App& app, Ui& ui) override { race_.render(app, ui); }
    bool ready() const override { return race_.scene_ready(); }
    bool read_picture(std::vector<u32>& rgba, int& w, int& h) override { return race_.read_scene_picture(rgba, w, h); }
    std::vector<double> loop_candidates() const override { return race_.scene_loop_candidates(); }

private:
    RaceScreen race_;
};
} // namespace

} // namespace gt3r::race_screen

namespace gt3r {
std::unique_ptr<HostedScene> make_hosted_scene(const std::string& keys) {
    return std::make_unique<race_screen::Hosted>(keys);
}
} // namespace gt3r
