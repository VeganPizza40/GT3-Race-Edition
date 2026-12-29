// Mods: the installed mods (on/off, details, the cars each adds and why one did not load),
// installing mods from a .zip (vfs/mod_archive.h), removing them, and the mods folder in the
// system's file manager (platform/user_files.h; on Android the Files app, since the folder is
// in private app storage there). docs/MODDING.md "Installing mods". Texture pack tools: saving
// every texture of the disc (formats/texture_pack.h) and registering a PCSX2 texture pack
// (formats/pcsx2_textures.h), docs/MODDING.md "Texture packs".

#include "app/app.h"
#include "app/mod_shop.h"
#include "app/online_pickers.h"
#include "app/screen_registry.h"
#include "app/sport_widgets.h"
#include "app/supported_by.h"
#include "base/config.h"
#include "base/file.h"
#include "base/log.h"
#include "formats/pcsx2_textures.h"
#include "formats/text/charset.h"
#include "formats/texture_pack.h"
#include "game/data/car_database.h"
#include "game/gt_mode_mods.h"
#include "platform/ios_files.h"
#include "platform/windowless.h"
#include "platform/music_folder.h"
#include "platform/user_files.h"
#include "render/mod_shaders.h"
#include "vfs/mod_archive.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <thread>

namespace gt3r {

namespace {

const SDL_DialogFileFilter kZipFilters[] = {
    {"Mod archives (.zip)", "zip"},
    {"All files", "*"},
};

bool is_zip_name(std::string_view s) { return s.size() > 4 && to_lower(s.substr(s.size() - 4)) == ".zip"; }

// Every build has a mods folder to unpack into and to open.
constexpr bool can_install() { return true; }
constexpr bool can_open_folder() { return true; }
// A file picked in the system dialog. The dialog may answer from another thread, and after the
// screen is gone, so the callback holds its own reference.
struct PickSlot {
    std::mutex mutex;
    bool answered = false;
    std::string path;  // empty: cancelled
    std::string error; // the dialog could not open
};

void SDLCALL on_pick(void* user, const char* const* files, int) {
    auto* slot = static_cast<std::shared_ptr<PickSlot>*>(user);
    {
        std::lock_guard lock((*slot)->mutex);
        if (!files) (*slot)->error = SDL_GetError();
        else if (files[0]) (*slot)->path = files[0];
        (*slot)->answered = true;
    }
    delete slot;
}

// Reading an archive and unpacking it, off the main thread: a big archive, or one the system
// must fetch first, takes seconds.
class InstallJob {
public:
    enum class Stage { Reading, Planned, Installing, Done, Failed };

    ~InstallJob() {
        if (thread_.joinable()) thread_.join();
    }

    void read(const std::string& path, const std::string& name, const std::string& mods_dir) {
        thread_ = std::thread([this, path, name, mods_dir] {
            std::string err;
            zip_ = ZipArchive::open(path, &err);
            if (zip_) plan_ = plan_mod_install(*zip_, name, mods_dir, &err);
            error_ = err;
            stage_.store(plan_ ? Stage::Planned : Stage::Failed, std::memory_order_release);
        });
    }
    void install(const std::string& mods_dir, const std::string& staging_dir) {
        thread_.join();
        stage_ = Stage::Installing;
        thread_ = std::thread([this, mods_dir, staging_dir] {
            std::string err;
            const bool ok = install_mod_archive(*zip_, *plan_, mods_dir, staging_dir, &progress_, &err);
            error_ = err;
            stage_.store(ok ? Stage::Done : Stage::Failed, std::memory_order_release);
        });
    }

    Stage stage() const { return stage_.load(std::memory_order_acquire); }
    // From Planned on (the worker only reads it after that).
    const ModArchivePlan& plan() const { return *plan_; }
    // Once Failed.
    const std::string& error() const { return error_; }
    float progress() const {
        const u64 total = progress_.total;
        return total ? float(double(progress_.done) / double(total)) : 0.0f;
    }

private:
    std::atomic<Stage> stage_{Stage::Reading};
    std::thread thread_;
    std::unique_ptr<ZipArchive> zip_;
    std::optional<ModArchivePlan> plan_;
    ModInstallProgress progress_;
    std::string error_;
};

// Save the disc's textures in the background while the Mods screen waits.
class TextureJob {
public:
    ~TextureJob() {
        cancel_ = true;
        if (thread_.joinable()) thread_.join();
    }

    void start(const Vfs& vfs, std::string dir) {
        thread_ = std::thread([this, &vfs, keep = vfs.weak_from_this().lock(), dir = std::move(dir)] {
            run(vfs, dir);
            done_.store(true, std::memory_order_release);
        });
    }
    bool done() const { return done_.load(std::memory_order_acquire); }
    float progress() const { return progress_.load(std::memory_order_relaxed); }
    void cancel() { cancel_ = true; }
    bool cancelled() const { return cancel_; }
    // Once done.
    const std::string& message() const { return message_; }
    bool ok() const { return ok_; }

private:
    void run(const Vfs& vfs, const std::string& dir) {
        std::vector<std::string> paths;
        if (const Volume* v = vfs.base())
            for (const Volume::Entry& e : v->entries())
                if (e.size && texture_pack::dump_reads(e.path)) paths.push_back(e.path);
        texture_pack::Dump dump(dir);
        bool written = true;
        for (size_t i = 0; i < paths.size() && !cancel_; ++i) {
            progress_ = float(i) / float(paths.size());
            std::optional<Bytes> data = vfs.read(paths[i]);
            if (!data) continue;
            try {
                dump.add_file(paths[i], *data, &written);
            } catch (const std::exception& e) {
                LOG_WARN("Textures: %s: %s", paths[i].c_str(), e.what());
            }
        }
        if (cancel_) {
            message_ = "Stopped saving textures.";
            return;
        }
        written = dump.finish() && written;
        ok_ = written;
        message_ = "Saved " + std::to_string(dump.saved()) + " textures to " + dir +
                   (written ? "." : " (some could not be written).");
    }

    std::thread thread_;
    std::atomic<bool> done_{false}, cancel_{false};
    std::atomic<float> progress_{0};
    std::string message_;
    bool ok_ = false;
};

std::string with_version(const std::string& name, const std::string& version) {
    return version.empty() ? name : name + " v" + version;
}

class ModsScreen : public Screen {
public:
    bool clickable(float x, float y) const override { return target_at(x, y).kind != Target::None; }

    void on_event(App& app, const SDL_Event& e) override {
        hover_.event(e), hover_.take();
        if (e.type == SDL_EVENT_DROP_FILE && e.drop.data && is_zip_name(e.drop.data)) {
            if (!job_ && !confirm_) begin_install(app, e.drop.data);
            return;
        }
        // Back from the Files app or a file manager: show what was copied in or deleted.
        if (e.type == SDL_EVENT_DID_ENTER_FOREGROUND || e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) rescan_ = true;
        if (e.type == SDL_EVENT_MOUSE_WHEEL && !confirm_ && !job_) {
            scroll_ -= e.wheel.y * (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f) * lay_.row_h;
            follow_sel_ = false;
            return;
        }
        if (float x, y; xr_hover(e, x, y)) { // the VR pointer focuses what it is over (ui.h)
            const Target t = target_at(x, y);
            if (t.kind == Target::Row || t.kind == Target::Toggle) sel_ = t.index;
            if (t.kind == Target::Yes || t.kind == Target::No) confirm_.focus_yes = t.kind == Target::Yes;
        }
        switch (gesture_.feed(e)) {
        case Gesture::Result::Down:
            press_ = target_at(gesture_.x(), gesture_.y());
            press_scroll_ = scroll_;
            break;
        case Gesture::Result::DragStart:
        case Gesture::Result::Drag:
            if (!confirm_ && !job_ && lay_.list.contains(gesture_.start_x(), gesture_.start_y())) {
                scroll_ = press_scroll_ - (gesture_.y() - gesture_.start_y());
                follow_sel_ = false;
            }
            press_ = {};
            break;
        case Gesture::Result::Tap:
            if (Target t = target_at(gesture_.x(), gesture_.y()); t.kind != Target::None && t == press_) activate(app, t);
            press_ = {};
            break;
        case Gesture::Result::Up: press_ = {}; break;
        default: break;
        }
    }

