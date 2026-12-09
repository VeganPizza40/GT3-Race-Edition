// The free camera for framing a home menu scene by hand (DebugPreset::scene_edit; tools/scene-cam.sh launches it).
// The scene stands frozen as in the menu (screen_race_scene.cpp); keys and the mouse move the camera fixed to the car,
// its lens and the car itself, and Enter saves the scene's keys (save folder scene-cam.txt, and the clipboard) for the
// menu's scene list (screen_sport_home.cpp).
//
//   W A S D      move (along the view, level)      R / F         up / down
//   arrows, drag look                              Q / E         tilt (roll)
//   Z / X, wheel zoom in / out (field of view)     [ / ]         focus nearer / farther   0  focus on the car
//   , / .        more / less blur (f-number)      B             blur on / off
//   I / K        car along the lap                J / L         car left / right          U / O  turn the car
//   Shift        faster                           Alt           slower
//   Enter        save                             H             hide this readout

#include "app/screen_race_impl.h"

#include "base/file.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <sstream>

namespace gt3r::race_screen {

namespace {
constexpr float kDeg = 3.14159265f / 180;

std::string fmt(float v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.2f", double(v));
    std::string s = b;
    while (s.find('.') != std::string::npos && (s.back() == '0' || s.back() == '.')) {
        const bool dot = s.back() == '.';
        s.pop_back();
        if (dot) break;
    }
    return s == "-0" ? "0" : s;
}
} // namespace

bool RaceScreen::scene_edit_event(const SDL_Event& e) {
    float* v = scene_cam_v_;
    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION:
        if (e.motion.state & SDL_BUTTON_LMASK) {
            const float k = 0.12f * std::clamp(v[5] / 55.0f, 0.2f, 1.5f); // (slower zoomed in)
            v[3] += e.motion.xrel * k, v[4] -= e.motion.yrel * k;
            v[4] = std::clamp(v[4], -89.0f, 89.0f);
            apply_scene_camera();
        }
        return true;
    case SDL_EVENT_MOUSE_WHEEL:
        v[5] = std::clamp(v[5] - e.wheel.y * 1.0f, CustomCamera::kMinFov, CustomCamera::kMaxFov);
        apply_scene_camera();
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: return true;
    default: return false;
    }
}

