#pragma once
// The home menu's background scene (Race Edition, Phase 6.2): a race frozen at one moment (screen_race_scene.cpp),
// its course's animations running on (flashing arrows, flags, screens).
//
// Live: the race screen hosted behind the menu, drawn every frame. Recorded (the default): the same scene stepped
// through exactly one cycle of the course's animations (race::ClutAnimations::periods), a frame each 1/60 s or so,
// so the frame after the last is the first again, and read back a frame a step; saved in the save folder
// (menu_scenes/<name>-<shape>: the first frame whole, and a strip of the rectangle any frame changes, one cell a frame).
// From then on the menu plays the strip over the still and the 3D scene is not loaded at all. Recorded again when
// the window's shape or the scene's keys change.

#include "app/app.h"

#include <SDL3/SDL.h>

#include <future>
#include <memory>
#include <optional>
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
    // Covering (0, 0, w, h) in the window's shape, cropped; false while there is nothing to show yet. `alpha`: the
    // recording's weight over what is drawn already (a crossfade; the live scene is drawn whole).
    bool draw(App& app, Ui& ui, float alpha = 1);
    bool recording() const { return state_ == State::Recording; }
    bool playing() const { return state_ == State::Playing; }
    // Something to show that needs no more loading: the recording plays, or the live scene runs.
    bool ready() const { return state_ == State::Playing || (state_ == State::Live && host_ && host_->ready()); }
    // Another screen covers the menu: the live scene unloaded (loaded again when the menu updates next).
    void release(App& app);

private:
    friend class HomeScenes;
    enum class State { Idle, Loading, Starting, Recording, Playing, Live };
    struct Loop {
        int w = 0, h = 0;                  // the picture
        int bx = 0, by = 0, bw = 0, bh = 0; // the rectangle the frames change (bw 0: none)
        int frames = 1;
        double step = 1.0 / 60;            // seconds a frame
        std::vector<u32> base;             // w x h
        std::vector<u32> strip;            // cw() x (ch() * frames), the frames' rectangles top to bottom
        int shrink = 1;                    // the cells' pixels are shrink x shrink of the picture's (long loops)
        int cw() const { return (bw + shrink - 1) / shrink; }
        int ch() const { return (bh + shrink - 1) / shrink; }
    };
    std::string dir(App& app) const;
    std::string stem(App& app, float aspect) const;
    void adopt_old(App& app) const;
    // The saved recording read and decoded on another thread (its files are large: the menu keeps moving):
    // false when nothing is saved for these keys and this window shape; loading_ gives it (or nothing).
    bool load(App& app, float aspect);
    std::future<std::optional<Loop>> loading_;
    void save(App& app);
    std::future<void> saving_; // (written on another thread)
    void start_host(App& app);
    void stop_host(App& app);
    void begin_attempt();
    void record_frame(App& app);
    void finish_recording(App& app);
    void done_recording(App& app); // loop_ made: saved, played
    // No candidate loops cleanly: the scene's own cycle, found by watching it (search_frame: the frame most like the
    // first, up to kSearch s, and every pixel that changes), then recorded straight into its cells (direct_frame).
    void begin_search();
    void search_frame(App& app, std::vector<u32>& px, int w, int h);
    void direct_frame(App& app, std::vector<u32>& px, int w, int h);
    bool searched_ = false, searching_ = false, direct_ = false;
    int search_n_ = 0, search_best_n_ = 0;
    long search_best_ = 0;
    std::vector<u8> mask_; // pixels that change (the search's)
    bool hold_step_ = false; // (rewound: the next update draws the marked moment, no step)
    Loop pending_;         // the direct recording's loop as it fills
    int direct_n_ = 0, direct_j_ = 0, direct_keep_ = 0;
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

// The home menu's scenes in turn: each shown kHold seconds, the next crossfading in over the last kFade of them.
// Recorded: each plays as soon as it is loaded (or recorded), the first first; the others load or record one at a
// time behind the ones that play (one race loaded at once) and join the turns when ready. Live: the scene in view runs live and the turns stop (another course would take a moment to
// load); back on Recorded they go on.
class HomeScenes {
public:
    static constexpr double kHold = 12.0, kFade = 1.5;
    // (name, keys) per scene (HomeScene's). (GT3R_HOME_SCENE: tests, one scene of those keys.)
    explicit HomeScenes(const std::vector<std::pair<std::string, std::string>>& scenes);
    // `playing_only`: the recorded ones that play go on and turn, nothing loads or records (behind another page).
    void update(App& app, double dt, HomeScene::Mode mode, float aspect, bool playing_only = false);
    bool draw(App& app, Ui& ui);
    void release(App& app);
    // All recorded and loaded (Recorded), or the live scene running (Live): the start screen may go on.
    bool ready() const;
    // The scene in view (index in the list, -1 for none yet), and the one crossfading in over it with its share.
    struct Shown {
        int current = -1, next = -1;
        float fade = 0; // (smoothstep: the picture's)
    };
    Shown shown() const;

private:
    std::vector<std::unique_ptr<HomeScene>> scenes_;
    size_t current_ = 0;
    int busy_ = -1;     // the scene recording (or loading to), else -1
    double shown_ = 0;  // seconds the current scene has been shown
    int next_playing(size_t from) const; // the next that plays after `from`, else -1
};

} // namespace gt3r