    void update(App& app, double dt) override {
        dt_ = float(dt);
        if (sport_) sport::menu_music(app, dt);
        if (!job_ && !texture_job_ && mod_shop().step() != ModShop::Step::None) {
            const int was = mod_shop().revision();
            mod_shop().poll(app); // (a download going on from the other tabs)
            if (mod_shop().revision() != was) cars_loaded_ = false, say(mod_shop().message(), mod_shop().message_bad());
        }
        // Testing and screenshots: GT3R_MOD_ZIP=<archive> installs it as if picked;
        // GT3R_PCSX2_PACK=<folder> registers that PCSX2 pack as if picked; GT3R_SAVE_TEXTURES=1 saves
        // every texture as if confirmed.
        if (!env_done_) {
            env_done_ = true;
            if (const char* zip = SDL_getenv("GT3R_MOD_ZIP"); zip && *zip) begin_install(app, zip);
            else if (const char* pack = SDL_getenv("GT3R_PCSX2_PACK"); pack && *pack && app.vfs()) register_pack(app, pack);
            else if (const char* save = SDL_getenv("GT3R_SAVE_TEXTURES"); save && *save == '1' && app.vfs()) {
                start_texture_job(app, dump_dir(app));
                scripted_ = true; // no file manager window at the end
            }
        }
        poll_pick(app);
        poll_job(app);
        poll_texture_job(app);
        poll_pack_pick(app);
        if (texture_job_) {
            if (app.menu().pressed(PadButton::Triangle)) texture_job_->cancel();
            return;
        }
        if (rescan_ && !job_) {
            rescan_ = false;
            rescan(app);
        }
        const MenuInput& m = app.menu();
        if (confirm_) {
            if (m.horizontal()) confirm_.focus_yes = !confirm_.focus_yes;
            if (m.pressed(PadButton::Cross)) answer(app, confirm_.focus_yes);
            else if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) answer(app, false);
            return;
        }
        if (job_) return; // reading or unpacking: wait (leaving included)
        if (tools_) { // (the Sport look's More tools)
            if (const int v = m.vertical()) tools_sel_ = (tools_sel_ + v + 3) % 3;
            if (m.pressed(PadButton::Cross)) activate(app, {kToolTargets[tools_sel_]});
            else if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) tools_ = false;
            return;
        }
        const int n = int(app.vfs()->player_mods().size());
        if (int v = m.vertical(); v && n) {
            sel_ = std::clamp(sel_ + v, 0, n - 1);
            follow_sel_ = true;
        }
        if (m.pressed(PadButton::Cross) && n) toggle(app, sel_);
        if (m.pressed(PadButton::Square) && n) ask_remove(app, sel_);
        if (m.pressed(PadButton::Start)) pick(app);
        if (m.pressed(PadButton::Select) && can_open_folder()) open_folder(app);
        if (sport_) { // (the rarer tools behind one button)
            if (m.pressed(PadButton::Circle)) tools_ = true, tools_sel_ = 0;
            if (m.pressed(PadButton::L1)) return go_shop(app, 1);
            if (m.pressed(PadButton::R1)) return go_shop(app, 0);
            if (m.pressed(PadButton::Triangle)) app.pop();
            return;
        }
        if (m.pressed(PadButton::Circle) && can_install()) ask_save_textures(app);
        if (m.pressed(PadButton::R1)) ask_add_pack(app);
        if (m.pressed(PadButton::L1) && can_install()) app.push(make_new_livery_screen());
        if (m.pressed(PadButton::Triangle)) app.pop();
    }

    void go_shop(App& app, int tab) { // the shop's other tabs
        picker_sound(app, "cursor");
        app.pop();
        app.push(make_mod_shop_screen(tab));
    }

    void render(App& app, Ui& ui) override {
        sport_ = !ui.touch(); // (a touch screen keeps the finger-sized page)
        if (sport_) return render_sport(app, ui);
        layout(ui);
        const UiRect& S = ui.safe();
        const bool touch = ui.touch();
        const auto& mods = app.vfs()->player_mods();
        sel_ = std::clamp(sel_, 0, std::max(0, int(mods.size()) - 1));

        // Top bar: back, title, actions.
        ui.fill(0, 0, ui.width(), lay_.bar_bottom, colors::kPanel);
        ui.fill(0, lay_.bar_bottom, ui.width(), 1, colors::kOutline);
        ui.button(lay_.back, "< Back", false, pressed(Target::Back));
        ui.text(lay_.back.right() + 12, std::floor(lay_.back.y + (lay_.back.h - Ui::kChar) / 2), "MODS", colors::kAccent);
        if (lay_.install.w > 0) ui.button(lay_.install, kInstallLabel, false, pressed(Target::Install), true);
        if (lay_.open.w > 0) ui.button(lay_.open, kOpenLabel, false, pressed(Target::Open));
        if (lay_.textures.w > 0) ui.button(lay_.textures, kTexturesLabel, false, pressed(Target::Textures));
        if (lay_.convert.w > 0) ui.button(lay_.convert, kConvertLabel, false, pressed(Target::Convert));
        if (lay_.livery.w > 0) ui.button(lay_.livery, kLiveryLabel, false, pressed(Target::Livery));

        render_list(app, ui, mods);
        if (!mods.empty()) render_details(app, ui, mods[size_t(sel_)]);

        // Status: the last result, else where mods go.
        const float sy = lay_.strip_y;
        ui.fill(0, sy, ui.width(), ui.height() - sy, Color{22, 24, 31});
        ui.fill(0, sy, ui.width(), 1, colors::kOutline);
        std::string status = message_;
        if (status.empty()) {
#if defined(SDL_PLATFORM_ANDROID)
            status = "Mods folder: in the Files app, under GT3: Race Edition > mods (Open folder takes you there).";
#elif defined(SDL_PLATFORM_IOS)
            status = "Mods folder: in the Files app, On My iPhone > GT3: Race Edition > mods (Open folder takes you there).";
#else
            if (can_open_folder()) status = "Mods folder: " + Ui::elide(app.mods_dir(), S.w - 16 - Ui::text_width("Mods folder: "));
#endif
        }
        std::vector<std::string> lines = Ui::wrap(status, S.w - 16);
        if (lines.size() > 2) {
            for (size_t k = 2; k < lines.size(); ++k) lines[1] += " " + lines[k];
            lines.resize(2);
            lines[1] = Ui::clip(lines[1], S.w - 16);
        }
        const Color sc = message_.empty() ? colors::kDim : message_bad_ ? colors::kBad : colors::kGood;
        for (size_t i = 0; i < lines.size(); ++i) ui.text(S.x + 8, sy + 5 + float(i) * 11, lines[i], sc);
        if (!touch)
            ui.footer(can_install() ? "{Cross}: on/off  {Square}: remove  {Start}: install .zip  {Select}: open folder  "
                                            "{Circle}: save textures  {R1}: PCSX2 pack  {L1}: new livery  {Triangle}: back"
                      : can_install()     ? "{Cross}: on/off   {Square}: remove   {Start}: install .zip   {Select}: open folder   "
                                            "{Circle}: save textures   {L1}: new livery   {Triangle}: back"
                                          : "{Cross}: on/off   {Square}: remove   {Triangle}: back");

        if (job_) render_progress(ui);
        if (texture_job_) render_texture_progress(ui);
        if (confirm_) render_confirm(ui);
    }

    bool takes_dropped_file(const std::string& path) const override { return can_install() && is_zip_name(path); }
    TouchLayout touch_layout() const override { return TouchLayout::None; } // buttons are tapped directly
    bool adaptive_ui() const override { return true; }

private:
    static constexpr const char* kInstallLabel = "Install from .zip";
    static constexpr const char* kOpenLabel = "Open folder";
    static constexpr const char* kTexturesLabel = "Save textures";
    static constexpr const char* kLiveryLabel = "New livery";
    static constexpr const char* kConvertLabel = "PCSX2 pack";

    struct Target {
        enum Kind { None, Back, Install, Open, Textures, Convert, Livery, Remove, Row, Toggle, Yes, No, Stop, Tools, CloseTools, Shop } kind = None;
        int index = 0;
        bool operator==(const Target& o) const { return kind == o.kind && index == o.index; }
    };
    struct Layout {
        UiRect back, install, open, textures, convert, livery, list, details, remove, yes, no, stop, tools, turn;
        float bar_bottom = 20, strip_y = 318, row_h = 30;
    };
    struct Confirm {
        enum Kind { None, Remove, Replace, SaveTextures, Convert } kind = None;
        std::string title, yes;
        std::vector<std::string> lines;
        std::string mod_id; // Remove
        bool focus_yes = false;
        explicit operator bool() const { return kind != None; }
    };

