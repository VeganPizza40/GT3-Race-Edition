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
#include <filesystem>
#include <sstream>

namespace gt3r {

namespace {
constexpr double kStep = 1.0 / 60.0; // the recording's steps (the game's 60 Hz), and the playback's frames
constexpr int kWarmSteps = 30;       // steps before the recording starts
constexpr double kMaxLoop = 3.0;    // the longest loop tried (s): longer ones hold too many frames
constexpr size_t kKeepShapes = 3;    // recordings kept a scene, one for each window shape (the ones used last)
constexpr int kMaxWidth = 2600;      // wider pictures are halved (a 200% render scale: no sharper behind the menu)
constexpr int kTolerance = 12;       // a channel's change that counts (below it: noise)
constexpr int kPad = 2;              // pixels around the changed rectangle (no seam where it is scaled)
constexpr int kSearchFrames = 720;   // the search for a scene's own cycle: up to 12 s
constexpr int kMinCycle = 30;        // and at least 0.5 s
constexpr int kMaxFrames = 320;      // a long loop's frames are thinned to this many or fewer (30 a second, or 15)
constexpr size_t kBudget = 200u << 20; // a loop's cells at most (bytes): larger ones are stored coarser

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

// "r246_razo-159": a recording for each window shape (hundredths of its width over its height), so going from one screen
// to another and back plays what was recorded.
std::string HomeScene::stem(App& app, float aspect) const {
    return dir(app) + "/" + name_ + "-" + std::to_string(int(std::lround(aspect * 100)));
}

// A recording from before there was one a shape ("<name>.txt"): it takes its shape's name.
void HomeScene::adopt_old(App& app) const {
    const std::string old = dir(app) + "/" + name_;
    const std::optional<Bytes> meta = read_host_file(old + ".txt");
    if (!meta) return;
    std::istringstream in(std::string(meta->begin(), meta->end()));
    std::string keys;
    std::getline(in, keys);
    int w = 0, h = 0;
    std::error_code ec;
    if (in >> w >> h && w > 0 && h > 0) {
        const std::string to = stem(app, float(w) / float(h));
        for (const char* part : {"-base.png", "-loop.png", ".txt"}) std::filesystem::rename(old + part, to + part, ec);
    }
}

void HomeScene::start_host(App& app) {
    if (!host_) {
        LOG_INFO("Home scene %s: loading the scene", name_.c_str());
        host_ = make_hosted_scene(keys_);
    }
    app.scene_render_scale(true), held_scale_ = true; // (the same picture size throughout)
    warm_ = kWarmSteps;
    first_.clear(), crops_.clear();
}

void HomeScene::stop_host(App& app) {
    host_.reset();
    if (held_scale_) app.scene_render_scale(false), held_scale_ = false;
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
            candidates_.clear();
            for (double c : host_->loop_candidates()) // (within 0.05 s of one already tried: the same seam, near enough)
                if (c <= kMaxLoop && (candidates_.empty() || c - candidates_.back() > 0.05)) candidates_.push_back(c);
            next_candidate_ = 0;
            best_ = Attempt{};
            searched_ = searching_ = direct_ = false;
            begin_attempt();
            state_ = State::Recording;
        }
        break;
    case State::Recording:
        record_frame(app); // the picture the last step drew
        if (state_ == State::Recording && !hold_step_) host_->update(app, step_);
        hold_step_ = false;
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
    if (searching_) return search_frame(app, px, w, h);
    if (direct_) return direct_frame(app, px, w, h);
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
    if (area > 0 && !searched_) return begin_search(); // none loops: the scene's own cycle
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
    done_recording(app);
}

void HomeScene::done_recording(App& app) {
    free_textures();
    LOG_INFO("Home scene %s: recorded, %dx%d, %d frames of %.4f s over %dx%d at (%d, %d), cells 1/%d", name_.c_str(), loop_.w,
             loop_.h, loop_.frames, loop_.step, loop_.bw, loop_.bh, loop_.bx, loop_.by, loop_.shrink);
    save(app);
    if (mode_ == Mode::Recorded) {
        stop_host(app);
        state_ = State::Playing, clock_ = 0;
    } else {
        state_ = State::Live;
    }
}

void HomeScene::begin_search() {
    LOG_INFO("Home scene %s: no cycle tried loops cleanly; watching for the scene's own, up to %.0f s", name_.c_str(),
             kSearchFrames * kStep);
    best_ = Attempt{}; // (its frames: memory the search needs more)
    first_.clear(), crops_.clear();
    searching_ = true, searched_ = true;
    step_ = kStep;
    search_n_ = 0, search_best_n_ = 0, search_best_ = -1;
    mask_.clear();
}

void HomeScene::search_frame(App& app, std::vector<u32>& px, int w, int h) {
    if (first_.empty() || w != fw_ || h != fh_) {
        first_ = std::move(px), fw_ = w, fh_ = h;
        host_->mark(); // (the moment this picture shows: its step comes after)
        mask_.assign(size_t(w) * size_t(h), 0);
        search_n_ = 0, search_best_ = -1;
        return;
    }
    ++search_n_;
    long diff = 0;
    for (size_t i = 0; i < px.size(); ++i)
        if (px[i] != first_[i] && differs(px[i], first_[i])) mask_[i] = 1, ++diff;
    if (std::getenv("GT3R_SCENE_DEBUG")) LOG_INFO("Home scene %s: search frame %d differs %ld", name_.c_str(), search_n_, diff);
    if (search_n_ >= kMinCycle && (search_best_ < 0 || diff < search_best_)) search_best_ = diff, search_best_n_ = search_n_;
    if (search_n_ < kSearchFrames) return;
    searching_ = false;
    LOG_INFO("Home scene %s: its cycle is %.3f s (%d frames; %ld pixels still differ there)", name_.c_str(),
             search_best_n_ * kStep, search_best_n_, search_best_);
    // The rectangle every change is in; the mask widened by kPad (the cells' edges blend).
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (mask_[size_t(y) * size_t(w) + size_t(x)]) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = y;
    Loop l;
    l.w = w, l.h = h;
    if (x1 < 0) { // nothing moves after all: the still
        l.base = std::move(first_);
        first_.clear();
        loop_ = std::move(l);
        return done_recording(app);
    }
    std::vector<u8> wide(mask_.size(), 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (mask_[size_t(y) * size_t(w) + size_t(x)])
                for (int dy = -kPad; dy <= kPad; ++dy)
                    for (int dx = -kPad; dx <= kPad; ++dx) {
                        const int yy = y + dy, xx = x + dx;
                        if (yy >= 0 && yy < h && xx >= 0 && xx < w) wide[size_t(yy) * size_t(w) + size_t(xx)] = 1;
                    }
    mask_ = std::move(wide);
    l.bx = std::max(0, x0 - kPad), l.by = std::max(0, y0 - kPad);
    l.bw = std::min(w - 1, x1 + kPad) - l.bx + 1, l.bh = std::min(h - 1, y1 + kPad) - l.by + 1;
    // Recorded from the search's first moment again (the animations' cycles need not share one: the frame most like
    // the first is like it from there); its frames thinned to kMaxFrames or fewer (each the recorded frame nearest its
    // time), its cells coarsened to fit.
    const int n = search_best_n_;
    host_->rewind(), hold_step_ = true;
    int m = n;
    while (m > kMaxFrames) m = (m + 1) / 2;
    l.frames = m;
    l.step = n * kStep / m;
    while (size_t(l.cw()) * size_t(l.ch()) * 4 * size_t(m) > kBudget) ++l.shrink;
    l.strip.reserve(size_t(l.cw()) * size_t(l.ch()) * size_t(m));
    pending_ = std::move(l);
    first_.clear();
    direct_ = true, direct_n_ = n, direct_j_ = 0, direct_keep_ = 0;
    LOG_INFO("Home scene %s: recording %d frames of %.4f s over %dx%d, cells 1/%d", name_.c_str(), m, pending_.step,
             pending_.bw, pending_.bh, pending_.shrink);
}

void HomeScene::direct_frame(App& app, std::vector<u32>& px, int w, int h) {
    Loop& l = pending_;
    if (w != l.w || h != l.h) return; // (the picture's size changed: not this recording's)
    const int j = direct_j_++;
    if (j == 0) l.base = px;
    if (j < direct_n_) {
        if (direct_keep_ < l.frames && j == (direct_keep_ * direct_n_ + l.frames / 2) / l.frames) {
            ++direct_keep_;
            // A cell: each of its pixels a shrink x shrink block's average, as opaque as the block's share of the
            // changing pixels (the rest is the still's, sharp, under it).
            const int s = l.shrink;
            for (int cy = 0; cy < l.ch(); ++cy)
                for (int cx = 0; cx < l.cw(); ++cx) {
                    u32 sum[4] = {0, 0, 0, 0}, n = 0, on = 0;
                    for (int y = l.by + cy * s; y < std::min(l.by + l.bh, l.by + cy * s + s); ++y)
                        for (int x = l.bx + cx * s; x < std::min(l.bx + l.bw, l.bx + cx * s + s); ++x) {
                            const u32 c = px[size_t(y) * size_t(w) + size_t(x)];
                            for (int k = 0; k < 3; ++k) sum[k] += c >> (8 * k) & 0xFF;
                            ++n, on += mask_[size_t(y) * size_t(w) + size_t(x)];
                        }
                    u32 o = 0;
                    for (int k = 0; k < 3; ++k) o |= ((sum[k] + n / 2) / std::max(1u, n)) << (8 * k);
                    o |= ((on * 255 + n / 2) / std::max(1u, n)) << 24;
                    l.strip.push_back(o);
                }
        }
        return;
    }
    // The frame after the last: the seam.
    long seam = 0;
    for (size_t i = 0; i < px.size(); ++i)
        if (px[i] != l.base[i] && differs(px[i], l.base[i])) ++seam;
    LOG_INFO("Home scene %s: the seam of %.3f s: %ld pixels differ", name_.c_str(), direct_n_ * kStep, seam);
    direct_ = false;
    mask_.clear(), mask_.shrink_to_fit();
    loop_ = std::move(pending_);
    pending_ = Loop{};
    done_recording(app);
}

void HomeScene::save(App& app) {
    const std::string d = dir(app);
    host_make_dir(d);
    const std::string stem = this->stem(app, float(loop_.w) / float(loop_.h));
    std::ostringstream meta;
    meta << keys_ << "\n" << loop_.w << " " << loop_.h << " " << loop_.bx << " " << loop_.by << " " << loop_.bw << " "
         << loop_.bh << " " << loop_.frames << " " << loop_.step << " " << loop_.shrink << " 2\n";
    if (saving_.valid()) saving_.wait();
    saving_ = std::async(std::launch::async, [d, stem, name = name_, m = meta.str(), l = loop_] {
        // (the keys file last: a recording counts once all of it is written)
        bool ok = write_host_file(stem + "-base.png", encode_png(u32(l.w), u32(l.h), l.base));
        if (l.bw > 0) ok = ok && write_host_file(stem + "-loop.png", encode_png(u32(l.cw()), u32(l.ch() * l.frames), l.strip));
        ok = ok && write_host_file(stem + ".txt", ByteSpan(reinterpret_cast<const u8*>(m.data()), m.size()));
        if (!ok) LOG_WARN("Home scene %s: could not save it in %s", name.c_str(), d.c_str());
        // The shapes used last kept, older ones removed (a window dragged through many sizes).
        namespace fs = std::filesystem;
        std::error_code ec;
        std::vector<std::pair<fs::file_time_type, std::string>> old;
        for (const fs::directory_entry& e : fs::directory_iterator(d, ec)) {
            const std::string f = e.path().stem().string(), own = name + "-";
            if (e.path().extension() == ".txt" && f.rfind(own, 0) == 0 &&
                f.find_first_not_of("0123456789", own.size()) == std::string::npos)
                old.emplace_back(fs::last_write_time(e.path(), ec), d + "/" + f);
        }
        std::sort(old.rbegin(), old.rend());
        for (size_t i = kKeepShapes; i < old.size(); ++i)
            for (const char* part : {".txt", "-base.png", "-loop.png"}) fs::remove(old[i].second + part, ec);
    });
}

bool HomeScene::load(App& app, float aspect) {
    adopt_old(app);
    const std::string stem = this->stem(app, aspect);
    const std::optional<Bytes> meta = read_host_file(stem + ".txt");
    if (!meta) return false;
    std::istringstream in(std::string(meta->begin(), meta->end()));
    std::string keys;
    std::getline(in, keys);
    Loop l;
    int version = 0;
    in >> l.w >> l.h >> l.bx >> l.by >> l.bw >> l.bh >> l.frames >> l.step >> l.shrink >> version;
    // (version 2: the cells' alpha and shrink; earlier recordings are made again)
    if (!in || version < 2 || l.shrink < 1 || l.step <= 0 || keys != keys_ || l.w <= 0 || l.h <= 0 || l.frames < 1) return false;
    if (std::abs(float(l.w) / float(l.h) - aspect) >= 0.01f) return false; // another window shape
    if (l.w > kMaxWidth) return false; // (recorded before they were halved: again, smaller)
    if (saving_.valid()) saving_.wait();
    std::error_code ec;
    std::filesystem::last_write_time(stem + ".txt", std::filesystem::file_time_type::clock::now(), ec); // (used last: kept)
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
            PngImage s = decode_png(*strip, 1u << 20); // (a strip of frames: tall)
            if (int(s.width) != l.cw() || int(s.height) != l.ch() * l.frames) return std::nullopt;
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
            cell_tex_ = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, loop_.cw(), loop_.ch());
            if (cell_tex_) SDL_SetTextureScaleMode(cell_tex_, SDL_SCALEMODE_LINEAR), SDL_SetTextureBlendMode(cell_tex_, SDL_BLENDMODE_BLEND);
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
            SDL_UpdateTexture(cell_tex_, nullptr, &loop_.strip[size_t(f) * size_t(loop_.cw()) * size_t(loop_.ch())], loop_.cw() * 4);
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
    return scenes_[current_]->playing(); // (the rest may still load or record behind it)
}

int HomeScenes::next_playing(size_t from) const {
    for (size_t k = 1; k < scenes_.size(); ++k)
        if (const size_t i = (from + k) % scenes_.size(); scenes_[i]->playing()) return int(i);
    return -1;
}

void HomeScenes::release(App& app) {
    for (auto& s : scenes_) s->release(app);
}

void HomeScenes::update(App& app, double dt, HomeScene::Mode mode, float aspect, bool playing_only) {
    if (scenes_.empty()) return;
    if (playing_only) mode = HomeScene::Mode::Recorded; // (a live scene was let go when the page opened)
    if (mode == HomeScene::Mode::Live) { // the scene in view, live; the rest without a race loaded
        for (size_t i = 0; i < scenes_.size(); ++i)
            if (i != current_) scenes_[i]->release(app);
        scenes_[current_]->update(app, dt, mode, aspect);
        busy_ = -1;
        return;
    }
    // Recorded: the ones that play go on; the first that does not loads (or records) while they do, the rest after it
    // in turn. The turns go round the ones that play.
    busy_ = -1;
    for (size_t i = 0; i < scenes_.size(); ++i) {
        if (!scenes_[i]->playing() && (busy_ >= 0 || playing_only)) continue; // (waits its turn)
        const bool was = scenes_[i]->playing();
        scenes_[i]->update(app, dt, mode, aspect);
        if (!scenes_[i]->playing()) busy_ = int(i);
        else if (!was) LOG_INFO("Home scenes: %s joins the turns", scenes_[i]->name_.c_str());
    }
    if (!scenes_[current_]->playing()) { // (the first to play, from the top)
        for (size_t i = 0; i < scenes_.size(); ++i)
            if (scenes_[i]->playing()) {
                current_ = i, shown_ = 0;
                break;
            }
        return;
    }
    const int next = next_playing(current_);
    if (next < 0) {
        shown_ = 0;
        return;
    }
    shown_ += dt;
    if (shown_ >= kHold) {
        current_ = size_t(next);
        shown_ -= kHold;
    }
}

HomeScenes::Shown HomeScenes::shown() const {
    Shown s;
    if (scenes_.empty() || !scenes_[current_]->playing()) return s;
    s.current = int(current_);
    if (const int next = next_playing(current_); next >= 0 && shown_ > kHold - kFade) {
        const float t = float((shown_ - (kHold - kFade)) / kFade);
        s.next = next, s.fade = t * t * (3 - 2 * t);
    }
    return s;
}

bool HomeScenes::draw(App& app, Ui& ui) {
    if (scenes_.empty()) return false;
    // One recording: its race drawn first (the frames it records are what it draws), covered by the one that plays.
    bool shown = busy_ >= 0 && scenes_[size_t(busy_)]->draw(app, ui);
    HomeScene& cur = *scenes_[current_];
    if (!cur.playing()) return shown || (cur.state_ == HomeScene::State::Live && cur.draw(app, ui));
    shown = cur.draw(app, ui);
    if (const int next = next_playing(current_); next >= 0 && shown_ > kHold - kFade) {
        const float t = float((shown_ - (kHold - kFade)) / kFade);
        const float e = t * t * (3 - 2 * t); // (smoothstep)
        scenes_[size_t(next)]->draw(app, ui, e);
    }
    return shown;
}

} // namespace gt3r
