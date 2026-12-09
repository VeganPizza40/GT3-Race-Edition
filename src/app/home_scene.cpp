// The home menu's background scene: live, or recorded once into a loop and played back (home_scene.h).

#include "app/home_scene.h"

#include "app/ui.h"
#include "base/file.h"
#include "base/log.h"
#include "formats/png_reader.h"
#include "formats/png_writer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace gt3r {

namespace {
constexpr double kStep = 1.0 / 60.0; // the recording's steps (the game's 60 Hz), and the playback's frames
constexpr int kWarmSteps = 30;       // steps before the recording starts
constexpr double kMaxLoop = 3.0;    // the longest loop tried (s): longer ones hold too many frames
constexpr int kMaxWidth = 2600;      // wider pictures are halved (a 200% render scale: no sharper behind the menu)
constexpr int kTolerance = 12;       // a channel's change that counts (below it: noise)
constexpr int kPad = 2;              // pixels around the changed rectangle (no seam where it is scaled)

// `px` (w x h) halved each way (2 x 2 averages) until it is at most kMaxWidth wide.
void fit_width(std::vector<u32>& px, int& w, int& h) {
    while (w > kMaxWidth && h >= 2) {
        const int nw = w / 2, nh = h / 2;
        std::vector<u32> out(size_t(nw) * size_t(nh));
        for (int y = 0; y < nh; ++y)
            for (int x = 0; x < nw; ++x) {
                const u32* a = &px[size_t(2 * y) * size_t(w) + size_t(2 * x)];
                const u32* b = a + w;
                u32 o = 0;
                for (int sh = 0; sh < 32; sh += 8)
                    o |= (((a[0] >> sh & 0xFF) + (a[1] >> sh & 0xFF) + (b[0] >> sh & 0xFF) + (b[1] >> sh & 0xFF) + 2) / 4) << sh;
                out[size_t(y) * size_t(nw) + size_t(x)] = o;
            }
        px = std::move(out), w = nw, h = nh;
    }
}

bool differs(u32 a, u32 b) {
    for (int s = 0; s < 24; s += 8)
        if (std::abs(int((a >> s) & 0xFF) - int((b >> s) & 0xFF)) > kTolerance) return true;
    return false;
}
} // namespace

HomeScene::~HomeScene() {
    free_textures();
}

void HomeScene::free_textures() {
    if (base_tex_) SDL_DestroyTexture(base_tex_);
    if (cell_tex_) SDL_DestroyTexture(cell_tex_);
    base_tex_ = cell_tex_ = nullptr;
    cell_shown_ = -1;
}

std::string HomeScene::dir(App& app) const {
    return app.save_folder() + "/menu_scenes";
}

void HomeScene::start_host(App& app) {
    if (!host_) {
        LOG_INFO("Home scene %s: loading the scene", name_.c_str());
        host_ = make_hosted_scene(keys_);
    }
    (void)app;
    warm_ = kWarmSteps;
    first_.clear(), crops_.clear();
}

void HomeScene::stop_host(App& app) {
    host_.reset();
    if (held_scale_) app.hold_render_scale(false), held_scale_ = false;
}

void HomeScene::release(App& app) {
    if (!host_) return;
    stop_host(app);
    first_.clear(), crops_.clear();
    if (state_ != State::Playing) state_ = State::Idle;
}