    // --- actions ---

    void activate(App& app, const Target& t) {
        if (t.kind != Target::None) tools_ = false;
        switch (t.kind) {
        case Target::Back: app.pop(); break;
        case Target::Install: pick(app); break;
        case Target::Open: open_folder(app); break;
        case Target::Textures: ask_save_textures(app); break;
        case Target::Livery: app.push(make_new_livery_screen()); break;
        case Target::Convert: ask_add_pack(app); break;
        case Target::Remove: ask_remove(app, sel_); break;
        case Target::Row: sel_ = t.index; break;
        case Target::Toggle:
            sel_ = t.index;
            toggle(app, t.index);
            break;
        case Target::Yes: answer(app, true); break;
        case Target::No: answer(app, false); break;
        case Target::Stop:
            if (texture_job_) texture_job_->cancel();
            break;
        case Target::Tools: tools_ = true, tools_sel_ = 0; break;
        case Target::CloseTools: break;
        case Target::Shop:
            if (t.index < 2) go_shop(app, t.index);
            break;
        case Target::None: break;
        }
    }

    void toggle(App& app, int i) {
        const ModInfo mod = app.vfs()->player_mods()[size_t(i)];
        if (!mod.for_disc) {
            say(mod.name + " is made for other discs (" + discs_text(mod) + "): it stays off on this one.", true);
            return;
        }
        app.set_mod_enabled(mod.id, !mod.enabled);
        cars_loaded_ = false;
    }

    // mod.ini's discs, as written ("not <disc>" for a disc it excludes).
    static std::string discs_text(const ModInfo& mod) {
        std::string out;
        for (const std::string& d : mod.discs) out += (out.empty() ? "" : ", ") + (d.rfind('!', 0) == 0 ? "not " + d.substr(1) : d);
        return out;
    }

    void rescan(App& app) {
        const auto& mods = app.vfs()->player_mods();
        const std::string keep = sel_ < int(mods.size()) ? mods[size_t(sel_)].id : std::string();
        app.rescan_mods();
        cars_loaded_ = false;
        select(app, keep);
    }

    void select(App& app, const std::string& id) {
        const auto& mods = app.vfs()->player_mods();
        for (size_t i = 0; i < mods.size(); ++i)
            if (mods[i].id == id) sel_ = int(i), follow_sel_ = true;
        sel_ = std::clamp(sel_, 0, std::max(0, int(mods.size()) - 1)); // it was removed
    }

    void say(std::string text, bool bad) {
        message_ = std::move(text);
        message_bad_ = bad;
    }

    void open_folder(App& app) {
        SDL_CreateDirectory(app.mods_dir().c_str());
        if (platform::open_user_folder(app.mods_dir(), app.data_dir())) return;
#if defined(SDL_PLATFORM_ANDROID)
        say("No app could open the folder. Open the Files app: GT3: Race Edition is listed with the other places there.", true);
#elif defined(SDL_PLATFORM_IOS)
        say("Could not open the Files app. The folder is there under On My iPhone > GT3: Race Edition > mods.", true);
#else
        say("Could not open " + app.mods_dir(), true);
#endif
    }

    void pick(App& app) {
        if (!can_install() || pick_ || job_ || platform::windowless()) return; // (windowless: no dialog; GT3R_MOD_ZIP)
        pick_ = std::make_shared<PickSlot>();
        // iOS: the system's document picker (SDL has no file dialog there).
        if (platform::show_document_picker(app.window(), kZipFilters, SDL_arraysize(kZipFilters),
                                           [slot = pick_](std::string path) {
                                               std::lock_guard lock(slot->mutex);
                                               slot->path = std::move(path);
                                               slot->answered = true;
                                           }))
            return;
        SDL_ShowOpenFileDialog(on_pick, new std::shared_ptr<PickSlot>(pick_), app.window(), kZipFilters,
                               SDL_arraysize(kZipFilters), nullptr, false);
    }

    void poll_pick(App& app) {
        if (!pick_) return;
        std::string path, error;
        {
            std::lock_guard lock(pick_->mutex);
            if (!pick_->answered) return;
            path = pick_->path, error = pick_->error;
        }
        pick_.reset();
        if (!error.empty()) say("Could not show the file picker: " + error, true);
        else if (!path.empty()) begin_install(app, path);
    }

    void begin_install(App& app, const std::string& path) {
        job_name_ = platform::picked_file_name(path);
        say("", false);
        job_ = std::make_unique<InstallJob>();
        job_->read(path, job_name_, app.mods_dir());
    }

    // Unpacked in a hidden folder beside mods/ (same storage, so the move into place is a rename).
    static std::string staging_dir(App& app) { return app.data_dir() + ".mod-install"; }

    void poll_job(App& app) {
        if (!job_ || confirm_) return;
        switch (job_->stage()) {
        case InstallJob::Stage::Reading:
        case InstallJob::Stage::Installing: return;
        case InstallJob::Stage::Planned: {
            const ModArchivePlan& plan = job_->plan();
            std::vector<std::string> replaced;
            for (const ArchiveMod& m : plan.mods)
                if (m.replaces)
                    replaced.push_back(with_version(m.installed_name.empty() ? m.id : m.installed_name, m.installed_version) +
                                       " is installed; the archive has " +
                                       (m.version == m.installed_version ? std::string("the same version")
                                        : m.version.empty()              ? std::string("a copy without a version")
                                                                         : "v" + m.version) +
                                       ".");
            if (replaced.empty()) {
                job_->install(app.mods_dir(), staging_dir(app));
                return;
            }
            confirm_ = Confirm{};
            confirm_.kind = Confirm::Replace;
            confirm_.title = plan.mods.size() == 1 ? "Replace " + plan.mods[0].name + "?" : "Replace installed mods?";
            confirm_.lines = std::move(replaced);
            confirm_.lines.push_back("Replacing deletes the installed copy, with any changes made to it.");
            confirm_.yes = "Replace";
            confirm_.focus_yes = true;
            return;
        }
        case InstallJob::Stage::Done: {
            const ModArchivePlan& plan = job_->plan();
            for (const ArchiveMod& m : plan.mods) app.config().set("mods", m.id, "on"); // installing = wanting it
            app.save_config();
            app.rescan_mods();
            cars_loaded_ = false;
            select(app, plan.mods.front().id);
            if (plan.mods.size() == 1) {
                const ArchiveMod& m = plan.mods.front();
                say((m.replaces ? "Updated " : "Installed ") + with_version(m.name, m.version) + ".", false);
            } else {
                std::string names;
                for (const ArchiveMod& m : plan.mods) names += (names.empty() ? "" : ", ") + m.name;
                say("Installed " + std::to_string(plan.mods.size()) + " mods: " + names + ".", false);
            }
            break;
        }
        case InstallJob::Stage::Failed: say("Could not install " + job_name_ + ": " + job_->error(), true); break;
        }
        job_.reset();
    }

    void ask_remove(App& app, int i) {
        const ModInfo mod = app.vfs()->player_mods()[size_t(i)];
        confirm_ = Confirm{};
        confirm_.kind = Confirm::Remove;
        confirm_.title = "Remove " + with_version(mod.name, mod.version) + "?";
        confirm_.lines = {"Its folder mods/" + mod.id + " is deleted, with everything in it."};
        confirm_.yes = "Remove";
        confirm_.mod_id = mod.id;
        confirm_.focus_yes = false; // Cross on its own does not delete
    }

    void answer(App& app, bool yes) {
        Confirm c = std::move(confirm_);
        confirm_ = Confirm{};
        if (c.kind == Confirm::SaveTextures) {
            if (yes) start_texture_job(app, dump_dir(app));
            return;
        }
        if (c.kind == Confirm::Convert) {
            if (!yes) return;
            pack_pick_ = platform::start_folder_pick(app.window(), "", platform::FolderUse::Saves);
            if (!pack_pick_) say("Could not show the folder picker.", true);
            return;
        }
        if (c.kind == Confirm::Replace) {
            if (yes) job_->install(app.mods_dir(), staging_dir(app));
            else job_.reset();
            return;
        }
        if (c.kind != Confirm::Remove || !yes) return;
        std::string name = c.mod_id, err;
        for (const ModInfo& m : app.vfs()->player_mods())
            if (m.id == c.mod_id) name = m.name;
        if (!remove_mod_folder(app.mods_dir(), c.mod_id, &err)) {
            say("Could not remove " + name + ": " + err, true);
            return;
        }
        for (const IniDocument::Section& sec : app.config().sections()) // [mods] and every disc's [mods.<disc key>]
            if (sec.name == "mods" || sec.name.rfind("mods.", 0) == 0) app.config().remove(sec.name, c.mod_id);
        app.save_config();
        rescan(app);
        mod_shop().forget(app, c.mod_id);
        say("Removed " + name + ".", false);
    }