void RaceScreen::update_scene_edit(App& app, double dt_d) {
    const float dt = std::min(float(dt_d), 0.1f);
    int count = 0;
    const bool* ks = SDL_GetKeyboardState(&count);
    if (!ks) return;
    // Tests: GT3R_SCENE_EDIT_HOLD=<SDL key names, comma-separated> held throughout.
    static std::vector<bool> test_keys;
    if (const char* hold = std::getenv("GT3R_SCENE_EDIT_HOLD")) {
        test_keys.assign(size_t(count), false);
        std::stringstream in(hold);
        std::string name;
        while (std::getline(in, name, ','))
            if (const SDL_Scancode c = SDL_GetScancodeFromName(name.c_str()); c != SDL_SCANCODE_UNKNOWN && int(c) < count)
                test_keys[size_t(c)] = true;
        ks = nullptr;
    }
    auto key = [&](int c) { return ks ? ks[c] : bool(test_keys[size_t(c)]); };
    if (int(scene_keys_prev_.size()) != count) scene_keys_prev_.assign(size_t(count), !std::getenv("GT3R_SCENE_EDIT_HOLD"));
    auto held = [&](SDL_Scancode c) { return int(c) < count && key(int(c)); };
    auto pressed = [&](SDL_Scancode c) { return held(c) && !scene_keys_prev_[size_t(c)]; };
    const float speed = held(SDL_SCANCODE_LSHIFT) || held(SDL_SCANCODE_RSHIFT) ? 5.0f
                        : held(SDL_SCANCODE_LALT) || held(SDL_SCANCODE_RALT)   ? 0.2f
                                                                               : 1.0f;
    auto axis = [&](SDL_Scancode minus, SDL_Scancode plus) { return float(held(plus)) - float(held(minus)); };

    float* v = scene_cam_v_;
    bool cam = false, car = false;
    // Move: along the view, level (the car's frame: x right, z back; yaw turns right), and up / down.
    const float fwd = axis(SDL_SCANCODE_S, SDL_SCANCODE_W), side = axis(SDL_SCANCODE_A, SDL_SCANCODE_D),
                up = axis(SDL_SCANCODE_F, SDL_SCANCODE_R);
    if (fwd != 0 || side != 0 || up != 0) {
        const float m = 1.5f * speed * dt, y = v[3] * kDeg;
        v[0] += (fwd * std::sin(y) + side * std::cos(y)) * m;
        v[2] += (-fwd * std::cos(y) + side * std::sin(y)) * m;
        v[1] += up * m;
        cam = true;
    }
    const float zoom = std::clamp(v[5] / 55.0f, 0.2f, 1.5f);
    if (const float a = axis(SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT); a != 0) v[3] += a * 30 * speed * zoom * dt, cam = true;
    if (const float a = axis(SDL_SCANCODE_DOWN, SDL_SCANCODE_UP); a != 0)
        v[4] = std::clamp(v[4] + a * 30 * speed * zoom * dt, -89.0f, 89.0f), cam = true;
    if (const float a = axis(SDL_SCANCODE_Q, SDL_SCANCODE_E); a != 0) v[6] += a * 10 * speed * dt, cam = true;
    if (const float a = axis(SDL_SCANCODE_Z, SDL_SCANCODE_X); a != 0)
        v[5] = std::clamp(v[5] + a * 10 * speed * dt, CustomCamera::kMinFov, CustomCamera::kMaxFov), cam = true;
    if (v[3] > 180) v[3] -= 360;
    if (v[3] < -180) v[3] += 360;
    if (cam) apply_scene_camera();

    // The lens: focus (metres from the camera; 0 on the car) and aperture.
    if (const float a = axis(SDL_SCANCODE_LEFTBRACKET, SDL_SCANCODE_RIGHTBRACKET); a != 0) {
        if (preset_.scene_focus <= 0) {
            const render::Vec3 eye = camera_.eye();
            const float dx = render_state_.position.x - eye.x, dy = render_state_.position.y - eye.y,
                        dz = render_state_.position.z - eye.z;
            preset_.scene_focus = std::max(std::sqrt(dx * dx + dy * dy + dz * dz), 0.3f);
        }
        preset_.scene_focus = std::clamp(preset_.scene_focus * std::exp(a * 0.8f * speed * dt), 0.3f, 500.0f);
    }
    if (pressed(SDL_SCANCODE_0)) preset_.scene_focus = 0;
    if (const float a = axis(SDL_SCANCODE_COMMA, SDL_SCANCODE_PERIOD); a != 0 && preset_.scene_f > 0)
        preset_.scene_f = std::clamp(preset_.scene_f * std::exp(a * 0.8f * speed * dt), 0.5f, 32.0f);
    if (pressed(SDL_SCANCODE_B)) {
        if (preset_.scene_f > 0) scene_last_f_ = preset_.scene_f, preset_.scene_f = 0;
        else preset_.scene_f = scene_last_f_ > 0 ? scene_last_f_ : 2.8f;
    }

    // The car: along the lap, across it, turned.
    float* p = scene_pos_v_;
    if (const float a = axis(SDL_SCANCODE_K, SDL_SCANCODE_I); a != 0) p[0] += a * 4 * speed * dt, car = true;
    if (const float a = axis(SDL_SCANCODE_L, SDL_SCANCODE_J); a != 0) p[1] += a * 1.5f * speed * dt, car = true;
    if (const float a = axis(SDL_SCANCODE_O, SDL_SCANCODE_U); a != 0) p[2] += a * 30 * speed * dt, car = true;
    if (car) {
        if (p[2] > 180) p[2] -= 360;
        if (p[2] < -180) p[2] += 360;
        if (const track::Track* t = track_->runtime()) {
            const float len = t->length();
            if (len > 0) p[0] = std::fmod(std::fmod(p[0], len) + len, len);
        }
        scene_placed_ = true;
        place_scene_car();
        render_state_ = scene_still_;
        camera_.snap(render_state_);
    }

    if (pressed(SDL_SCANCODE_H)) scene_readout_ = !scene_readout_;
    if (pressed(SDL_SCANCODE_RETURN) || pressed(SDL_SCANCODE_KP_ENTER)) {
        const std::string keys = scene_keys();
        const std::string dir = app.save_folder();
        bool ok = write_host_file(dir + "/scene-cam.txt", ByteSpan(reinterpret_cast<const u8*>(keys.data()), keys.size()));
        // (and every save kept, newest last)
        std::string history;
        if (const auto old = read_host_file(dir + "/scene-cam-history.txt")) history.assign(old->begin(), old->end());
        char when[32];
        const std::time_t now = std::time(nullptr);
        std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", std::localtime(&now));
        history += std::string(when) + "  " + keys + "\n";
        ok = write_host_file(dir + "/scene-cam-history.txt",
                             ByteSpan(reinterpret_cast<const u8*>(history.data()), history.size())) && ok;
        SDL_SetClipboardText(keys.c_str());
        LOG_INFO("Scene camera saved: %s", keys.c_str());
        scene_note_ = ok ? "Saved (and copied)" : "Could not save; copied to the clipboard";
        scene_note_t_ = 2.5f;
    }
    scene_note_t_ = std::max(0.0f, scene_note_t_ - dt);
    for (int i = 0; i < count; ++i) scene_keys_prev_[size_t(i)] = key(i);
}