void HomeScene::update(App& app, double dt, Mode mode, float aspect) {
    mode_ = mode, aspect_ = aspect;
    if (mode == Mode::Live) {
        if (state_ != State::Live) {
            if (held_scale_) app.hold_render_scale(false), held_scale_ = false;
            start_host(app);
            state_ = State::Live;
        }
        host_->update(app, dt);
        return;
    }
    // Recorded.
    if (state_ == State::Live || state_ == State::Idle) {
        const bool have = loop_.w > 0 && std::abs(float(loop_.w) / float(loop_.h) - aspect) < 0.01f;
        if (have) {
            stop_host(app);
            state_ = State::Playing, clock_ = 0;
        } else if (load(app, aspect)) {
            state_ = State::Loading;
        } else {
            start_host(app);
            state_ = State::Starting;
        }
    }
    switch (state_) {
    case State::Loading:
        if (loading_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) break;
        if (std::optional<Loop> l = loading_.get(); l && std::abs(float(l->w) / float(l->h) - aspect) < 0.01f) {
            loop_ = std::move(*l);
            free_textures();
            LOG_INFO("Home scene %s: playing the recording (%dx%d, %d frames)", name_.c_str(), loop_.w, loop_.h, loop_.frames);
            stop_host(app);
            state_ = State::Playing, clock_ = 0;
        } else {
            start_host(app);
            state_ = State::Starting;
        }
        break;
    case State::Playing:
        clock_ += dt;
        if (std::abs(float(loop_.w) / float(loop_.h) - aspect) >= 0.01f) { // another window shape: again
            LOG_INFO("Home scene %s: the window's shape changed, recording again", name_.c_str());
            start_host(app);
            state_ = State::Starting;
        }
        break;
    case State::Starting:
        host_->update(app, kStep);
        if (host_->ready() && --warm_ <= 0) {
            app.hold_render_scale(true), held_scale_ = true; // (the same picture size throughout)
            candidates_.clear();
            for (double c : host_->loop_candidates()) // (within 0.05 s of one already tried: the same seam, near enough)
                if (c <= kMaxLoop && (candidates_.empty() || c - candidates_.back() > 0.05)) candidates_.push_back(c);
            next_candidate_ = 0;
            best_ = Attempt{};
            begin_attempt();
            state_ = State::Recording;
        }
        break;
    case State::Recording:
        record_frame(app); // the picture the last step drew
        if (state_ == State::Recording) host_->update(app, step_);
        break;
    default: break;
    }
}

// The next cycle to try (the course's animations', shortest first), in a whole number of frames near 60 a second, each
// its share of it: when the animations in view have that cycle, the frame after the last is the first again.
void HomeScene::begin_attempt() {
    const double t = next_candidate_ < candidates_.size() ? std::min(candidates_[next_candidate_], kMaxLoop) : 0.0;
    ++next_candidate_;
    frames_ = t > 0 ? std::max(1, int(std::lround(t / kStep))) : 1;
    step_ = t > 0 ? t / frames_ : kStep;
    first_.clear(), crops_.clear();
    LOG_INFO("Home scene %s: recording %d frames of %.4f s (a loop of %.3f s)", name_.c_str(), frames_, step_, t);
}