    // --- texture packs ---

    static std::string dump_dir(App& app) {
        return app.data_dir() + texture_pack::dump_folder(app.disc() ? app.disc()->info().serial : std::string());
    }

    void ask_save_textures(App& app) {
        if (!can_install() || !app.vfs() || texture_job_ || job_) return;
        confirm_ = Confirm{};
        confirm_.kind = Confirm::SaveTextures;
        confirm_.title = "Save every texture?";
        confirm_.lines = {"The disc's textures are saved as PNG pictures, each once, named so that a texture pack "
                          "can replace them: about 400 MB, a minute or two.",
                          "Folder: " + dump_dir(app)};
        confirm_.yes = "Save";
        confirm_.focus_yes = true;
    }

    void ask_add_pack(App& app) {
        if (!can_install() || !app.vfs() || texture_job_ || job_ || pack_pick_) return;
        confirm_ = Confirm{};
        confirm_.kind = Confirm::Convert;
        confirm_.title = "Add a PCSX2 texture pack?";
        confirm_.lines = {"Choose the pack folder. The game loads replacements from that folder.",
                          "Keep the folder available while the mod is enabled."};
        confirm_.yes = "Pick folder";
        confirm_.focus_yes = true;
    }

    void poll_pack_pick(App& app) {
        if (!pack_pick_) return;
        std::optional<platform::FolderAnswer> a = platform::take_folder_pick();
        if (!a) return;
        pack_pick_ = false;
        if (a->kind != platform::FolderAnswer::Picked && a->kind != platform::FolderAnswer::Cancelled)
            say("Could not keep access to the selected folder.", true);
        if (a->kind == platform::FolderAnswer::Picked && app.vfs()) register_pack(app, a->path);
    }

    void register_pack(App& app, const std::string& picked) {
        std::string error;
        const std::string serial = app.disc() ? texture_pack::pcsx2_serial(app.disc()->info().serial) : std::string();
        const std::string id = texture_pack::register_pcsx2_pack(app.mods_dir(), picked, serial, error);
        if (id.empty()) return say(error, true);
        app.config().set(app.vfs()->mods_section(), id, "on");
        app.save_config();
        rescan(app);
        select(app, id);
        say("Texture pack added.", false);
    }

    void start_texture_job(App& app, const std::string& dir) {
        say("", false);
        texture_job_ = std::make_unique<TextureJob>();
        texture_job_->start(*app.vfs(), dir);
    }

    void poll_texture_job(App& app) {
        if (!texture_job_ || !texture_job_->done()) return;
        std::unique_ptr<TextureJob> job = std::move(texture_job_);
        say(job->message(), !job->ok() && !job->cancelled());
        if (job->ok() && can_open_folder() && !scripted_) {
            platform::open_user_folder(dump_dir(app), app.data_dir());
        }
    }

    void render_texture_progress(Ui& ui) {
        ui.fill(0, 0, ui.width(), ui.height(), Color{0, 0, 0, 150});
        const UiRect& S = ui.safe();
        const float w = std::min(380.0f, S.w - 40), h = ui.touch() ? 86.0f : 72.0f; // (Stop's row under the bar)
        const UiRect p{std::floor(S.x + (S.w - w) / 2), std::floor(S.y + (S.h - h) / 2), w, h};
        ui.fill_round(p.x, p.y, p.w, p.h, 6, colors::kPanel);
        ui.frame_round(p.x, p.y, p.w, p.h, 6, 1, colors::kOutline);
        ui.text(p.x + 14, p.y + 12, "Saving the disc's textures...", colors::kText);
        const float v = texture_job_->progress();
        ui.bar(p.x + 14, p.y + 32, w - 70, 8, v, colors::kAccent);
        ui.text_right(p.right() - 14, p.y + 31, std::to_string(int(v * 100)) + "%", colors::kDim);
        // (Stop: tapped or clicked; {Triangle} on a pad or keyboard.)
        const float bw = ui.touch() ? 80.0f : 64.0f, bh = ui.touch() ? 24.0f : 16.0f;
        lay_.stop = {p.right() - 14 - bw, p.bottom() - bh - 8, bw, bh};
        const float ty = lay_.stop.y + std::floor((bh - Ui::kChar) / 2);
        if (texture_job_->cancelled()) {
            ui.text(p.x + 14, ty, "Stopping...", colors::kDim);
            lay_.stop = {};
        } else {
            if (!ui.touch()) ui.text(p.x + 14, ty, "{Triangle}: stop", colors::kDim);
            ui.button(lay_.stop, "Stop", false, pressed(Target::Stop), false);
        }
    }

    // --- drawing ---

    bool pressed(Target::Kind k, int index = 0) const {
        return gesture_.active() && press_.kind == k && press_.index == index;
    }

    void layout(const Ui& ui) {
        const UiRect& S = ui.safe();
        const bool touch = ui.touch();
        Layout& l = lay_;
        const float bar_h = touch ? 30.0f : 20.0f, pad = touch ? 20.0f : 16.0f;
        l.bar_bottom = S.y + bar_h;
        l.back = {S.x + 6, S.y + (touch ? 3 : 2), touch ? 72.0f : 64.0f, bar_h - (touch ? 6 : 4)};
        const float ow = std::ceil(Ui::text_width(kOpenLabel)) + pad, iw = std::ceil(Ui::text_width(kInstallLabel)) + pad;
        l.open = can_open_folder() ? UiRect{S.right() - 6 - ow, l.back.y, ow, l.back.h} : UiRect{S.right(), l.back.y, 0, 0};
        l.install = can_install() ? UiRect{l.open.x - 6 - iw, l.back.y, iw, l.back.h} : UiRect{};
        const float tw = std::ceil(Ui::text_width(kTexturesLabel)) + pad, cw = std::ceil(Ui::text_width(kConvertLabel)) + pad;
        const float left = can_install() ? l.install.x : l.open.x;
        l.convert = can_install() ? UiRect{left - 6 - cw, l.back.y, cw, l.back.h} : UiRect{left, l.back.y, 0, 0};
        l.textures = can_install() ? UiRect{l.convert.x - (l.convert.w > 0 ? 6 : 0) - tw, l.back.y, tw, l.back.h} : UiRect{};
        const float lw = std::ceil(Ui::text_width(kLiveryLabel)) + pad;
        l.livery = can_install() ? UiRect{l.textures.x - 6 - lw, l.back.y, lw, l.back.h} : UiRect{};
        const float strip_h = 26, footer_h = touch ? 0.0f : 16.0f;
        l.strip_y = S.bottom() - footer_h - strip_h;
        const float top = l.bar_bottom + 5, split = std::floor(S.x + S.w * 0.5f);
        l.list = {S.x + 6, top, split - S.x - 9, l.strip_y - top - 5};
        l.details = {split + 3, top, S.right() - 6 - split - 3, l.list.h};
        l.row_h = touch ? 42.0f : 30.0f;
    }

