#pragma once
// The home menu's background scene (Race Edition, Phase 6.2): a race frozen at one moment (screen_race_scene.cpp),
// its course's animations running on (flashing arrows, flags, screens).
//
// Live: the race screen hosted behind the menu, drawn every frame. Recorded (the default): the same scene stepped
// through exactly one cycle of the course's animations (race::ClutAnimations::periods), a frame each 1/60 s or so,
// so the frame after the last is the first again, and read back a frame a step; saved in the save folder
// (menu_scenes/<name>: the first frame whole, and a strip of the rectangle any frame changes, one cell a frame).
// From then on the menu plays the strip over the still and the 3D scene is not loaded at all. Recorded again when
// the window's shape or the scene's keys change.

#include "app/app.h"

#include <SDL3/SDL.h>

#include <memory>
#include <string>
#include <vector>

namespace gt3r {

class Ui;

class HomeScene {
public:
    enum class Mode { Recorded, Live };
    // `name`: its files' name in menu_scenes; `keys`: the race screen's (GT3R_RACE's form, with scene=1).
    // (GT3R_HOME_SCENE=<keys>: tests, another scene's keys.)
    HomeScene(std::string name, std::string keys) : name_(std::move(name)), keys_(std::move(keys)) {
        if (const char* k = SDL_getenv("GT3R_HOME_SCENE")) keys_ = k;
    }
    ~HomeScene();
    HomeScene(const HomeScene&) = delete;
    HomeScene& operator=(const HomeScene&) = delete;

    void update(App& app, double dt, Mode mode, float aspect);
    // Covering (0, 0, w, h) in the window's shape, cropped; false while there is nothing to show yet.
    bool draw(App& app, Ui& ui);
    bool recording() const { return state_ == State::Recording; }
    // Another screen covers the menu: the live scene unloaded (loaded again when the menu updates next).
    void release(App& app);

private:
    enum class State { Idle, Starting, Recording, Playing, Live };
    struct Loop {
        int w = 0, h = 0;                  // the picture
        int bx = 0, by = 0, bw = 0, bh = 0; // the rectangle the frames change (bw 0: none)
        int frames = 1;
        double step = 1.0 / 60;            // seconds a frame
        std::vector<u32> base;             // w x h
        std::vector<u32> strip;            // bw x (bh * frames), the frames' rectangles top to bottom
    };
    std::string dir(App& app) const;
    bool load(App& app, float aspect);
    void save(App& app) const;
    void start_host(App& app);
    void stop_host(App& app);
    void begin_attempt();
    void record_frame(App& app);
    void finish_recording(App& app);
    void free_textures();

    std::string name_, keys_;
    State state_ = State::Idle;
    Mode mode_ = Mode::Recorded;
    float aspect_ = 0;
    std::unique_ptr<HostedScene> host_;
    int warm_ = 0; // steps left before recording (the camera settles)
    int frames_ = 1;          // the recording's frames
    double step_ = 1.0 / 60;  // and the seconds between them
    // Recording: the first frame, and each later one's changed rectangle (x, y, w, h, then its pixels).
    std::vector<u32> first_;
    int fw_ = 0, fh_ = 0;
    struct Crop {
        int x = 0, y = 0, w = 0, h = 0;
        std::vector<u32> px;
    };
    std::vector<Crop> crops_;
    // The cycles to try, and the attempt whose seam changed the least so far.
    std::vector<double> candidates_;
    size_t next_candidate_ = 0;
    struct Attempt {
        std::vector<u32> first;
        std::vector<Crop> crops;
        int w = 0, h = 0, frames = 0;
        double step = 0;
        long seam = 0;
    };
    Attempt best_;
    Loop loop_;
    double clock_ = 0;
    SDL_Texture* base_tex_ = nullptr;
    SDL_Texture* cell_tex_ = nullptr;
    int cell_shown_ = -1;
    bool held_scale_ = false;
};

} // namespace gt3r