void HomeScene::record_frame(App& app) {
    std::vector<u32> px;
    int w = 0, h = 0;
    if (!host_->read_picture(px, w, h) || w <= 0 || h <= 0) {
        LOG_WARN("Home scene %s: no picture to read", name_.c_str());
        return;
    }
    fit_width(px, w, h);
    if (first_.empty() || w != fw_ || h != fh_) { // the first frame (or the picture's size changed: from here)
        first_ = std::move(px), fw_ = w, fh_ = h;
        crops_.assign(1, Crop{});
        return;
    }
    // This frame's change from the first: its rectangle and pixels.
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; ++y) {
        const u32* a = &px[size_t(y) * size_t(w)];
        const u32* b = &first_[size_t(y) * size_t(w)];
        for (int x = 0; x < w; ++x)
            if (a[x] != b[x] && differs(a[x], b[x])) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = y;
    }
    Crop c;
    if (x1 >= 0) {
        c.x = x0, c.y = y0, c.w = x1 - x0 + 1, c.h = y1 - y0 + 1;
        c.px.resize(size_t(c.w) * size_t(c.h));
        for (int y = 0; y < c.h; ++y)
            std::copy_n(&px[size_t(y0 + y) * size_t(w) + size_t(x0)], c.w, &c.px[size_t(y) * size_t(c.w)]);
    }
    if (const char* dbg = std::getenv("GT3R_SCENE_DEBUG"); dbg && (crops_.size() == 1 || crops_.size() % 40 == 0))
        write_host_file(std::string(dbg) + "-" + std::to_string(crops_.size()) + ".png", encode_png(u32(w), u32(h), px));
    if (std::getenv("GT3R_SCENE_DEBUG") && crops_.size() % 10 == 0)
        LOG_INFO("Home scene %s: frame %zu changes %dx%d at (%d, %d)", name_.c_str(), crops_.size(), c.w, c.h, c.x, c.y);
    crops_.push_back(std::move(c));
    // The frames, then one more: the seam, the first again when the loop is whole.
    if (int(crops_.size()) <= frames_) return;
    Crop seam = std::move(crops_.back());
    crops_.pop_back();
    const long area = long(seam.w) * long(seam.h);
    LOG_INFO("Home scene %s: the seam of %.3f s changes %dx%d at (%d, %d)", name_.c_str(), frames_ * step_, seam.w, seam.h,
             seam.x, seam.y);
    if (best_.frames == 0 || area < best_.seam)
        best_ = Attempt{std::move(first_), std::move(crops_), fw_, fh_, frames_, step_, area};
    if (area > 0 && next_candidate_ < candidates_.size()) { // a jump: the next cycle
        begin_attempt();
        return;
    }
    if (area > 0) LOG_WARN("Home scene %s: no cycle loops cleanly; the closest (%.3f s) jumps a little", name_.c_str(),
                           best_.frames * best_.step);
    first_ = std::move(best_.first), crops_ = std::move(best_.crops);
    fw_ = best_.w, fh_ = best_.h, frames_ = best_.frames, step_ = best_.step;
    best_ = Attempt{};
    finish_recording(app);
}

void HomeScene::finish_recording(App& app) {
    Loop l;
    l.w = fw_, l.h = fh_;
    l.frames = int(crops_.size());
    l.step = step_;
    int x0 = fw_, y0 = fh_, x1 = -1, y1 = -1;
    for (const Crop& c : crops_)
        if (c.w > 0) x0 = std::min(x0, c.x), y0 = std::min(y0, c.y), x1 = std::max(x1, c.x + c.w - 1), y1 = std::max(y1, c.y + c.h - 1);
    if (x1 >= 0) {
        l.bx = std::max(0, x0 - kPad), l.by = std::max(0, y0 - kPad);
        l.bw = std::min(fw_ - 1, x1 + kPad) - l.bx + 1, l.bh = std::min(fh_ - 1, y1 + kPad) - l.by + 1;
    } else {
        l.frames = 1; // nothing moves: the still alone
    }
    if (l.bw > 0) {
        l.strip.resize(size_t(l.bw) * size_t(l.bh) * size_t(l.frames));
        for (int f = 0; f < l.frames; ++f) {
            u32* cell = &l.strip[size_t(f) * size_t(l.bw) * size_t(l.bh)];
            for (int y = 0; y < l.bh; ++y)
                std::copy_n(&first_[size_t(l.by + y) * size_t(fw_) + size_t(l.bx)], l.bw, &cell[size_t(y) * size_t(l.bw)]);
            const Crop& c = crops_[size_t(f)];
            for (int y = 0; y < c.h; ++y)
                std::copy_n(&c.px[size_t(y) * size_t(c.w)], c.w,
                            &cell[size_t(c.y - l.by + y) * size_t(l.bw) + size_t(c.x - l.bx)]);
        }
    }
    l.base = std::move(first_);
    first_.clear(), crops_.clear();
    loop_ = std::move(l);
    free_textures();
    LOG_INFO("Home scene %s: recorded, %dx%d, %d frames over %dx%d at (%d, %d)", name_.c_str(), loop_.w, loop_.h,
             loop_.frames, loop_.bw, loop_.bh, loop_.bx, loop_.by);
    save(app);
    if (held_scale_) app.hold_render_scale(false), held_scale_ = false;
    if (mode_ == Mode::Recorded) {
        stop_host(app);
        state_ = State::Playing, clock_ = 0;
    } else {
        state_ = State::Live;
    }
}