    void render_list(App&, Ui& ui, const std::vector<ModInfo>& mods) {
        rows_.assign(mods.size(), UiRect{});
        toggles_.assign(mods.size(), UiRect{});
        if (mods.empty()) { // no details beside it: the whole width
            const UiRect L{lay_.list.x, lay_.list.y, lay_.details.right() - lay_.list.x, lay_.list.h};
            ui.fill_round(L.x, L.y, L.w, L.h, 5, Color{20, 22, 29});
            float y = std::floor(L.y + L.h / 2 - 30);
            ui.text_center_in(L.x, L.w, y, "No mods installed yet.", colors::kText);
            y += 18;
            const std::string how = can_install() ? "Install one from a .zip file, or copy mod folders into the mods folder."
                                                  : "The browser version cannot install mods yet.";
            for (const std::string& line : Ui::wrap(how, L.w - 24)) {
                ui.text_center_in(L.x, L.w, y, line, colors::kDim);
                y += 11;
            }
            ui.text_center_in(L.x, L.w, y + 6, "A mod is a folder with a mod.ini; see the modding guide.", colors::kDim);
            return;
        }
        const UiRect& L = lay_.list;
        const float rh = lay_.row_h, content = rh * float(mods.size());
        if (follow_sel_) {
            const float top = rh * float(sel_);
            if (top < scroll_) scroll_ = top;
            if (top + rh > scroll_ + L.h) scroll_ = top + rh - L.h;
        }
        scroll_ = std::clamp(scroll_, 0.0f, std::max(0.0f, content - L.h));
        SDL_Rect clip{int(L.x), int(L.y), int(std::ceil(L.w)), int(L.h)};
        SDL_SetRenderClipRect(ui.renderer(), &clip);
        const bool touch = ui.touch();
        for (size_t i = 0; i < mods.size(); ++i) {
            const ModInfo& mod = mods[i];
            const UiRect r{L.x, L.y + rh * float(i) - scroll_, L.w - 6, rh - 4};
            if (r.bottom() < L.y || r.y > L.bottom()) continue;
            rows_[i] = r;
            const bool s = int(i) == sel_;
            ui.fill_round(r.x, r.y, r.w, r.h, touch ? 5.0f : 3.0f,
                          pressed(Target::Row, int(i)) ? Color{62, 70, 100} : s ? colors::kHighlight : Color{24, 26, 34});
            if (s) ui.fill_round(r.x, r.y + 3, 3, r.h - 6, 1.5f, colors::kAccent);
            const float tx = r.x + 10, cy = r.y + r.h / 2;
            toggles_[i] = {tx - 4, r.y, ui.toggle_width() + 8, r.h};
            ui.toggle_pill(tx, cy, mod.active());
            const float x = tx + ui.toggle_width() + 10;
            std::string right;
            if (!mod.cars.empty()) right = std::to_string(mod.cars.size()) + (mod.cars.size() == 1 ? " car" : " cars");
            else if (!mod.wheels.empty())
                right = std::to_string(mod.wheels.size()) + (mod.wheels.size() == 1 ? " wheel" : " wheels");
            else if (!mod.shaders.empty())
                right = std::to_string(mod.shaders.size()) + (mod.shaders.size() == 1 ? " shader pass" : " shader passes");
            else if (mod.texture_count() != 0)
                right = std::to_string(mod.texture_count()) + (mod.texture_count() == 1 ? " texture" : " textures");
            const float rw = right.empty() ? 0 : Ui::text_width(right) + 10;
            ui.text(x, std::floor(cy - 10), Ui::clip(with_version(mod.name, mod.version), r.right() - x - 8 - rw),
                    s ? colors::kAccent : mod.active() ? colors::kText : colors::kDim);
            if (!right.empty()) ui.text_right(r.right() - 8, std::floor(cy - 10), right, colors::kDim);
            const std::string sub = !mod.for_disc              ? "Made for other discs: " + discs_text(mod)
                                    : !mod.description.empty() ? mod.description
                                    : !mod.author.empty()      ? "by " + mod.author
                                                               : mod.id;
            ui.text(x, std::floor(cy + 2), Ui::clip(sub, r.right() - x - 8), colors::kDim);
        }
        SDL_SetRenderClipRect(ui.renderer(), nullptr);
        ui.scrollbar({L.x, L.y, L.w, L.h}, content, scroll_);
    }

    void render_details(App& app, Ui& ui, const ModInfo& mod) {
        const UiRect& D = lay_.details;
        const bool touch = ui.touch();
        ui.fill_round(D.x, D.y, D.w, D.h, 5, Color{20, 22, 29});
        const float x = D.x + 10, w = D.w - 20;
        const float bh = touch ? 32.0f : 20.0f;
        lay_.remove = {x, D.bottom() - bh - 8, std::ceil(Ui::text_width("Remove")) + (touch ? 36.0f : 28.0f), bh};
        const float bottom = lay_.remove.y - 6;
        float y = D.y + 8;
        auto line = [&](const std::string& s, Color c) {
            if (y + Ui::kChar > bottom) return;
            ui.text(x, y, Ui::clip(s, w), c);
            y += 11;
        };
        line(with_version(mod.name, mod.version), colors::kAccent);
        if (!mod.author.empty()) line("by " + mod.author, colors::kDim);
        y += 3;
        std::vector<std::string> desc = Ui::wrap(mod.description, w);
        if (desc.size() > 4) desc.resize(4), desc[3] = Ui::clip(desc[3] + "...", w);
        for (const std::string& d : desc) line(d, colors::kText);
        y += 3;
        std::string what;
        auto count = [&](size_t n, const char* one, const char* many) {
            if (n) what += (what.empty() ? "" : ", ") + std::to_string(n) + (n == 1 ? one : many);
        };
        count(mod.files.size(), " game file", " game files");
        count(mod.cars.size(), " car", " cars");
        count(mod.makers.size(), " maker", " makers");
        count(mod.wheels.size(), " wheel", " wheels");
        count(mod.texture_count(), " texture", " textures");
        count(mod.liveries.size(), " paint or livery", " paints and liveries");
        count(mod.shaders.size(), " shader pass", " shader passes");
        line((what.empty() ? std::string("Nothing to load") : what) + "   priority " + std::to_string(mod.priority) +
                 (!mod.for_disc ? "" : mod.enabled ? "" : "   (off on this disc)"),
             colors::kDim);
        line(mod.discs.empty() ? std::string("For every disc")
                               : "For " + discs_text(mod) + (mod.for_disc ? "" : " (not this disc)"),
             mod.for_disc ? colors::kDim : colors::kBad);
        line("Folder: mods/" + mod.id, colors::kDim);
        // Its shader passes that are not drawn, each with the first of the compiler's messages (all of them in the log).
        if (render::ModShaders* shaders = app.gpu() ? app.gpu()->mod_shaders() : nullptr; shaders && mod.active())
            for (const render::ModShaders::Error& e : shaders->errors()) {
                if (std::find(mod.shaders.begin(), mod.shaders.end(), e.path) == mod.shaders.end()) continue;
                const size_t slash = e.path.find_last_of("/\\");
                const std::string file = slash == std::string::npos ? e.path : e.path.substr(slash + 1);
                line(file + " is not drawn:", colors::kBad);
                line(e.message.substr(0, e.message.find('\n')), colors::kBad);
            }
        if (!mod.cars.empty()) {
            y += 5;
            render_cars(app, ui, mod, x, w, y, bottom);
        }
        if (!mod.wheels.empty()) {
            y += 5;
            render_wheels(app, ui, mod, x, w, y, bottom);
        }
        ui.button(lay_.remove, "Remove", false, pressed(Target::Remove));
    }

