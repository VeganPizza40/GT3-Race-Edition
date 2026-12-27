// Race Edition's race weekend (docs/race-edition/PHASE5.md 5.2): the free sessions before a Quick race custom race. Practice
// (timed; it starts by itself when the race menu first opens, and sets no grid) then qualifying (the race menu's QUALIFY:
// timed, or untimed as GT3's; it sets the grid), each once, then the race. A timed session's calls come on the event display:
// the minutes at its start, 5 and 1 minutes left, then the chequered flag: the player's lap in progress finishes the session
// (or 3 minutes after the flag, a car left in the pits).

#include "app/screen_race_impl.h"
#include "base/log.h"

namespace gt3r::race_screen {

void RaceScreen::weekend_session_start() {
    if (practice_minutes_ <= 0 && qualifying_minutes_ <= 0 && !launch_.request.qualifying) {
        session_ = Session::None;
        session_limit_s_ = -1;
        return;
    }
    const Session was = session_;
    session_ = practice_minutes_ > 0 && !practice_done_ ? Session::Practice : Session::Qualifying;
    const int minutes = session_ == Session::Practice ? practice_minutes_ : qualifying_minutes_;
    session_limit_s_ = minutes > 0 ? minutes * 60.0 : -1;
    session_calls_ = 0;
    flag_at_s_ = -1;
    session_over_ = false;
    if (was != session_) reset_session_best(); // (each session's own P.P. and fastest laps)
    LOG_INFO("Race: weekend %s, %s", session_ == Session::Practice ? "practice" : "qualifying",
             minutes > 0 ? (std::to_string(minutes) + " minutes").c_str() : "untimed");
}

void RaceScreen::weekend_session_step() {
    if (session_ == Session::None || session_limit_s_ < 0 || replaying_ || session_over_) return;
    const double t = race_time_, left = session_limit_s_ - t;
    auto call = [&](int n, const std::string& text) {
        if (session_calls_ >= n) return;
        session_calls_ = n;
        post_info(text);
    };
    if (left <= 300 && session_limit_s_ > 300) call(1, "5 minutes left");
    if (left <= 60 && session_limit_s_ > 60) call(2, "1 minute left");
    if (left <= 0 && flag_at_s_ < 0) {
        flag_at_s_ = t;
        call(3, "Chequered flag: finish your lap");
        LOG_INFO("Race: weekend session flag at %.1f s", t);
    }
    if (flag_at_s_ < 0) return;
    if (solo_field_)
        for (const RaceField::CarCrossing& x : solo_field_->last_crossings())
            if (x.car == -1 && x.crossing.line && x.crossing.ms >= std::llround(flag_at_s_ * 1000.0)) session_over_ = true;
    if (t - flag_at_s_ >= 180) session_over_ = true;
    if (session_over_) LOG_INFO("Race: weekend session over at %.1f s", t);
}

bool RaceScreen::weekend_session_end() {
    const bool practice = session_ == Session::Practice;
    if (practice) practice_done_ = true;
    else if (session_ == Session::Qualifying) qualifying_done_ = practice_minutes_ > 0; // (without practice it can be run again)
    session_limit_s_ = -1;
    return practice;
}

} // namespace gt3r::race_screen