void HomeScene::save(App& app) {
    const std::string d = dir(app);
    host_make_dir(d);
    const std::string stem = d + "/" + name_;
    std::ostringstream meta;
    meta << keys_ << "\n" << loop_.w << " " << loop_.h << " " << loop_.bx << " " << loop_.by << " " << loop_.bw << " "
         << loop_.bh << " " << loop_.frames << " " << loop_.step << "\n";
    if (saving_.valid()) saving_.wait();
    saving_ = std::async(std::launch::async, [d, stem, name = name_, m = meta.str(), l = loop_] {
        // (the keys file last: a recording counts once all of it is written)
        bool ok = write_host_file(stem + "-base.png", encode_png(u32(l.w), u32(l.h), l.base));
        if (l.bw > 0) ok = ok && write_host_file(stem + "-loop.png", encode_png(u32(l.bw), u32(l.bh * l.frames), l.strip));
        ok = ok && write_host_file(stem + ".txt", ByteSpan(reinterpret_cast<const u8*>(m.data()), m.size()));
        if (!ok) LOG_WARN("Home scene %s: could not save it in %s", name.c_str(), d.c_str());
    });
}

bool HomeScene::load(App& app, float aspect) {
    const std::string stem = dir(app) + "/" + name_;
    const std::optional<Bytes> meta = read_host_file(stem + ".txt");
    if (!meta) return false;
    std::istringstream in(std::string(meta->begin(), meta->end()));
    std::string keys;
    std::getline(in, keys);
    Loop l;
    in >> l.w >> l.h >> l.bx >> l.by >> l.bw >> l.bh >> l.frames >> l.step;
    if (!in || l.step <= 0 || keys != keys_ || l.w <= 0 || l.h <= 0 || l.frames < 1) return false;
    if (std::abs(float(l.w) / float(l.h) - aspect) >= 0.01f) return false; // another window shape
    if (l.w > kMaxWidth) return false; // (recorded before they were halved: again, smaller)
    if (saving_.valid()) saving_.wait();
    loading_ = std::async(std::launch::async, [stem, name = name_, l = std::move(l)]() mutable -> std::optional<Loop> {
    try {
        const std::optional<Bytes> base = read_host_file(stem + "-base.png");
        if (!base) return std::nullopt;
        PngImage b = decode_png(*base);
        if (int(b.width) != l.w || int(b.height) != l.h) return std::nullopt;
        l.base = std::move(b.rgba);
        if (l.bw > 0) {
            const std::optional<Bytes> strip = read_host_file(stem + "-loop.png");
            if (!strip) return std::nullopt;
            PngImage s = decode_png(*strip, 65536);
            if (int(s.width) != l.bw || int(s.height) != l.bh * l.frames) return std::nullopt;
            l.strip = std::move(s.rgba);
        }
    } catch (const std::exception& e) {
        LOG_WARN("Home scene %s: %s", name.c_str(), e.what());
        return std::nullopt;
    }
    return std::optional<Loop>(std::move(l));
    });
    return true;
}