    // The mod's cars (mods/<id>/cars/*.ini): what loaded, and why the others did not. The
    // database is reloaded whenever the mod set changes.
    void render_cars(App& app, Ui& ui, const ModInfo& mod, float x, float w, float& y, float bottom) {
        if (!cars_loaded_) {
            cars_loaded_ = true;
            db_ok_ = db_.load(*app.vfs());
            dealer_warnings_.clear();
            if (db_ok_ && !db_.mod_cars().empty())
                if (std::optional<Bytes> mb = app.vfs()->read("menu/gt_mode.mbl")) try {
                        dealer_warnings_ = game::mod_car_dealer_warnings(db_, menu::MblFile::parse(*mb));
                    } catch (const std::exception& e) {
                        LOG_INFO("mods: menu/gt_mode.mbl: %s", e.what());
                    }
        }
        if (y + Ui::kChar > bottom) return;
        ui.text(x, y, mod.active() ? "Cars" : "Cars (the mod is off)", colors::kText);
        y += 12;
        for (const std::string& file : mod.cars) {
            if (y + Ui::kChar > bottom) break;
            const std::string base = file.substr(file.find_last_of('/') + 1);
            std::string err;
            for (const std::string& e : db_.mod_car_errors())
                if (e.rfind(file + ": ", 0) == 0) err = e.substr(file.size() + 2);
            const data::ModCar* car = nullptr;
            for (const data::ModCar& c : db_.mod_cars())
                if (c.file == file) car = &c;
            std::string text = base;
            Color c = colors::kDim;
            if (db_ok_ && car) {
                const data::Car* dc = db_.car(car->label);
                auto sm = dc ? db_.summarize(*dc) : data::CarDatabase::Summary{};
                char buf[200];
                // (The names are game text: UTF-8 for this font.)
                const std::string maker = text::game_text_to_utf8(sm.maker, nullptr);
                const std::string name = text::game_text_to_utf8(sm.name, nullptr);
                std::snprintf(buf, sizeof(buf), "%s %s %u, %s%s %.0f kW %u kg, shell %s", maker.c_str(), name.c_str(),
                              sm.year, sm.drive.c_str(), car->electric ? " EV" : "", sm.power_ps / 1.35962, sm.weight_kg,
                              car->donor.c_str());
                text = buf, c = colors::kGood;
            } else if (db_ok_ && !err.empty()) {
                text = base + ": " + err, c = colors::kBad;
            } else if (db_ok_ && mod.active()) {
                text = base + ": replaced by another mod";
            }
            ui.text(x + 8, y, Ui::clip(text, w - 8), c);
            y += 11;
            if (db_ok_ && car) { // (body textures it draws white; where it is sold)
                for (const std::string& wn : db_.mod_car_warnings()) {
                    if (wn.rfind(file + ": ", 0) != 0 || y + Ui::kChar > bottom) continue;
                    ui.text(x + 16, y, Ui::clip(wn.substr(file.size() + 2), w - 16), colors::kAccent);
                    y += 11;
                }
                for (const auto& [label, wn] : dealer_warnings_) {
                    if (label != car->label || y + Ui::kChar > bottom) continue;
                    ui.text(x + 16, y, Ui::clip(wn, w - 16), colors::kAccent);
                    y += 11;
                }
            }
        }
    }

    // The mod's wheels (mods/<id>/wheels/*.ini, vfs/mod_wheels.h): where each one is sold, or why it
    // does not load.
    void render_wheels(App& app, Ui& ui, const ModInfo& mod, float x, float w, float& y, float bottom) {
        if (y + Ui::kChar > bottom) return;
        ui.text(x, y, mod.active() ? "Wheels" : "Wheels (the mod is off)", colors::kText);
        y += 12;
        for (const std::string& file : mod.wheels) {
            if (y + Ui::kChar > bottom) break;
            const std::string base = file.substr(file.find_last_of('/') + 1);
            const ModWheelDef* d = nullptr;
            for (const ModWheelDef& m : app.vfs()->mod_wheels())
                if (m.file == file) d = &m;
            std::string text = base;
            Color c = colors::kDim;
            if (d && !d->error.empty()) text = base + ": " + d->error, c = colors::kBad;
            else if (d) {
                text = d->label + (d->for_sale ? ", at the wheel shop: " + d->brand : ", for mod cars only");
                c = colors::kGood;
            }
            ui.text(x + 8, y, Ui::clip(text, w - 8), c);
            y += 11;
        }
    }

    void render_progress(Ui& ui) {
        ui.fill(0, 0, ui.width(), ui.height(), Color{0, 0, 0, 150});
        const UiRect& S = ui.safe();
        const float w = std::min(380.0f, S.w - 40), h = 62;
        const UiRect p{std::floor(S.x + (S.w - w) / 2), std::floor(S.y + (S.h - h) / 2), w, h};
        ui.fill_round(p.x, p.y, p.w, p.h, 6, colors::kPanel);
        ui.frame_round(p.x, p.y, p.w, p.h, 6, 1, colors::kOutline);
        const bool reading = job_->stage() == InstallJob::Stage::Reading || job_->stage() == InstallJob::Stage::Planned;
        ui.text(p.x + 14, p.y + 12, Ui::clip((reading ? "Reading " : "Installing ") + job_name_ + "...", w - 28), colors::kText);
        if (!reading) {
            const float v = job_->progress();
            ui.bar(p.x + 14, p.y + 32, w - 70, 8, v, colors::kAccent);
            ui.text_right(p.right() - 14, p.y + 31, std::to_string(int(v * 100)) + "%", colors::kDim);
        } else {
            ui.text(p.x + 14, p.y + 32, "Looking for mods in the archive", colors::kDim);
        }
    }

    void render_confirm(Ui& ui) {
        ui.fill(0, 0, ui.width(), ui.height(), Color{0, 0, 0, 150});
        const UiRect& S = ui.safe();
        const bool touch = ui.touch();
        const float w = std::min(420.0f, S.w - 40), tw = w - 28;
        std::vector<std::string> lines;
        for (const std::string& l : confirm_.lines)
            for (std::string& wl : Ui::wrap(l, tw)) lines.push_back(std::move(wl));
        const float bh = touch ? 32.0f : 22.0f;
        const float h = 14 + 16 + 11 * float(lines.size()) + 12 + bh + 14;
        const UiRect p{std::floor(S.x + (S.w - w) / 2), std::floor(S.y + (S.h - h) / 2), w, h};
        ui.fill_round(p.x, p.y, p.w, p.h, 6, colors::kPanel);
        ui.frame_round(p.x, p.y, p.w, p.h, 6, 1, colors::kOutline);
        float y = p.y + 14;
        ui.text(p.x + 14, y, Ui::clip(confirm_.title, tw), colors::kAccent);
        y += 16;
        for (const std::string& l : lines) {
            ui.text(p.x + 14, y, l, colors::kText);
            y += 11;
        }
        const float bw = std::min(120.0f, (tw - 10) / 2);
        lay_.no = {p.right() - 14 - bw, p.bottom() - 14 - bh, bw, bh};
        lay_.yes = {lay_.no.x - 10 - bw, lay_.no.y, bw, bh};
        const bool danger = confirm_.kind == Confirm::Remove;
        ui.button(lay_.yes, confirm_.yes, confirm_.focus_yes, pressed(Target::Yes), !danger);
        ui.button(lay_.no, "Cancel", !confirm_.focus_yes, pressed(Target::No));
    }

    Target target_at(float x, float y) const {
        if (confirm_) {
            if (lay_.yes.contains(x, y)) return {Target::Yes};
            if (lay_.no.contains(x, y)) return {Target::No};
            return {};
        }
        if (texture_job_) return lay_.stop.w > 0 && lay_.stop.contains(x, y) ? Target{Target::Stop} : Target{};
        if (job_) return {};
        if (tools_) {
            if (lay_.livery.contains(x, y)) return {Target::Livery};
            if (lay_.textures.contains(x, y)) return {Target::Textures};
            if (lay_.convert.contains(x, y)) return {Target::Convert};
            return {Target::CloseTools};
        }
        if (sport_ && lay_.tools.contains(x, y)) return {Target::Tools};
        if (const HitArea* h = sport_ ? tabs_.at(x, y) : nullptr) return {Target::Shop, h->arg};
        if (sport_ && !rows_.empty() && lay_.turn.contains(x, y)) return {Target::Toggle, sel_};
        if (lay_.back.contains(x, y)) return {Target::Back};
        if (lay_.install.w > 0 && lay_.install.contains(x, y)) return {Target::Install};
        if (lay_.open.w > 0 && lay_.open.contains(x, y)) return {Target::Open};
        if (lay_.textures.w > 0 && lay_.textures.contains(x, y)) return {Target::Textures};
        if (lay_.livery.w > 0 && lay_.livery.contains(x, y)) return {Target::Livery};
        if (lay_.convert.w > 0 && lay_.convert.contains(x, y)) return {Target::Convert};
        if (!rows_.empty() && lay_.remove.contains(x, y)) return {Target::Remove};
        if (lay_.list.contains(x, y))
            for (size_t i = 0; i < rows_.size(); ++i) {
                if (rows_[i].w <= 0 || !rows_[i].contains(x, y)) continue;
                return {toggles_[i].contains(x, y) ? Target::Toggle : Target::Row, int(i)};
            }
        return {};
    }

    // --- Gran Turismo 3: Sport's look (mockup approved 2026-12-27) ---

    static constexpr Target::Kind kToolTargets[3] = {Target::Livery, Target::Textures, Target::Convert};

