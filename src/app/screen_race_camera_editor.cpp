// The camera editor (Settings -> Cameras, app/camera_editor.h) on the race screen: the arcade's
// Normal race on the course of the player's last race with its car ([cameras] preview_*; Trial
// Mountain and the event's car before any race), driven by the computer for a few seconds past
// the start signal, then frozen: nothing more is simulated, heard or kept (a practice race,
// left without a result). The picture is drawn through the camera being edited, HUD and mirror
// included, with the editor over it; Save writes the camera to config.ini.
// (Race screen code map: docs/dev/RACE.md.)

#include "app/screen_race_impl.h"

namespace gt3r::race_screen {

namespace {

// Body roll's preview (CameraEditor::rocking): the frozen car rolls this far each way, this often.
constexpr float kRockAngle = 4.0f * 3.14159265f / 180.0f;
constexpr double kRockPeriod = 2.0; // seconds

// q, then turned `a` about its own forward axis (local z).
sim::Quat rolled(const sim::Quat& q, float a) {
    const float c = std::cos(a * 0.5f), s = std::sin(a * 0.5f); // r = (c, 0, 0, s)
    return {q.w * c - q.z * s, q.x * c + q.y * s, q.y * c - q.x * s, q.z * c + q.w * s};
}

} // namespace

// Reset's places, by anchor: following the car, the chase view; fixed to it, over the roof;
// the hood's centred seat at 55 degrees, half its body roll; the roof's seat aimed as the
// fixed anchor's roof view; the driver's seat, the in-car view.
CustomCamera RaceScreen::editor_default(CustomCamera::Mount m) const {
    const CameraRig& rig = editor_player_ == 1 ? camera2_ : camera_;
    const sim::VehicleSetup setup = editor_setup();
    CustomCamera c;
    switch (m) {
    case CustomCamera::Mount::Body: c = rig.preset(CameraMode::Roof, setup); break;
    case CustomCamera::Mount::Hood:
        c.offset = {};
        c.fov = 55;
        c.body_roll = 0.5f;
        break;
    case CustomCamera::Mount::Roof: { // 0.9 m down at 10 m, as CameraMode::Roof
        const CustomCamera roof = rig.preset(CameraMode::Roof, setup);
        c.offset = {};
        c.pitch = roof.pitch, c.fov = roof.fov;
        break;
    }
    case CustomCamera::Mount::Incar: c = rig.preset(CameraMode::Bumper, setup); break;
    case CustomCamera::Mount::Follow:
    default: c = rig.preset(CameraMode::Chase, setup); break;
    }
    c.mount = m;
    return c;
}

sim::VehicleSetup RaceScreen::editor_setup() const {
    if (editor_player_ == 1 && field_ && field_->has_second()) return field_->second_setup();
    return vehicle_ ? vehicle_->setup() : sim::VehicleSetup{};
}

RaceScreen::RaceScreen(MenuLaunch l, CustomCamera edit, bool is_new) : RaceScreen(std::move(l)) {
    editor_ = std::make_unique<CameraEditor>(std::move(edit), is_new, [this](CustomCamera::Mount m) { return editor_default(m); });
    preset_.autodrive = true; // (the computer drives to the moment shown)
    preset_.music = preset_.ghost = false;
    preset_.hud = true;
    preset_.warp = 0;
}

void RaceScreen::start_camera_editor(App& app) {
    // The moment: kEditorSceneTime past the start signal (after a standing start's hold).
    const double hold = field_ ? std::max(0.0, -field_->race_time()) : std::max(0.0, tt_hold_);
    warp(app, hold + kEditorSceneTime);
    render_state_ = prev_ = editor_still_ = vehicle_->state();
    camera_.set_intro(false, 1.0f);
    camera_.set_look_back(false);
    camera_.set_look(0, 0);
    editor_->begin();
    apply_editor_camera();
    bind_camera_car(camera_, camera_car_, car_visual_.get());
    camera_.snap(render_state_);
    camera_.update(render_state_, vehicle_->setup(), PadState{}, 1.0 / 60.0);
    silence(app);
    LOG_INFO("Camera editor: %s, the race at %.1f s", editor_->camera().name.c_str(), field_ ? field_->race_time() : race_time_);
}

void RaceScreen::apply_editor_camera() {
    const CustomCamera& c = editor_->camera();
    CameraRig& rig = editor_player_ == 1 ? camera2_ : camera_;
    rig.set_custom_cameras({c});
    rig.set_custom_id(c.id);
    if (rig.mode() != CameraMode::Custom) rig.set_mode(CameraMode::Custom);
}

// --- over the player's own paused race (Gran Turismo 3: Sport's pause menu, "Customise camera") ---------------------

bool RaceScreen::race_editor_allowed() const {
    return sport_pause() && live_view() && !online_ && !logger_mode_ && !race_preview_ && !demo_ && !attract_ && !editor_ && !photo_;
}

// The paused moment seen through the camera being made: one of the player's saved ones when it is their view, else a new
// one. Nothing of the race moves.
void RaceScreen::open_race_editor(App& app, int player) {
    if (!race_editor_allowed()) return;
#if GT3R_XR
    if (vr_stereo(app, false)) {
        toast("Cameras cannot be edited in VR");
        return;
    }
#endif
    editor_player_ = player == 1 && field_ && field_->has_second() ? 1 : 0;
    CameraRig& rig = editor_player_ == 1 ? camera2_ : camera_;
    editor_view_ = {rig.mode(), rig.mirror(), rig.custom_id()};
    std::vector<CustomCamera> cams = load_custom_cameras(app.config());
    int at = -1;
    if (rig.mode() == CameraMode::Custom)
        for (int i = 0; i < int(cams.size()); ++i)
            if (cams[size_t(i)].id == rig.custom_id()) at = i;
    CustomCamera fresh;
    if (int(cams.size()) < CustomCamera::kMaxCameras) fresh.id = new_custom_camera_id(cams), fresh.name = new_custom_camera_name(cams);
    editor_ = std::make_unique<CameraEditor>(fresh, true, [this](CustomCamera::Mount m) { return editor_default(m); });
    editor_->open_in_race(std::move(cams), fresh, at, split_race_ ? "Player " + std::to_string(editor_player_ + 1) + " \xc2\xb7 Race paused"
                                                      : field_    ? "Race paused"
                                                                  : "Session paused");
    editor_still_ = editor_player_ == 1 ? render_state2_ : render_state_;
    editor_menu_ = {};
    editor_menu_.suppress(); // (the press that opened it)
    rock_time_ = 0;
    menu_pointer_.clear();
    rig.set_look_back(false), rig.set_look(0, 0);
    apply_editor_camera();
    update_editor_view(1.0 / 60.0, true);
    LOG_INFO("Camera editor: player %d, over the paused race", editor_player_ + 1);
}

// Back to the pause menu: on the camera made (`use`), or on the view the player had.
void RaceScreen::close_race_editor(App& app, bool use) {
    CameraRig& rig = editor_player_ == 1 ? camera2_ : camera_;
    LastView view = editor_view_;
    if (use) {
        std::vector<CustomCamera> cams = editor_->edited();
        const CustomCamera& c = editor_->camera();
        for (CustomCamera& k : cams)
            if (k.id == c.id) k.enabled = true; // (it is used now: in change view's turn as well)
        save_custom_cameras(app.config(), cams);
        app.save_config();
        view = {CameraMode::Custom, editor_view_.mirror, c.id};
        LOG_INFO("Camera editor: saved and using %s (player %d)", c.name.c_str(), editor_player_ + 1);
        toast(c.name + " saved");
    }
    std::vector<CustomCamera> cams = load_custom_cameras(app.config());
    std::erase_if(cams, [](const CustomCamera& c) { return !c.enabled; });
    camera_.set_custom_cameras(cams);
    camera2_.set_custom_cameras(std::move(cams));
    rig.set_view(view.mode, view.mirror, view.custom);
    if (use) {
        if (editor_player_ == 0) drive_camera_ = rig.mode();
        g_last_view[editor_player_] = view;
    }
    (editor_player_ == 1 ? render_state2_ : render_state_) = editor_still_;
    update_editor_view(1.0 / 60.0, true);
    editor_.reset();
    editor_player_ = 0;
    menu_pointer_.clear();
}

// The edited camera's picture of the still car.
void RaceScreen::update_editor_view(double dt, bool snap) {
    const bool second = editor_player_ == 1;
    CameraRig& rig = second ? camera2_ : camera_;
    const sim::VehicleState& car = second ? render_state2_ : render_state_;
    rig.set_track_distance(track_->distance_of(car.position));
    rig.set_lap(second ? field_->second_laps().laps : lap_count());
    if (second) bind_camera_car(camera2_, camera2_car_, car2_visual_ ? car2_visual_.get() : car_visual_.get());
    else bind_camera_car(camera_, camera_car_, car_visual_.get());
    if (snap) rig.snap(car);
    rig.update(car, editor_setup(), PadState{}, dt);
}

void RaceScreen::update_camera_editor(App& app, double dt) {
    const bool live = editor_->in_race();
    PadState pad = app.input().menu_pad();
    if (editor_player_ == 1) { // (player 2's own pad as well as the menus')
        const PadState& two = app.input().pad(1);
        pad.buttons |= two.buttons;
        for (size_t i = 0; i < pad.axes.size(); ++i)
            if (std::abs(int(two.axes[i]) - int(PadState{}.axes[i])) > std::abs(int(pad.axes[i]) - int(PadState{}.axes[i]))) pad.axes[i] = two.axes[i];
    }
    if (live) editor_menu_.update(pad, dt);
    const CameraEditor::Result done = editor_->update(live ? editor_menu_ : app.menu(), pad, editor_scene(), dt);
    if (live && done != CameraEditor::Result::None) {
        close_race_editor(app, done == CameraEditor::Result::Save);
        return;
    }
    switch (done) {
    case CameraEditor::Result::Save: {
        std::vector<CustomCamera> cams = load_custom_cameras(app.config());
        const CustomCamera& c = editor_->camera();
        auto it = std::find_if(cams.begin(), cams.end(), [&](const CustomCamera& k) { return k.id == c.id; });
        if (it != cams.end()) *it = c;
        else cams.push_back(c);
        save_custom_cameras(app.config(), cams);
        app.save_config();
        LOG_INFO("Camera editor: saved %s", c.name.c_str());
        app.pop();
        return;
    }
    case CameraEditor::Result::Cancel: app.pop(); return;
    case CameraEditor::Result::None: break;
    }
    // The frozen race through the camera as it is now; while Body roll is being set, the car rocks
    // gently side to side so the setting's effect shows (the editor's picture only).
    rock_time_ = editor_->rocking() ? rock_time_ + dt : 0.0;
    sim::VehicleState& car = editor_player_ == 1 ? render_state2_ : render_state_;
    car = editor_still_;
    if (rock_time_ > 0)
        car.orientation = rolled(editor_still_.orientation, kRockAngle * float(std::sin(rock_time_ * 2 * 3.14159265 / kRockPeriod)));
    apply_editor_camera();
    update_editor_view(dt, false);
}

CameraEditor::Scene RaceScreen::editor_scene() const {
    CameraEditor::Scene s;
    const SDL_FRect& f = editor_player_ == 1 ? frame_rect2_ : frame_rect_;
    const CameraRig& rig = editor_player_ == 1 ? camera2_ : camera_;
    s.frame = {f.x, f.y, f.w, f.h};
    const SDL_FRect m = mirror_rect(f, split_race_, &editor_->camera());
    s.mirror = {m.x, m.y, m.w, m.h};
    // The car's middle: 0.4 of its height over the body origin, from the driver's eye; the road under
    // the car at the ride height below the body origin, the eye 0.15 m above it at least.
    const sim::VehicleSetup setup = editor_setup();
    const float h = vehicle_ ? setup.height : 1.3f, q = setup.wheels[0].ride_height > 0 ? setup.wheels[0].ride_height : 0.13f;
    s.pivot = render::Vec3{0, h * 0.4f, 0} - rig.driver_eye();
    s.min_y = 0.15f - q - rig.driver_eye().y;
    return s;
}

void RaceScreen::remember_editor_scene(App& app) const {
    IniDocument& cfg = app.config();
    const std::string paint = std::to_string(preset_.paint);
    if (cfg.get("cameras", "preview_course") == preset_.course && cfg.get("cameras", "preview_car") == preset_.car &&
        cfg.get("cameras", "preview_paint") == paint)
        return;
    cfg.set("cameras", "preview_course", preset_.course);
    cfg.set("cameras", "preview_car", preset_.car);
    cfg.set("cameras", "preview_paint", paint);
    app.save_config();
}

} // namespace gt3r::race_screen

namespace gt3r {

std::unique_ptr<Screen> make_camera_editor_screen(App& app, race::CustomCamera camera, bool is_new) {
    const IniDocument& cfg = app.config();
    menu::flow::GameRequest rq;
    rq.kind = menu::flow::GameRequest::Kind::StartRace;
    rq.mode = "single_race";
    rq.page = "camera_editor";
    rq.practice = true; // (nothing goes into the GT Mode save)
    rq.difficulty = 1;
    rq.course = cfg.get("cameras", "preview_course").value_or("trialmt");
    rq.car = cfg.get("cameras", "preview_car").value_or("");
    rq.car_color = std::max(0, std::atoi(cfg.get("cameras", "preview_paint").value_or("0").c_str()));
    return std::make_unique<race_screen::RaceScreen>(race_screen::MenuLaunch{rq}, std::move(camera), is_new);
}

} // namespace gt3r
