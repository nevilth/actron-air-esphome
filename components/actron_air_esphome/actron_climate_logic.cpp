// Actron keypad climate: command logic. See actron_climate_logic.h.
//
// Part of the actron_air_esphome component, which started as
// johnf/actron-air-esphome (MIT licence, Copyright (c) 2025 John Ferlito;
// see LICENSE in this folder).

#include "actron_climate_logic.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace actron_logic {

namespace {

// Wrap-safe "a is at or after b" for millisecond counters.
bool at_or_after(uint32_t a, uint32_t b) { return static_cast<int32_t>(a - b) >= 0; }

bool is_running_mode(Mode m) { return m == Mode::COOL || m == Mode::HEAT || m == Mode::AUTO; }

std::string fmt_setpoint(float c) {
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(c));
  return buf;
}

std::string plural(int n, const char *word) {
  return std::to_string(n) + " " + word + (n == 1 ? "" : "es");
}

}  // namespace

bool any_light(const Lights &l) {
  return l.cool || l.heat || l.auto_mode || l.fan_low || l.fan_mid || l.fan_high || l.fan_cont;
}

Mode decode_mode(const Lights &l) {
  const int lit = int(l.cool) + int(l.heat) + int(l.auto_mode);
  if (lit > 1) return Mode::UNKNOWN;
  if (l.cool) return Mode::COOL;
  if (l.heat) return Mode::HEAT;
  if (l.auto_mode) return Mode::AUTO;
  if (l.fan_low || l.fan_mid || l.fan_high || l.fan_cont) return Mode::FAN_ONLY;
  return Mode::OFF;
}

Fan decode_fan(const Lights &l) {
  const int speeds = int(l.fan_low) + int(l.fan_mid) + int(l.fan_high);
  if (speeds == 3) return l.fan_cont ? Fan::ESP_CONT : Fan::ESP;
  if (speeds == 0) return l.fan_cont ? Fan::UNKNOWN : Fan::NONE;
  if (speeds != 1) return Fan::UNKNOWN;
  if (l.fan_low) return l.fan_cont ? Fan::LOW_CONT : Fan::LOW;
  if (l.fan_mid) return l.fan_cont ? Fan::MEDIUM_CONT : Fan::MEDIUM;
  return l.fan_cont ? Fan::HIGH_CONT : Fan::HIGH;
}

const char *mode_name(Mode m) {
  switch (m) {
    case Mode::OFF: return "off";
    case Mode::COOL: return "cool";
    case Mode::HEAT: return "heat";
    case Mode::AUTO: return "auto";
    case Mode::FAN_ONLY: return "fan_only";
    case Mode::UNKNOWN: break;
  }
  return "unknown";
}

const char *fan_name(Fan f) {
  switch (f) {
    case Fan::NONE: return "none";
    case Fan::LOW: return "low";
    case Fan::MEDIUM: return "medium";
    case Fan::HIGH: return "high";
    case Fan::ESP: return "esp";
    case Fan::LOW_CONT: return "low cont";
    case Fan::MEDIUM_CONT: return "medium cont";
    case Fan::HIGH_CONT: return "high cont";
    case Fan::ESP_CONT: return "esp cont";
    case Fan::UNKNOWN: break;
  }
  return "unknown";
}

const char *button_name(Button b) {
  switch (b) {
    case Button::POWER: return "Power";
    case Button::MODE: return "Mode";
    case Button::FAN: return "Fan";
    case Button::TEMP_UP: return "Temp Up";
    case Button::TEMP_DOWN: return "Temp Down";
  }
  return "?";
}

const char *raw_press_cancel_name(int idx) {
  static const char *const names[] = {"Power", "Mode", "Fan", "Temp Up", "Temp Down",
                                      "Timer", "Timer Up", "Timer Down"};
  if (idx < 0 || idx > 7) return nullptr;
  return names[idx];
}

