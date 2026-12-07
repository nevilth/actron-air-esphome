#pragma once
// Actron keypad climate: command logic.
//
// Part of the actron_air_esphome component, which started as
// johnf/actron-air-esphome (MIT licence, Copyright (c) 2025 John Ferlito;
// see LICENSE in this folder). This file is new for the climate entity
// (design brief docs/briefs/2026-11-19-actron-climate-firmware/brief.md, 4.2).
//
// Pure C++17: no ESPHome headers, so it is unit-tested on the host with g++
// (tests/actron_climate/). The ESPHome glue (actron_air_climate.*) feeds it the
// decoded keypad lights and the press queue's state, and carries out the
// presses it asks for through the YAML "press" script.

#include <cstdint>
#include <string>

namespace actron_logic {

enum class Mode : uint8_t { OFF, COOL, HEAT, AUTO, FAN_ONLY, UNKNOWN };

// NONE: no fan light lit. UNKNOWN: a pattern that is not one of the modes
// below (for example two speed lights). ESP is all three speed lights; ESP_CONT
// is those plus Cont (seen on the unit 21 Nov 2026, phase 4).
enum class Fan : uint8_t { NONE, LOW, MEDIUM, HIGH, ESP, LOW_CONT, MEDIUM_CONT, HIGH_CONT, ESP_CONT, UNKNOWN };

// Values are the "idx" of the YAML press script.
enum class Button : uint8_t { POWER = 0, MODE = 1, FAN = 2, TEMP_UP = 3, TEMP_DOWN = 4 };

// Press-script "want": press always, or only if the power is off / on when the
// press runs (the script checks this itself, at run time).
constexpr int WANT_ALWAYS = -1;
constexpr int WANT_ON = 1;
constexpr int WANT_OFF = 0;

constexpr float SETPOINT_MIN = 16.0f;
constexpr float SETPOINT_MAX = 30.0f;
constexpr float SETPOINT_STEP = 0.5f;

// Fan button: at most this many presses to reach a fan mode. The Fan button
// cycles through 8 modes, so any mode is at most 7 presses away; the other 3
// allow for presses the unit ignores.
constexpr int MAX_FAN_PRESSES = 10;
// Power: at most this many presses towards on or towards off.
constexpr int MAX_POWER_PRESSES = 2;

struct Lights {
  bool cool{false};
  bool heat{false};
  bool auto_mode{false};
  bool fan_low{false};
  bool fan_mid{false};
  bool fan_high{false};
  bool fan_cont{false};
  // True only while the display shows the setpoint (not the inside
  // temperature, a timer or a partial display); setpoint is valid only then.
  bool setpoint_shown{false};
  float setpoint{0.0f};
  // True while the display shows "E5P". It appears for 3 to 5 s after a Fan
  // press lands on ESP or ESP Cont, then the setpoint returns. A Fan press
  // while it shows is ignored by the unit (phase 4, 21 Nov 2026), so nothing
  // is pressed until it has gone.
  bool display_esp{false};
};

Mode decode_mode(const Lights &l);
Fan decode_fan(const Lights &l);
bool any_light(const Lights &l);

const char *mode_name(Mode m);  // "off", "cool", "heat", "auto", "fan_only", "unknown"
const char *fan_name(Fan f);    // "none", "low", "medium", "high", "esp", "low cont", ...
const char *button_name(Button b);

// Press-script buttons a raw press of which cancels an active climate
// request: 0..7 (Power, Mode, Fan, Temp Up, Temp Down, Timer, Timer Up,
// Timer Down). Zones (8..15) do not conflict with a request. nullptr if idx
// is not one of them.
const char *raw_press_cancel_name(int idx);

// What the lights showed, as far as the cancel check needs it. Fan is NONE
// while no single known fan pattern is lit; setpoint only counts if sp_known.
struct Seen {
  Mode mode{Mode::OFF};
  Fan fan{Fan::NONE};
  bool sp_known{false};
  float sp{0.0f};
};

// A difference between two Seen.
struct Change {
  bool mode{false};   // mode differs (either way)
  bool fan{false};    // fan speed differs, both a known speed
  bool sp_up{false};  // setpoint went up, both known
  bool sp_down{false};
  bool any() const { return mode || fan || sp_up || sp_down; }
};

Change compare_seen(const Seen &before, const Seen &after);

// True if a press of b could cause this change ("a change our own press
// explains must never cancel"). Power explains anything but a setpoint move;
// Mode a mode change between running modes and a fan change (never on / off,
// never the setpoint: shared across modes, seen 22 Nov and 7 Dec 2026); Fan
// only a fan change; Temp Up / Down only a setpoint move their own way.
bool press_explains(Button b, const Seen &before, const Seen &after, const Change &c);

// The same for a press that switches the unit on (Power want on, or Fan from
// off) or off: it explains mode and fan changes while the unit comes up or
// goes down, except a change the other way (going off after a power-on press,
// coming on after a power-off press), and never a setpoint move.
bool power_press_explains(bool turning_on, const Seen &before, const Seen &after, const Change &c);

// The button a person most likely pressed for an unexplained change:
// "Power", "Mode", "Fan", "Temp Up", "Temp Down", or "change".
const char *guess_button(const Seen &before, const Seen &after, const Change &c);

// Clamps to 16.0..30.0 and rounds to the nearest 0.5.
float clamp_setpoint(float c);

// A request. Fields not set are left as they are.
struct Target {
  bool has_mode{false};
  Mode mode{Mode::OFF};
  bool has_setpoint{false};
  float setpoint{0.0f};
  bool has_fan{false};
  Fan fan{Fan::LOW};
};

// "cool 23.0 fan high"; only the fields set; "" if none.
std::string describe_target(const Target &t);

struct Settings {
  uint32_t settle_ms{1500};       // after the press queue goes idle, before re-reading
  uint32_t light_wait_ms{10000};  // for lights to come on (or go dark) after Power / Fan from off
  int max_mode_presses{4};
  // How long a fan request waits for a fan light in cool / heat / auto. The
  // fan lights are dark during the start sequence (66 s after power-on in
  // phase 4) and while there is no demand. When it runs out, the rest of the
  // command is reported ok and the fan is kept for the next request.
  uint32_t fan_wait_ms{90000};
  // Whole command; a guard only. Worst case about 230 s: power wait, fan
  // wait, 10 Fan presses at up to 5 s ("E5P") and 28 Temp presses at 3 s.
  uint32_t command_timeout_ms{300000};
  // An unexplained light change must last this long (5 frames) before it
  // cancels the request, so a one-frame glitch never does. Nothing is
  // pressed meanwhile.
  uint32_t manual_confirm_ms{1000};
};

struct Inputs {
  uint32_t now_ms{0};
  bool queue_idle{true};       // the press script is not running
  uint32_t last_frame_ms{0};   // time the newest complete keypad frame arrived
};

// CANCELLED: a manual change ("the person wins", Nevil 7 Dec 2026).
enum class ActionKind : uint8_t { IDLE, WAIT, PRESS, DONE, FAILED, CANCELLED };

struct Action {
  ActionKind kind{ActionKind::IDLE};
  Button button{Button::POWER};
  int want{WANT_ALWAYS};
  std::string text;  // DONE / FAILED / CANCELLED: the Last Command text
};

class CommandMachine {
 public:
  void set_settings(const Settings &s) { settings_ = s; }
  const Settings &settings() const { return settings_; }