    bool under(const UiRect& d) const { // the mouse over a box (design units)
        float x = 0, y = 0;
        return hover_.hover_pos(x, y) && sport::window_rect(sv_, d).contains(x, y);
    }
    UiRect sport_button(Ui& ui, const UiRect& d, std::string_view label, bool main, bool focus = false) {
        sport::button(ui, sv_, d, label, main, focus || under(d));
        return sport::window_rect(sv_, d);
    }
    // What a mod adds, in a few words.
    static std::string adds(const ModInfo& mod) {
        std::string out;
        auto count = [&](size_t n, const char* one, const char* many) {
            if (n) out += (out.empty() ? "" : ", ") + std::to_string(n) + " " + (n == 1 ? one : many);
        };
        count(mod.courses.size(), "course", "courses");
        count(mod.cars.size(), "car", "cars");
        count(mod.events.size(), "event", "events");
        count(mod.liveries.size(), "livery", "liveries");
        count(mod.wheels.size(), "wheel", "wheels");
        count(mod.texture_count(), "texture", "textures");
        count(mod.shaders.size(), "picture effect", "picture effects");
        if (out.empty()) count(mod.files.size(), "game file", "game files");
        return out.empty() ? "Nothing to load" : out;
    }
    static std::string stem(const std::string& path) {
        const std::string f = path.substr(path.find_last_of('/') + 1);
        return f.substr(0, f.find_last_of('.'));
    }

    void render_sport(App& app, Ui& ui) {
        using namespace sport;
        ui.clear();
        g_pixel = 1.0f / ui_font::pixels_per_unit(ui.renderer());
        float ex = 0, ey = 0;
        sv_ = fit_view(ui, &ex, &ey);
        const View& v = sv_;
        page_back(app, ui, v, dt_, kModShopTab);
        lay_ = {};
        const auto& mods = app.vfs()->player_mods();
        const int n = int(mods.size());
        sel_ = std::clamp(sel_, 0, std::max(0, n - 1));
        const auto on = std::count_if(mods.begin(), mods.end(), [](const ModInfo& m) { return m.active(); });
        heading(ui, v, "MOD SHOP", "Installed \xe2\x80\xba " + (n ? std::to_string(on) + " of " + std::to_string(n) + " on" : std::string("No mods yet")) + (app.mods_off() ? " (mods are off until the next start)" : ""), 1);
        supported_.draw(ui, v, 1920 + ex - 44, 132, true);
        tabs_.clear();
        tabs(ui, v, 254, {"CARS", "TRACKS", "INSTALLED"}, 2, tabs_, 1);
        const float bottom = 1080 + ey - 82, pw = 724, lw = 1920 + ex - 88 - 28 - pw, buttons = bottom - 76;

        // The list.
        constexpr float kRow = 72, kBox = 290, kTop = kBox + 44;
        const UiRect box{44, kBox, lw, buttons - 24 - kBox};
        glass(ui, v, box);
        rows_.assign(mods.size(), UiRect{});
        toggles_.assign(mods.size(), UiRect{});
        lay_.row_h = v.s(kRow);
        lay_.list = window_rect(v, {44, kTop, lw, box.y + box.h - kTop});
        const float ax = 44 + lw * 0.6f, tx = 44 + lw - 124;
        if (n) {
            body(ui, v, FontFace::Wide, 12, 72, kBox + 28, "MOD", kDisc);
            body(ui, v, FontFace::Wide, 12, ax, kBox + 28, "ADDS", kDisc);
            body(ui, v, FontFace::Wide, 12, tx + 16, kBox + 28, "ON", kDisc);
            const float content = lay_.row_h * float(n);
            if (follow_sel_) scroll_ = std::clamp(scroll_, lay_.row_h * float(sel_ + 1) - lay_.list.h, lay_.row_h * float(sel_));
            scroll_ = std::clamp(scroll_, 0.0f, std::max(0.0f, content - lay_.list.h));
            const SDL_Rect clip{int(lay_.list.x), int(lay_.list.y), int(std::ceil(lay_.list.w)), int(std::ceil(lay_.list.h))};
            SDL_SetRenderClipRect(ui.renderer(), &clip);
            const float cy = kTop + float(sel_) * kRow - scroll_ / v.k;
            if (sel_ != cur_sel_ || std::abs(cy - cur_y_) > 0.5f) cur_.to(48, cy + 2, lw - 8, kRow - 5, 0, u32(sel_ + 1) * 2654435761u, cur_sel_ >= 0);
            cur_sel_ = sel_, cur_y_ = cy;
            cur_.step(std::min(dt_, 0.05f));
            cur_.draw(ui.renderer(), v, 1);
            for (int i = 0; i < n; ++i) {
                const ModInfo& mod = mods[size_t(i)];
                const float y = kTop + float(i) * kRow - scroll_ / v.k;
                if (y + kRow < kTop || y > box.y + box.h) continue;
                const UiRect row{44, y, lw, kRow - 1};
                rows_[size_t(i)] = window_rect(v, row);
                toggles_[size_t(i)] = window_rect(v, {tx - 14, y, 90, kRow - 1});
                const bool s = i == sel_;
                if (!s) ui.fill(v.x(44), v.y(y + kRow - 1), v.s(lw), std::max(1.0f, v.s(1)), kLine);
                if (!s && under(row)) glass(ui, v, row, Color{255, 255, 255, 14});
                title(ui, v, 28, 72, y + 45, mod.name, s || mod.active() ? Color{255, 255, 255} : kDisc, ax - 72 - 24);
                body(ui, v, FontFace::Wide, 11.5f, ax, y + 41, capitals(mod.for_disc ? adds(mod) : "For other discs"), s ? Color{255, 227, 216} : kDisc, tx - ax - 24);
                sport::toggle(ui, v, tx, y + kRow / 2, mod.active(), s);
            }
            SDL_SetRenderClipRect(ui.renderer(), nullptr);
            if (content > lay_.list.h) {
                const float h = lay_.list.h * lay_.list.h / content;
                ui.fill(lay_.list.right() - v.s(5), lay_.list.y + (lay_.list.h - h) * scroll_ / (content - lay_.list.h), v.s(4), h, Color{255, 255, 255, 70});
            }
        } else {
            title(ui, v, 40, 84, 420, "No mods installed yet", kCream);
            body(ui, v, FontFace::Body, 24, 86, 468, "Get cars and tracks from the other two tabs, or install a .zip file of your own.", kInk, lw - 90);
            body(ui, v, FontFace::Body, 20, 86, 504, "A mod folder can also be copied into the mods folder; see the modding guide.", kDim, lw - 90);
        }
        const float bw = (lw - 28) / 3;
        lay_.install = sport_button(ui, {44, buttons, bw + 80, 76}, "INSTALL A MOD (.ZIP)", true);
        lay_.open = sport_button(ui, {44 + bw + 94, buttons, bw - 40, 76}, "OPEN FOLDER", false);
        lay_.tools = sport_button(ui, {44 + bw * 2 + 68, buttons, bw - 40, 76}, "MORE TOOLS", false);
        if (!message_.empty()) body(ui, v, FontFace::Body, 19, 46, bottom + 24, message_, message_bad_ ? Color{255, 130, 110} : Color{120, 220, 120}, 1920 + ex - 92);
        render_sport_mod(app, ui, {44 + lw + 28, kBox, pw, bottom - kBox}, n ? &mods[size_t(sel_)] : nullptr);
        prompts(ui, v, ey, n ? "{Up/Down} Mod    {Cross} On, off    {Square} Remove    {Start} Install    {Select} Open folder    {Circle} More tools    {L1} {R1} Tab    {Triangle} Back"
                             : "{Start} Install    {Select} Open folder    {Circle} More tools    {L1} {R1} Tab    {Triangle} Back");

        if (tools_) render_sport_tools(ui);
        if (job_ || texture_job_) render_sport_progress(ui);
        if (confirm_) {
            const UiRect d = dialog(ui, v, confirm_.title, confirm_.lines, 90);
            const float w = 300, y = d.y + d.h - 104;
            lay_.no = sport_button(ui, {d.x + d.w - 60 - w, y, w, 64}, "CANCEL", !confirm_.focus_yes, !confirm_.focus_yes);
            lay_.yes = sport_button(ui, {d.x + d.w - 74 - w * 2, y, w, 64}, capitals(confirm_.yes), confirm_.focus_yes, confirm_.focus_yes);
        }
    }