Change compare_seen(const Seen &before, const Seen &after) {
  Change c;
  c.mode = before.mode != after.mode;
  c.fan = before.fan != Fan::NONE && after.fan != Fan::NONE && before.fan != after.fan;
  if (before.sp_known && after.sp_known) {
    c.sp_up = after.sp > before.sp + 0.04f;
    c.sp_down = after.sp < before.sp - 0.04f;
  }
  return c;
}

bool press_explains(Button b, const Seen &before, const Seen &after, const Change &c) {
  switch (b) {
    case Button::POWER:
      return !c.sp_up && !c.sp_down;
    case Button::MODE:
      // Mode cycles cool / heat / auto (and may leave fan-only) and may change
      // the fan. It never switches the unit on or off, and never moves the
      // setpoint: cool -> heat kept 22.0 (7 Dec 09:11), heat -> cool kept 23.0
      // (22 Nov), so the setpoint is shared across modes (Nevil, 7 Dec 2026).
      if (c.sp_up || c.sp_down) return false;
      return !(c.mode && (before.mode == Mode::OFF || after.mode == Mode::OFF));
    case Button::FAN:
      return !c.mode && !c.sp_up && !c.sp_down;
    case Button::TEMP_UP:
      return !c.mode && !c.fan && !c.sp_down;
    case Button::TEMP_DOWN:
      return !c.mode && !c.fan && !c.sp_up;
  }
  return false;
}

bool power_press_explains(bool turning_on, const Seen &before, const Seen &after, const Change &c) {
  // Power never moves the setpoint (23.0 before and after power-on, 7 Dec
  // 09:05 and 09:11). A wall Temp press 3 s after our power-on (09:11:08)
  // was missed while this allowed it (Nevil, 7 Dec 2026).
  if (c.sp_up || c.sp_down) return false;
  if (!c.mode) return true;
  if (turning_on) return after.mode != Mode::OFF;
  return before.mode != Mode::OFF;
}

const char *guess_button(const Seen &before, const Seen &after, const Change &c) {
  if (c.mode) return (before.mode == Mode::OFF || after.mode == Mode::OFF) ? "Power" : "Mode";
  if (c.fan) return "Fan";
  if (c.sp_up) return "Temp Up";
  if (c.sp_down) return "Temp Down";
  return "change";
}

float clamp_setpoint(float c) {
  if (std::isnan(c)) return SETPOINT_MIN;
  if (c < SETPOINT_MIN) c = SETPOINT_MIN;
  if (c > SETPOINT_MAX) c = SETPOINT_MAX;
  return std::round(c / SETPOINT_STEP) * SETPOINT_STEP;
}

std::string describe_target(const Target &t) {
  std::string s;
  if (t.has_mode) s += mode_name(t.mode);
  if (t.has_setpoint) {
    if (!s.empty()) s += " ";
    s += fmt_setpoint(t.setpoint);
  }
  if (t.has_fan) {
    if (!s.empty()) s += " ";
    s += std::string("fan ") + fan_name(t.fan);
  }
  return s;
}

// ---------------------------------------------------------------------------

void CommandMachine::request(const Target &t, uint32_t now_ms) {
  if (active_) {
    replaced_ = describe_target(target_);
  } else {
    presses_ = 0;
    report_start_ms_ = now_ms;
    replaced_.clear();
    // The watch starts from the lights at the first step.
    base_valid_ = false;
    cand_valid_ = false;
  }

  // Start from the pending target (or what was kept for the next start) and
  // lay the new fields over it.
  Target merged = active_ ? target_ : carry_;
  if (t.has_mode) { merged.has_mode = true; merged.mode = t.mode; }
  if (t.has_setpoint) { merged.has_setpoint = true; merged.setpoint = clamp_setpoint(t.setpoint); }
  if (t.has_fan) { merged.has_fan = true; merged.fan = t.fan; }
  if (merged.has_setpoint) merged.setpoint = clamp_setpoint(merged.setpoint);

  target_ = merged;
  carry_ = Target{};
  active_ = true;
  start_ms_ = now_ms;
  power_on_presses_ = 0;
  power_off_presses_ = 0;
  mode_presses_ = 0;
  fan_presses_ = 0;
  fan_from_off_presses_ = 0;
  fan_loop_mode_ = Mode::UNKNOWN;
  fan_wait_valid_ = false;
  temp_presses_ = 0;
  temp_limit_ = -1;
  wake_presses_ = 0;
}