// The scene's keys as launched (GT3R_RACE), its camera, lens and car's place as they are now.
std::string RaceScreen::scene_keys() const {
    const float* v = scene_cam_v_;
    const float* p = scene_pos_v_;
    std::vector<std::pair<std::string, std::string>> out;
    if (const char* env = std::getenv("GT3R_RACE")) {
        std::stringstream in(env);
        std::string item;
        while (std::getline(in, item, ',')) {
            const size_t eq = item.find('=');
            const std::string k = item.substr(0, eq);
            if (k.empty() || k == "scene_edit" || k == "scene_cam" || k == "scene_pos" || k == "scene_f" ||
                k == "scene_focus")
                continue;
            out.emplace_back(k, eq == std::string::npos ? "" : item.substr(eq + 1));
        }
    }
    if (scene_placed_) out.emplace_back("scene_pos", fmt(p[0]) + ":" + fmt(p[1]) + ":" + fmt(p[2]));
    out.emplace_back("scene_f", fmt(preset_.scene_f));
    if (preset_.scene_focus > 0) out.emplace_back("scene_focus", fmt(preset_.scene_focus));
    out.emplace_back("scene_cam", fmt(v[0]) + ":" + fmt(v[1]) + ":" + fmt(v[2]) + ":" + fmt(v[3]) + ":" + fmt(v[4]) + ":" +
                                      fmt(v[5]) + ":" + fmt(v[6]));
    std::string s;
    for (const auto& [k, val] : out) s += (s.empty() ? "" : ",") + k + (val.empty() ? "" : "=" + val);
    return s;
}

void RaceScreen::render_scene_edit(Ui& ui) {
    if (scene_note_t_ > 0) {
        const float w = std::ceil(Ui::text_width(scene_note_)) + 16;
        ui.fill(ui.width() / 2 - w / 2, 20, w, 18, Color{0, 0, 0, 190});
        ui.text(ui.width() / 2 - w / 2 + 8, 25, scene_note_, colors::kText);
    }
    if (!scene_readout_) return;
    const float* v = scene_cam_v_;
    const float* p = scene_pos_v_;
    char l1[160], l2[160], l3[160];
    std::snprintf(l1, sizeof l1, "FREE CAM   car %.1f m along, %.1f m left, turned %.0f", double(p[0]), double(p[1]),
                  double(p[2]));
    std::snprintf(l2, sizeof l2, "camera %.2f %.2f %.2f   yaw %.1f  pitch %.1f  tilt %.1f  fov %.1f", double(v[0]),
                  double(v[1]), double(v[2]), double(v[3]), double(v[4]), double(v[6]), double(v[5]));
    if (preset_.scene_f <= 0) std::snprintf(l3, sizeof l3, "blur off");
    else if (preset_.scene_focus > 0)
        std::snprintf(l3, sizeof l3, "blur f/%.1f   focus %.2f m", double(preset_.scene_f), double(preset_.scene_focus));
    else std::snprintf(l3, sizeof l3, "blur f/%.1f   focus on the car", double(preset_.scene_f));
    const char* help[] = {
        "WASD move  R/F up/down  arrows or drag: look  Q/E tilt  Z/X or wheel: zoom",
        "[ ] focus  0 focus on car  , . blur  B blur on/off  IJKL move car  U/O turn car",
        "Shift fast  Alt slow  Enter save  H hide",
    };
    const float x = 8, y0 = ui.height() - 8 - 6 * 11;
    ui.fill(x - 4, y0 - 4, 430, 6 * 11 + 6, Color{0, 0, 0, 160});
    ui.text(x, y0, l1, colors::kText);
    ui.text(x, y0 + 11, l2, colors::kText);
    ui.text(x, y0 + 22, l3, colors::kText);
    for (int i = 0; i < 3; ++i) ui.text(x, y0 + 33 + 11 * i, help[i], colors::kDim);
}

} // namespace gt3r::race_screen