  // Newest request wins: its fields replace those of the pending target,
  // fields it does not set are kept, and the press limits start again. The
  // Last Command totals (presses, seconds) run from the first request of the
  // chain and name the request replaced last.
  void request(const Target &t, uint32_t now_ms);

  // Call often (every loop or every 100 ms). Presses at most one button per
  // call and only when the queue is idle, the settle time has passed and a
  // keypad frame newer than that has arrived.
  //
  // While a request is active it also watches the lights every call. A
  // change that none of its own recent presses explains (press_explains),
  // lasting manual_confirm_ms, cancels the request (wall keypad press).
  Action step(const Lights &l, const Inputs &in);

  // A press-script press that did not come from the climate entity (idx as
  // in the script). If a request is active and idx is one of
  // raw_press_cancel_name's buttons, cancels it and returns CANCELLED;
  // otherwise IDLE and nothing changes.
  Action raw_press(int idx, const char *source);

  bool active() const { return active_; }
  const Target &target() const { return target_; }
  // A setpoint / fan kept for the next start (requested while off).
  const Target &carried() const { return carry_; }

 private:
  // Cancel the request: no more presses, target and carry cleared.
  Action cancel_(const char *button, const char *source);
  // Watch the lights for a manual change; CANCELLED, WAIT (a change is
  // being confirmed) or IDLE (go on).
  Action watch_(const Lights &l, const Inputs &in);
  void open_window_(Button b, bool power_type, bool turning_on);
  Action decide_(const Lights &l, const Inputs &in);
  Action press_(Button b, int want);
  Action wait_() const;
  // fan_unseen: the fan request timed out waiting for a fan light; it is
  // kept for the next request.
  Action finish_ok_(const Lights &l, const Inputs &in, bool fan_unseen);
  Action fail_(const std::string &why, const Inputs &in);
  Action off_step_(Mode m, const Inputs &in, const char *wanted);
  Action power_press_(Button b, int want, const Inputs &in);
  bool power_recent_(const Inputs &in) const;
  std::string summary_(const Inputs &in) const;