Action CommandMachine::step(const Lights &l, const Inputs &in) {
  if (!active_) return Action{};

  // A manual change wins over the request (Nevil, 7 Dec 2026).
  const Action w = watch_(l, in);
  if (w.kind != ActionKind::IDLE) return w;

  if (!at_or_after(start_ms_ + settings_.command_timeout_ms, in.now_ms)) {
    std::string why = "timed out after " + std::to_string(settings_.command_timeout_ms / 1000) + " s";
    if (!in.queue_idle) {
      why += ", press queue still busy";
    } else if (!at_or_after(in.last_frame_ms + 5000, in.now_ms)) {
      why += ", no keypad frames for " + std::to_string((in.now_ms - in.last_frame_ms) / 1000) + " s";
    } else {
      why += ", unit showing " + std::string(mode_name(decode_mode(l)));
    }
    return fail_(why, in);
  }

  // Pacing: the queue must be idle (this also waits for manual presses),
  // then the settle time must pass after our own press, then a keypad frame
  // newer than that must have arrived, so every decision uses fresh lights.
  if (!in.queue_idle) {
    idle_valid_ = false;
    return wait_();
  }
  if (!idle_valid_) {
    idle_valid_ = true;
    idle_since_ms_ = in.now_ms;
  }
  const uint32_t ready = idle_since_ms_ + (pressed_ ? settings_.settle_ms : 0);
  if (!at_or_after(in.now_ms, ready)) return wait_();
  if (!at_or_after(in.last_frame_ms, ready + 1)) return wait_();
  // "E5P" on the display: the unit ignores a Fan press now, and the setpoint
  // is hidden (a Temp press would be taken as a wake press). Wait it out; the
  // command timeout covers a display that never clears.
  if (l.display_esp) return wait_();
  pressed_ = false;

  return decide_(l, in);
}

