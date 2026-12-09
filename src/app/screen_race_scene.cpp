// The home menu's scenes (Race Edition, Phase 6.2; DebugPreset::scene): a race frozen at one moment, usually its
// field waiting on the grid, seen through a camera fixed to the player's car, with no HUD. Nothing more is
// simulated or heard, but the course's animations (moving nodes, CLUT animations: flags, flashing lights,
// screens) run on, so the picture lives the way the menu's background loop needs.
// (Race screen code map: docs/dev/RACE.md.)

#include "app/screen_race_impl.h"

#include <cstdio>

namespace gt3r::race_screen {

void RaceScreen::start_scene(App& app) {
    // The moment: scene_at from the start signal (a standing start's hold counted), never before the race begins.
    const double hold = field_ ? std::max(0.0, -field_->race_time()) : std::max(0.0, tt_hold_);
    warp(app, std::max(0.0, hold + preset_.scene_at));
    render_state_ = prev_ = scene_still_ = vehicle_->state();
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

} // namespace gt3r::race_screen