    // The chosen mod: its course's logo and map or its car, what it is and adds, who made it, and what did not load.
    void render_sport_mod(App& app, Ui& ui, const UiRect& d, const ModInfo* mod) {
        using namespace sport;
        const View& v = sv_;
        glass(ui, v, d);
        if (!mod) return;
        const float x = d.x + 38, w = d.w - 76, by = d.y + d.h - 80;
        float y = d.y;
        if (mod->active() && (!mod->courses.empty() || !mod->cars.empty())) {
            glass(ui, v, {d.x, d.y, d.w, 250}, Color{33, 28, 29});
            if (!mod->courses.empty()) {
                const std::string c = stem(mod->courses.front());
                art_.course_logo(app, c, SDL_FRect{v.x(d.x + 36), v.y(d.y + 60), v.s(300), v.s(130)});
                art_.course_map(app, c, SDL_FRect{v.x(d.x + 390), v.y(d.y + 18), v.s(300), v.s(214)});
            } else {
                art_.car_icon(app, stem(mod->cars.front()), SDL_FRect{v.x(d.x + d.w / 2 - 190), v.y(d.y + 24), v.s(380), v.s(202)});
            }
            y += 250;
        }
        title(ui, v, 44, x - 2, y + 62, mod->name, kCream, w);
        std::string state = mod->version.empty() ? "" : "VERSION " + capitals(mod->version) + " \xc2\xb7 ";
        state += !mod->for_disc ? "FOR OTHER DISCS" : mod->enabled ? "ON" : "OFF";
        body(ui, v, FontFace::Wide, 13, x, y + 92, state, kAmber, w);
        y += 132;
        auto lines = [&](const std::string& s, float em, float lead, size_t most, Color c) {
            std::vector<std::string> l = wrap(v, FontFace::Body, em, s, w);
            if (l.size() > most) l.resize(most), l.back() += "...";
            for (const std::string& k : l) {
                if (y > by - 14) return;
                body(ui, v, FontFace::Body, em, x, y, k, c, w), y += lead;
            }
        };
        auto part = [&](const char* head, const std::string& s, size_t most) {
            if (s.empty() || y > by - 50) return;
            y += 14;
            body(ui, v, FontFace::Wide, 12, x, y, head, Color{255, 106, 58});
            y += 28;
            lines(s, 20, 27, most, kInk);
        };
        lines(mod->description, 20, 28, 4, Color{214, 210, 206});
        part("ADDS", adds(*mod) + (mod->for_disc || mod->discs.empty() ? "" : ", for " + discs_text(*mod) + " discs"), 2);
        const std::string wrong = problems(app, *mod);
        part("DID NOT LOAD", wrong, 3);
        part("MADE BY", mod->author, wrong.empty() ? 3 : 1);
        part("FOLDER", "mods/" + mod->id, 1);
        const float bw = (w - 14) / 2;
        lay_.turn = sport_button(ui, {x - 2, by, bw, 58}, mod->enabled ? "TURN OFF" : "TURN ON", true);
        lay_.remove = sport_button(ui, {x + bw + 12, by, bw, 58}, "REMOVE", false);
    }

    // Why some of a mod's cars or wheels are not in the game.
    std::string problems(App& app, const ModInfo& mod) {
        std::string out;
        auto add = [&](const std::string& file, const std::string& why) { out += (out.empty() ? "" : "; ") + stem(file) + ": " + why; };
        // (its picture effects that do not compile, each with the first of the compiler's messages)
        if (render::ModShaders* shaders = app.gpu() ? app.gpu()->mod_shaders() : nullptr; shaders && mod.active())
            for (const render::ModShaders::Error& err : shaders->errors())
                if (std::find(mod.shaders.begin(), mod.shaders.end(), err.path) != mod.shaders.end())
                    add(err.path, err.message.substr(0, err.message.find('\n')));
        if (mod.cars.empty() && mod.wheels.empty()) return out;
        if (!cars_loaded_) cars_loaded_ = true, db_ok_ = db_.load(*app.vfs());
        for (const std::string& file : mod.cars)
            for (const std::string& e : db_.mod_car_errors())
                if (e.rfind(file + ": ", 0) == 0) add(file, e.substr(file.size() + 2));
        for (const std::string& file : mod.wheels)
            for (const ModWheelDef& m : app.vfs()->mod_wheels())
                if (m.file == file && !m.error.empty()) add(file, m.error);
        return out;
    }

    void render_sport_tools(Ui& ui) {
        using namespace sport;
        const View& v = sv_;
        static constexpr const char* kTools[3][2] = {{"NEW LIVERY", "Paint a car your own way."},
                                                     {"SAVE TEXTURES", "Every picture on the disc, as PNG files to make a texture pack from."},
                                                     {"PCSX2 PACK", "Use a texture pack made for the PCSX2 emulator."}};
        const UiRect d = dialog(ui, v, "MORE TOOLS", {}, 280);
        UiRect* const at[3] = {&lay_.livery, &lay_.textures, &lay_.convert};
        for (int i = 0; i < 3; ++i) {
            const float y = d.y + 140 + float(i) * 88;
            const UiRect row{d.x + 50, y, d.w - 100, 80};
            const bool on = i == tools_sel_;
            glass(ui, v, row, on ? kRed : under(row) ? Color{255, 255, 255, 34} : Color{255, 255, 255, 16});
            title(ui, v, 28, d.x + 74, y + 50, kTools[i][0], Color{255, 255, 255});
            body(ui, v, FontFace::Body, 20, d.x + 330, y + 47, kTools[i][1], on ? Color{255, 255, 255} : kDim, d.w - 400);
            *at[i] = window_rect(v, row);
        }
        body(ui, v, FontFace::Wide, 14, d.x + 60, d.y + d.h - 26, "{Cross} Open    {Triangle} Close", kDim);
    }

    void render_sport_progress(Ui& ui) {
        using namespace sport;
        const View& v = sv_;
        const bool textures = texture_job_ != nullptr;
        const bool reading = !textures && (job_->stage() == InstallJob::Stage::Reading || job_->stage() == InstallJob::Stage::Planned);
        const float p = textures ? texture_job_->progress() : reading ? 0 : job_->progress();
        const UiRect d = dialog(ui, v, textures ? "SAVING TEXTURES" : reading ? "READING THE MOD" : "INSTALLING",
                                {textures ? (texture_job_->cancelled() ? "Stopping..." : "The disc's pictures, saved as PNG files.") : job_name_}, textures ? 130 : 50);
        const float y = d.y + 192;
        ui.fill(v.x(d.x + 60), v.y(y), v.s(d.w - 120), v.s(8), Color{68, 60, 60});
        ui.fill(v.x(d.x + 60), v.y(y), v.s((d.w - 120) * p), v.s(8), kRed);
        if (!reading) text_right(ui, v, FontFace::Body, 20, d.x + d.w - 60, y - 14, std::to_string(int(p * 100)) + "%", kAmber);
        if (textures && !texture_job_->cancelled()) lay_.stop = sport_button(ui, {d.x + d.w - 360, d.y + d.h - 88, 300, 60}, "STOP", true);
    }

    bool sport_ = false, tools_ = false;
    int tools_sel_ = 0, cur_sel_ = -1;
    float dt_ = 0, cur_y_ = 0;
    sport::View sv_;
    sport::Shard cur_;
    sport::SupportedBy supported_;
    HitList tabs_;       // the shop's tabs (its other two)
    PointerInput hover_; // (where the mouse is; clicks go through gesture_)
    PickerArt art_;

    Layout lay_;
    std::vector<UiRect> rows_, toggles_; // last frame's, for taps
    Gesture gesture_;
    Target press_;
    float scroll_ = 0, press_scroll_ = 0;
    bool follow_sel_ = true;
    int sel_ = 0;
    bool rescan_ = false;
    bool env_done_ = false;

    std::shared_ptr<PickSlot> pick_;
    std::unique_ptr<InstallJob> job_;
    std::unique_ptr<TextureJob> texture_job_;
    bool pack_pick_ = false; // the PCSX2 pack's folder picker is open
    bool scripted_ = false;  // GT3R_SAVE_TEXTURES started the save
    std::string job_name_;
    Confirm confirm_;
    std::string message_;
    bool message_bad_ = false;

    data::CarDatabase db_;
    std::vector<std::pair<std::string, std::string>> dealer_warnings_; // (game::mod_car_dealer_warnings)
    bool cars_loaded_ = false, db_ok_ = false;
};

} // namespace

std::unique_ptr<Screen> make_mods_screen() { return std::make_unique<ModsScreen>(); }

GT3R_REGISTER_PLAYER_SCREEN(mods, "mods", "Mods", "Install, turn on and off, or remove mods.", 5,
                            [] { return make_mods_screen(); });

} // namespace gt3r