Action CommandMachine::decide_(const Lights &l, const Inputs &in) {
  const Mode m = decode_mode(l);
  if (m == Mode::UNKNOWN) return wait_();  // more than one mode light: re-read; the timeout covers a stuck state

  // A Fan press must not change the mode; stop rather than chase it.
  if (fan_presses_ > 0 && m != fan_loop_mode_) {
    return fail_(std::string("wanted fan ") + fan_name(target_.fan) + ", Fan press changed the mode from " +
                     mode_name(fan_loop_mode_) + " to " + mode_name(m),
                 in);
  }

  // 1. Mode. No mode in the request means keep the current one.
  const Mode want = target_.has_mode ? target_.mode : m;

  if (want == Mode::OFF) {
    if (m == Mode::OFF) return finish_ok_(l, in, false);
    return off_step_(m, in, "off");
  }

  if (want == Mode::FAN_ONLY) {
    // Fan-only is reached by pressing Fan with the unit off (Nevil's
    // recollection, brief 4.2; to be confirmed in the phase 4 tests).
    if (is_running_mode(m)) {
      if (fan_from_off_presses_ > 0) {
        return fail_(std::string("wanted fan_only, Fan from off started ") + mode_name(m), in);
      }
      return off_step_(m, in, "fan_only");
    }
    if (m == Mode::OFF) {
      if (power_recent_(in)) return wait_();
      if (fan_from_off_presses_ > 0) return fail_("wanted fan_only, still off after a Fan press", in);
      fan_from_off_presses_++;
      return power_press_(Button::FAN, WANT_ALWAYS, in);
    }
    // m == FAN_ONLY: go on to the fan speed.
  } else {
    // Cool, heat or auto.
    if (m == Mode::OFF) {
      if (power_recent_(in)) return wait_();
      if (power_on_presses_ >= MAX_POWER_PRESSES) {
        return fail_(std::string("wanted ") + mode_name(want) + ", still off after " +
                         plural(power_on_presses_, "Power press"),
                     in);
      }
      power_on_presses_++;
      return power_press_(Button::POWER, WANT_ON, in);
    }
    if (m == Mode::FAN_ONLY) {
      // How the unit leaves fan-only is not known yet (brief 4.2): try one
      // Mode press, then report rather than guess (Nevil, 21 Nov 2026).
      if (mode_presses_ >= 1) {
        return fail_(std::string("wanted ") + mode_name(want) + ", still fan_only after " +
                         plural(mode_presses_, "press") + " (fan-only exit not known)",
                     in);
      }
      mode_presses_++;
      return press_(Button::MODE, WANT_ALWAYS);
    }
    if (m != want) {
      if (mode_presses_ >= settings_.max_mode_presses) {
        return fail_(std::string("wanted ") + mode_name(want) + ", still " + mode_name(m) + " after " +
                         plural(mode_presses_, "press"),
                     in);
      }
      mode_presses_++;
      return press_(Button::MODE, WANT_ALWAYS);
    }
  }

  // 2. Fan speed (in cool / heat / auto or fan-only). With no fan light lit
  // (start sequence, or no demand) a Fan press cannot be checked, so the fan
  // waits: the setpoint goes first, then up to fan_wait_ms for a fan light.
  bool fan_deferred = false;
  if (target_.has_fan) {
    const Fan f = decode_fan(l);
    if (f == Fan::NONE) {
      if (!fan_wait_valid_) {
        fan_wait_valid_ = true;
        fan_wait_since_ms_ = in.now_ms;
      }
      fan_deferred = true;
    } else if (f != target_.fan) {
      if (fan_presses_ >= MAX_FAN_PRESSES) {
        return fail_(std::string("wanted fan ") + fan_name(target_.fan) + ", still " + fan_name(f) + " after " +
                         plural(fan_presses_, "press"),
                     in);
      }
      if (fan_presses_ == 0) fan_loop_mode_ = m;
      fan_presses_++;
      return press_(Button::FAN, WANT_ALWAYS);
    }
  }

  // 3. Setpoint (cool / heat / auto only; otherwise kept for the next start).
  if (target_.has_setpoint && is_running_mode(m)) {
    const float want_sp = target_.setpoint;
    if (!l.setpoint_shown) {
      // The keypad shows the setpoint on the first Temp press (brief 4.2).
      // If that press changes it after all, the loop below corrects it; the
      // direction is towards the side of the range the target lies in.
      if (wake_presses_ >= 1) {
        return fail_("wanted " + fmt_setpoint(want_sp) + ", setpoint not shown after a Temp press", in);
      }
      wake_presses_++;
      const float mid = (SETPOINT_MIN + SETPOINT_MAX) / 2.0f;
      return press_(want_sp >= mid ? Button::TEMP_UP : Button::TEMP_DOWN, WANT_ALWAYS);
    }
    const float cur = l.setpoint;
    const long steps = std::lround((want_sp - cur) / SETPOINT_STEP);
    if (steps != 0) {
      if (temp_limit_ < 0) temp_limit_ = static_cast<int>(std::labs(steps)) + 2;
      if (temp_presses_ >= temp_limit_) {
        return fail_("wanted " + fmt_setpoint(want_sp) + ", setpoint " + fmt_setpoint(cur) + " after " +
                         plural(temp_presses_, "press"),
                     in);
      }
      // Never press past the ends of the range.
      if (steps > 0 && cur >= SETPOINT_MAX) {
        return fail_("wanted " + fmt_setpoint(want_sp) + ", setpoint already at the maximum", in);
      }
      if (steps < 0 && cur <= SETPOINT_MIN) {
        return fail_("wanted " + fmt_setpoint(want_sp) + ", setpoint already at the minimum", in);
      }
      temp_presses_++;
      return press_(steps > 0 ? Button::TEMP_UP : Button::TEMP_DOWN, WANT_ALWAYS);
    }
  }

  if (fan_deferred) {
    if (!at_or_after(in.now_ms, fan_wait_since_ms_ + settings_.fan_wait_ms)) return wait_();
    // No demand is normal: report the rest ok and keep the fan for the next
    // request (Nevil, 21 Nov 2026), never pressing on its own.
    return finish_ok_(l, in, true);
  }

  return finish_ok_(l, in, false);
}

