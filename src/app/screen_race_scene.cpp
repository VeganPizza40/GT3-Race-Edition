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
        std::sscanf(preset_.scene_pos.c_str(), "%f:%f:%f", &scene_pos_v_[0], &scene_pos_v_[1], &scene_pos_v_[2]);
        // The body's height over the road as it stands now (its ride height), kept at the new place.
        const sim::Vec3 was = scene_still_.position;
        const sim::SurfaceHit under = t->probe(was.x, was.z, was.y + 3.0f);
        scene_ride_ = under.hit ? was.y - under.height : 0.5f;
        scene_placed_ = true;
        place_scene_car();
    } else if (t && preset_.scene_edit) { // (the free camera moves the car from where it stands)
        scene_pos_v_[0] = track_->distance_of(scene_still_.position);
        const sim::SurfaceHit under = t->probe(scene_still_.position.x, scene_still_.position.z, scene_still_.position.y + 3.0f);
        scene_ride_ = under.hit ? scene_still_.position.y - under.height : 0.5f;
    }
    render_state_ = prev_ = scene_still_;
    if (!preset_.scene_cam.empty())
        std::sscanf(preset_.scene_cam.c_str(), "%f:%f:%f:%f:%f:%f:%f", &scene_cam_v_[0], &scene_cam_v_[1], &scene_cam_v_[2],
                    &scene_cam_v_[3], &scene_cam_v_[4], &scene_cam_v_[5], &scene_cam_v_[6]);
    apply_scene_camera();
    bind_camera_car(camera_, camera_car_, car_visual_.get());
    camera_.snap(render_state_);
    camera_.update(render_state_, vehicle_->setup(), PadState{}, 1.0 / 60.0);
    preset_.hud = false;
    silence(app);
    scene_ = true;
    LOG_INFO("Scene: the race at %.2f s, camera %s", field_ ? field_->race_time() : race_time_, preset_.scene_cam.c_str());
}

// The car at scene_pos_v_ (on the road there, facing along it, turned).
void RaceScreen::place_scene_car() {
    const track::Track* t = track_->runtime();
    if (!t) return;
    const float s = scene_pos_v_[0], lat = scene_pos_v_[1], turn = scene_pos_v_[2];
    const track::Pose c = t->centre_pose(s);
    sim::Vec3 p = t->point_at(s, lat);
    const sim::SurfaceHit h = t->probe(p.x, p.z, p.y + 3.0f);
    if (h.hit) p.y = h.height;
    const sim::Vec3 was_p = scene_still_.position;
    const sim::Quat was_q = scene_still_.orientation;
    scene_still_.position = {p.x, p.y + scene_ride_, p.z};
    const float yaw = c.yaw + turn * 3.14159265f / 180;
    scene_still_.orientation = {std::cos(yaw * 0.5f), 0, std::sin(yaw * 0.5f), 0};
    scene_still_.velocity = {0, 0, 0};
    // The wheels' contact points go with the car, on the road under them: the car's light is the road's there (its
    // shade, or on a night course the lamps it names under the front-left wheel); left behind, a night car moved off
    // the grid was lit by the grid's lamps, far off, and showed black.
    auto rotate = [](const sim::Quat& q, const sim::Vec3& v) { // q v q*
        const sim::Vec3 u{q.x, q.y, q.z};
        return v + u.cross(u.cross(v) + v * q.w) * 2.0f;
    };
    const sim::Quat inv{was_q.w, -was_q.x, -was_q.y, -was_q.z};
    for (sim::WheelState& w : scene_still_.wheels) {
        sim::Vec3 at = scene_still_.position + rotate(scene_still_.orientation, rotate(inv, w.contact - was_p));
        if (const sim::SurfaceHit g = t->probe(at.x, at.z, at.y + 2.0f); g.hit) at.y = g.height;
        w.contact = at;
    }
    if (!preset_.scene_edit) LOG_INFO("Scene: the car at %.0f m, %.1f m left, at (%.1f, %.1f, %.1f)", s, lat, p.x, p.y, p.z);
}

// The camera fixed to the car at scene_cam_v_.
void RaceScreen::apply_scene_camera() {
    const float* v = scene_cam_v_;
    CustomCamera c;
    c.id = 1, c.name = "Scene", c.mount = CustomCamera::Mount::Body, c.body_roll = 1, c.car = CustomCamera::OwnCar::Shown;
    c.offset = {v[0], v[1], v[2]};
    c.yaw = v[3], c.pitch = v[4], c.fov = std::clamp(v[5], CustomCamera::kMinFov, CustomCamera::kMaxFov), c.roll = v[6];
    camera_.set_custom_cameras({c});
    camera_.set_custom_id(c.id);
    camera_.set_mode(CameraMode::Custom);
    camera_.set_intro(false, 1.0f);
    camera_.set_look_back(false);
    camera_.set_look(0, 0);
}

void RaceScreen::update_scene(App&, double dt) {
    animate_course(float(dt), !preset_.scene_still_parts);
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
    void mark() override { race_.scene_mark(); }
    void rewind() override { race_.scene_rewind(); }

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