bool HomeScene::draw(App& app, Ui& ui, float alpha) {
    if (state_ == State::Live || state_ == State::Starting || state_ == State::Recording) {
        if (!host_ || !host_->ready()) return false;
        host_->render(app, ui);
        return true;
    }
    if (state_ != State::Playing || loop_.w <= 0) return false;
    SDL_Renderer* r = ui.renderer();
    if (!base_tex_) {
        base_tex_ = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, loop_.w, loop_.h);
        if (!base_tex_) return false;
        SDL_UpdateTexture(base_tex_, nullptr, loop_.base.data(), loop_.w * 4);
        SDL_SetTextureScaleMode(base_tex_, SDL_SCALEMODE_LINEAR);
        if (loop_.bw > 0) {
            cell_tex_ = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, loop_.bw, loop_.bh);
            if (cell_tex_) SDL_SetTextureScaleMode(cell_tex_, SDL_SCALEMODE_LINEAR);
        }
        cell_shown_ = -1;
    }
    const u8 a = u8(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
    SDL_SetTextureAlphaMod(base_tex_, a);
    if (cell_tex_) SDL_SetTextureAlphaMod(cell_tex_, a);
    const float W = ui.width(), H = ui.height();
    const float k = std::max(W / float(loop_.w), H / float(loop_.h));
    const SDL_FRect d{(W - float(loop_.w) * k) / 2, (H - float(loop_.h) * k) / 2, float(loop_.w) * k, float(loop_.h) * k};
    SDL_RenderTexture(r, base_tex_, nullptr, &d);
    if (cell_tex_) {
        const int f = int(std::floor(clock_ / loop_.step)) % loop_.frames;
        if (f != cell_shown_) {
            SDL_UpdateTexture(cell_tex_, nullptr, &loop_.strip[size_t(f) * size_t(loop_.bw) * size_t(loop_.bh)], loop_.bw * 4);
            cell_shown_ = f;
        }
        const SDL_FRect c{d.x + float(loop_.bx) * k, d.y + float(loop_.by) * k, float(loop_.bw) * k, float(loop_.bh) * k};
        SDL_RenderTexture(r, cell_tex_, nullptr, &c);
    }
    return true;
}

HomeScenes::HomeScenes(const std::vector<std::pair<std::string, std::string>>& scenes) {
    for (const auto& [name, keys] : scenes) {
        scenes_.push_back(std::make_unique<HomeScene>(name, keys));
        if (SDL_getenv("GT3R_HOME_SCENE")) break; // (tests: the one scene)
    }
}

bool HomeScenes::ready() const {
    if (scenes_.empty()) return true;
    if (scenes_[current_]->state_ == HomeScene::State::Live) return scenes_[current_]->ready();
    return busy_ < 0 && std::all_of(scenes_.begin(), scenes_.end(), [](const auto& s) { return s->playing(); });
}

void HomeScenes::release(App& app) {
    for (auto& s : scenes_) s->release(app);
}

void HomeScenes::update(App& app, double dt, HomeScene::Mode mode, float aspect) {
    if (scenes_.empty()) return;
    if (mode == HomeScene::Mode::Live) { // the scene in view, live; the rest without a race loaded
        for (size_t i = 0; i < scenes_.size(); ++i)
            if (i != current_) scenes_[i]->release(app);
        scenes_[current_]->update(app, dt, mode, aspect);
        busy_ = -1;
        return;
    }
    // Recorded: each in order until one is not playing (loading, recording): the rest wait for it.
    busy_ = -1;
    for (size_t i = 0; i < scenes_.size(); ++i) {
        scenes_[i]->update(app, dt, mode, aspect);
        if (!scenes_[i]->playing()) {
            busy_ = int(i);
            break;
        }
    }
    if (busy_ >= 0) {
        if (scenes_[size_t(busy_)]->recording()) current_ = size_t(busy_), shown_ = 0; // (shown as it records)
        return;
    }
    if (scenes_.size() < 2) return;
    shown_ += dt;
    if (shown_ >= kHold) {
        current_ = (current_ + 1) % scenes_.size();
        shown_ -= kHold;
    }
}

bool HomeScenes::draw(App& app, Ui& ui) {
    if (scenes_.empty()) return false;
    if (busy_ >= 0 && scenes_[size_t(busy_)]->draw(app, ui)) return true; // loading or recording: it, once it shows
    HomeScene& cur = *scenes_[current_];
    if (busy_ >= 0 && !cur.playing()) { // loading another: the last that plays meanwhile
        for (auto& s : scenes_)
            if (s->playing()) return s->draw(app, ui);
        return false;
    }
    const bool shown = cur.draw(app, ui);
    if (busy_ < 0 && scenes_.size() > 1 && cur.playing() && shown_ > kHold - kFade) {
        const float t = float((shown_ - (kHold - kFade)) / kFade);
        const float e = t * t * (3 - 2 * t); // (smoothstep)
        scenes_[(current_ + 1) % scenes_.size()]->draw(app, ui, e);
    }
    return shown;
}

} // namespace gt3r