Action CommandMachine::off_step_(Mode m, const Inputs &in, const char *wanted) {
  if (power_recent_(in)) return wait_();
  if (power_off_presses_ >= MAX_POWER_PRESSES) {
    return fail_(std::string("wanted ") + wanted + ", still " + mode_name(m) + " after " +
                     plural(power_off_presses_, "Power press"),
                 in);
  }
  power_off_presses_++;
  return power_press_(Button::POWER, WANT_OFF, in);
}

bool CommandMachine::power_recent_(const Inputs &in) const {
  if (!power_ever_) return false;
  return !at_or_after(in.now_ms, last_power_ms_ + settings_.light_wait_ms + settings_.settle_ms);
}

Action CommandMachine::power_press_(Button b, int want, const Inputs &in) {
  power_ever_ = true;
  last_power_ms_ = in.now_ms;
  Action a = press_(b, want);
  // Power, or Fan from off: switches the unit on or off, so it explains any
  // change except one the other way, for longer (the light wait).
  open_window_(b, true, want != WANT_OFF);
  return a;
}

Action CommandMachine::press_(Button b, int want) {
  pressed_ = true;
  idle_valid_ = false;
  presses_++;
  open_window_(b, false, false);
  Action a;
  a.kind = ActionKind::PRESS;
  a.button = b;
  a.want = want;
  return a;
}

Action CommandMachine::wait_() const {
  Action a;
  a.kind = ActionKind::WAIT;
  return a;
}

std::string CommandMachine::summary_(const Inputs &in) const {
  const uint32_t secs = (in.now_ms - report_start_ms_ + 500) / 1000;
  std::string s = "(" + plural(presses_, "press") + ", " + std::to_string(secs) + " s";
  if (!replaced_.empty()) s += ", replaced " + replaced_;
  return s + ")";
}

Action CommandMachine::finish_ok_(const Lights &l, const Inputs &in, bool fan_unseen) {
  const Mode m = decode_mode(l);
  std::string text = std::string("ok: ") + mode_name(m);

  Target keep;
  if (target_.has_setpoint) {
    if (is_running_mode(m)) {
      text += " " + fmt_setpoint(target_.setpoint);
    } else {
      keep.has_setpoint = true;
      keep.setpoint = target_.setpoint;
    }
  }
  bool fan_off_keep = false;
  if (target_.has_fan) {
    if (m == Mode::OFF) {
      fan_off_keep = true;
    } else if (!fan_unseen) {
      text += std::string(" fan ") + fan_name(target_.fan);
    }
  }
  if (keep.has_setpoint || fan_off_keep) {
    text += ",";
    if (keep.has_setpoint) text += " " + fmt_setpoint(keep.setpoint);
    if (fan_off_keep) text += std::string(" fan ") + fan_name(target_.fan);
    text += " saved for next start";
  }
  if (target_.has_fan && m != Mode::OFF && fan_unseen) {
    text += std::string(", fan ") + fan_name(target_.fan) + " saved, no fan light after " +
            std::to_string(settings_.fan_wait_ms / 1000) + " s";
  }
  if (fan_off_keep || (target_.has_fan && fan_unseen)) {
    keep.has_fan = true;
    keep.fan = target_.fan;
  }
  text += " " + summary_(in);

  carry_ = keep;
  active_ = false;
  Action a;
  a.kind = ActionKind::DONE;
  a.text = text;
  return a;
}

void CommandMachine::open_window_(Button b, bool power_type, bool turning_on) {
  Window &w = windows_[static_cast<int>(b)];
  w.open = true;
  w.end_set = false;
  w.power_type = power_type;
  w.turning_on = turning_on;
  w.end_ms = 0;
}