  Settings settings_{};
  Target target_{};
  Target carry_{};
  bool active_{false};
  uint32_t start_ms_{0};           // newest request (command guard)
  uint32_t report_start_ms_{0};    // first request of a chain of replaced ones (Last Command)
  std::string replaced_;           // the request replaced last, "" if none

  // Pacing (kept across requests: a press already in flight still settles).
  bool pressed_{false};          // a press was issued and has not settled yet
  bool idle_valid_{false};
  uint32_t idle_since_ms_{0};    // when the queue was first seen idle after the last press
  // Last press that switches the unit on or off (Power, or Fan from off).
  // Power toggles, so no second one is sent until the light-wait has passed,
  // even if a newer request has reset the counters below.
  bool power_ever_{false};
  uint32_t last_power_ms_{0};

  // Per-command counters (presses_ runs over a chain of replaced requests).
  int presses_{0};
  int power_on_presses_{0};
  int power_off_presses_{0};
  int mode_presses_{0};
  int fan_presses_{0};
  int fan_from_off_presses_{0};
  Mode fan_loop_mode_{Mode::UNKNOWN};
  bool fan_wait_valid_{false};
  uint32_t fan_wait_since_ms_{0};  // first seen running with no fan light
  int temp_presses_{0};
  int temp_limit_{-1};           // set on the first read of the setpoint
  int wake_presses_{0};

  // Manual-change watch. base_ is what the lights showed last, after every
  // change that was explained; it is set afresh on the first step of a new
  // request (a replacing request keeps it).
  bool base_valid_{false};
  Seen base_{};
  // One explanation window per button pressed by the machine: open from the
  // press, through the queue running it, until the queue has been idle for
  // 2 x settle (plus the light wait for Power or Fan from off).
  struct Window {
    bool open{false};
    bool end_set{false};
    bool power_type{false};  // Power, or Fan from off
    bool turning_on{false};  // power_type: towards on (else towards off)
    uint32_t end_ms{0};
  };
  Window windows_[5]{};
  bool cand_valid_{false};       // an unexplained change is being confirmed
  uint32_t cand_since_ms_{0};
};

}  // namespace actron_logic