Action CommandMachine::watch_(const Lights &l, const Inputs &in) {
  // Explanation windows: a press is in flight until the queue is idle, then
  // settling for 2 x settle (plus the light wait for Power / Fan from off).
  for (Window &w : windows_) {
    if (!w.open) continue;
    if (!w.end_set) {
      if (in.queue_idle) {
        w.end_set = true;
        w.end_ms = in.now_ms + 2 * settings_.settle_ms + (w.power_type ? settings_.light_wait_ms : 0);
      }
    } else if (at_or_after(in.now_ms, w.end_ms)) {
      w.open = false;
    }
  }

  const Mode m = decode_mode(l);
  // Two mode lights: an in-between frame, judged by the next one.
  if (m == Mode::UNKNOWN) return cand_valid_ ? wait_() : Action{};

  // What the lights show now. A fan pattern that is not a known speed keeps
  // the last one; no fan light forgets it (start sequence, no demand: the
  // fan lights come and go on their own). A hidden setpoint keeps the last.
  Seen cur;
  cur.mode = m;
  const Fan f = decode_fan(l);
  if (f == Fan::UNKNOWN) {
    cur.fan = base_valid_ ? base_.fan : Fan::NONE;
  } else {
    cur.fan = f;
  }
  if (l.setpoint_shown) {
    cur.sp_known = true;
    cur.sp = l.setpoint;
  } else if (base_valid_) {
    cur.sp_known = base_.sp_known;
    cur.sp = base_.sp;
  }

  if (!base_valid_) {
    base_ = cur;
    base_valid_ = true;
    cand_valid_ = false;
    return Action{};
  }

  const Change c = compare_seen(base_, cur);
  if (!c.any()) {
    base_ = cur;
    cand_valid_ = false;
    return Action{};
  }

  // Explained if every part of the change is explained by one of our own
  // presses still in its window (two windows can overlap).
  auto part_explained = [&](const Change &part) {
    for (int i = 0; i < 5; i++) {
      const Window &w = windows_[i];
      if (!w.open) continue;
      const bool ok = w.power_type ? power_press_explains(w.turning_on, base_, cur, part)
                                   : press_explains(static_cast<Button>(i), base_, cur, part);
      if (ok) return true;
    }
    return false;
  };
  // The parts no press explains; the cancel names the button from these
  // (our Mode press plus a wall Temp Down is "Temp Down", not "Mode").
  Change open;
  if (c.mode) { Change p; p.mode = true; open.mode = !part_explained(p); }
  if (c.fan) { Change p; p.fan = true; open.fan = !part_explained(p); }
  if (c.sp_up) { Change p; p.sp_up = true; open.sp_up = !part_explained(p); }
  if (c.sp_down) { Change p; p.sp_down = true; open.sp_down = !part_explained(p); }

  if (!open.any()) {
    // A new mode may have its own setpoint: forget the old one until shown.
    if (c.mode && !l.setpoint_shown) cur.sp_known = false;
    base_ = cur;
    cand_valid_ = false;
    return Action{};
  }

  if (!cand_valid_) {
    cand_valid_ = true;
    cand_since_ms_ = in.now_ms;
  }
  if (at_or_after(in.now_ms, cand_since_ms_ + settings_.manual_confirm_ms)) {
    return cancel_(guess_button(base_, cur, open), "keypad");
  }
  return wait_();
}

Action CommandMachine::raw_press(int idx, const char *source) {
  const char *name = raw_press_cancel_name(idx);
  if (!active_ || name == nullptr) return Action{};
  return cancel_(name, source);
}

Action CommandMachine::cancel_(const char *button, const char *source) {
  Action a;
  a.kind = ActionKind::CANCELLED;
  a.text = std::string("cancelled: manual ") + button + " press (" + source + ") - wanted " + describe_target(target_);
  active_ = false;
  target_ = Target{};
  carry_ = Target{};
  cand_valid_ = false;
  base_valid_ = false;
  return a;
}

Action CommandMachine::fail_(const std::string &why, const Inputs &in) {
  active_ = false;
  carry_ = Target{};
  Action a;
  a.kind = ActionKind::FAILED;
  a.text = "failed: " + why + " " + summary_(in);
  return a;
}

}  // namespace actron_logic
