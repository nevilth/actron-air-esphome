// Actron keypad climate entity (ESPHome glue). See actron_air_climate.h.
//
// Part of the actron_air_esphome component, which started as
// johnf/actron-air-esphome (MIT licence, Copyright (c) 2025 John Ferlito;
// see LICENSE in this folder).

#include "actron_air_climate.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "esphome/core/defines.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#ifdef USE_ESP32
#include <esp_system.h>
#endif

namespace esphome {
  namespace actron_air_esphome {

    static const char *const TAG = "actron_air_esphome.climate";

    // Fan speeds with the Cont light on. ESP (all three speed lights) is the
    // standard AUTO fan mode; ESP with Cont is "ESP Cont" (found in phase 4).
    static const char *const CUSTOM_FAN_MODES[] = {"Low Cont", "Medium Cont", "High Cont", "ESP Cont"};

    static constexpr uint32_t TICK_MS = 100;

    using actron_logic::ActionKind;
    using actron_logic::Fan;
    using actron_logic::Mode;

    static bool differs(float a, float b) {
      if (std::isnan(a) || std::isnan(b)) return std::isnan(a) != std::isnan(b);
      return std::fabs(a - b) > 0.04f;
    }

    // Why the chip last started, as short text for Last Command and the log.
    static const char *restart_reason() {
#ifdef USE_ESP32
      switch (esp_reset_reason()) {
        case ESP_RST_POWERON: return "power-on";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_SW: return "software";
        case ESP_RST_PANIC: return "panic";
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT: return "watchdog";
        case ESP_RST_EXT: return "external";
        case ESP_RST_DEEPSLEEP: return "deep sleep";
        default: break;
      }
#endif
      return "unknown reason";
    }

    ActronAirClimate::ActronAirClimate() {
      this->set_supported_custom_fan_modes_static(CUSTOM_FAN_MODES, std::size(CUSTOM_FAN_MODES));
      this->target_temperature = NAN;
    }

    void ActronAirClimate::setup() {
      if (keypad_ == nullptr) {
        ESP_LOGE(TAG, "No keypad component");
        this->mark_failed();
        return;
      }
      this->set_interval("climate_tick", TICK_MS, [this]() { this->tick_(); });
      restore_fan_mode_();
      // Last Command is otherwise only set by a climate request, so HA would
      // show "unknown" after every restart until the next command.
      set_last_command_(std::string("ready: restarted (") + restart_reason() + ")");
    }

    // HA shows a climate with no fan mode as "on" (the API's 0), which is not
    // one of this entity's modes. So the fan mode last read from the lights
    // is kept in flash and shown after a restart until a fan light is read
    // (7 Dec 2026, Nevil). Only the fan is taken from the saved state: mode
    // and setpoint always come from the lights. Loading also starts the
    // saving, which ESPHome's publish_state() then does on every publish
    // (written to flash only when mode, setpoint or fan change).
    void ActronAirClimate::restore_fan_mode_() {
      const auto saved = this->restore_state_();
      if (!saved.has_value()) {
        ESP_LOGI(TAG, "No saved fan mode (first start)");
        return;
      }
      if (saved->uses_custom_fan_mode) {
        if (saved->custom_fan_mode < std::size(CUSTOM_FAN_MODES)) {
          this->set_custom_fan_mode_(CUSTOM_FAN_MODES[saved->custom_fan_mode]);
          ESP_LOGI(TAG, "Fan mode restored: %s", CUSTOM_FAN_MODES[saved->custom_fan_mode]);
        }
        return;
      }
      const climate::ClimateFanMode f = saved->fan_mode;
      // A save made before any fan light was read holds 0 ("on"): not ours.
      if (this->get_traits().supports_fan_mode(f)) {
        this->set_fan_mode_(f);
        ESP_LOGI(TAG, "Fan mode restored: %s", LOG_STR_ARG(climate::climate_fan_mode_to_string(f)));
      }
    }

    void ActronAirClimate::dump_config() {
      ESP_LOGCONFIG(TAG, "Actron Air Climate:");
      ESP_LOGI(TAG, "  Restart reason: %s", restart_reason());
      ESP_LOGCONFIG(TAG, "  Current temperature: %s", current_temp_ ? "from sensor" : "none");
      ESP_LOGCONFIG(TAG, "  Running signal: %s", running_ ? "yes" : "none");
      const actron_logic::Settings s = settings_();
      ESP_LOGCONFIG(TAG, "  Settle %u ms, light wait %u ms, max Mode presses %d, fan wait %u ms, timeout %u ms",
                    static_cast<unsigned>(s.settle_ms), static_cast<unsigned>(s.light_wait_ms),
                    s.max_mode_presses, static_cast<unsigned>(s.fan_wait_ms),
                    static_cast<unsigned>(s.command_timeout_ms));
    }

    climate::ClimateTraits ActronAirClimate::traits() {
      climate::ClimateTraits traits;
      uint32_t flags = climate::CLIMATE_SUPPORTS_ACTION;
      if (current_temp_ != nullptr) flags |= climate::CLIMATE_SUPPORTS_CURRENT_TEMPERATURE;
      traits.add_feature_flags(flags);
      traits.set_supported_modes({climate::CLIMATE_MODE_OFF, climate::CLIMATE_MODE_COOL, climate::CLIMATE_MODE_HEAT,
                                  climate::CLIMATE_MODE_HEAT_COOL, climate::CLIMATE_MODE_FAN_ONLY});
      traits.set_supported_fan_modes(
          {climate::CLIMATE_FAN_LOW, climate::CLIMATE_FAN_MEDIUM, climate::CLIMATE_FAN_HIGH, climate::CLIMATE_FAN_AUTO});
      traits.set_visual_min_temperature(actron_logic::SETPOINT_MIN);
      traits.set_visual_max_temperature(actron_logic::SETPOINT_MAX);
      traits.set_visual_target_temperature_step(actron_logic::SETPOINT_STEP);
      traits.set_visual_current_temperature_step(0.1f);
      return traits;
    }

    void ActronAirClimate::control(const climate::ClimateCall &call) {
      actron_logic::Target t;

      if (call.get_mode().has_value()) {
        t.has_mode = true;
        switch (*call.get_mode()) {
          case climate::CLIMATE_MODE_OFF: t.mode = Mode::OFF; break;
          case climate::CLIMATE_MODE_COOL: t.mode = Mode::COOL; break;
          case climate::CLIMATE_MODE_HEAT: t.mode = Mode::HEAT; break;
          case climate::CLIMATE_MODE_HEAT_COOL: t.mode = Mode::AUTO; break;
          case climate::CLIMATE_MODE_FAN_ONLY: t.mode = Mode::FAN_ONLY; break;
          default: t.has_mode = false; break;
        }
      }

      if (call.get_target_temperature().has_value()) {
        t.has_setpoint = true;
        t.setpoint = *call.get_target_temperature();
      }

      if (call.get_fan_mode().has_value()) {
        t.has_fan = true;
        switch (*call.get_fan_mode()) {
          case climate::CLIMATE_FAN_LOW: t.fan = Fan::LOW; break;
          case climate::CLIMATE_FAN_MEDIUM: t.fan = Fan::MEDIUM; break;
          case climate::CLIMATE_FAN_HIGH: t.fan = Fan::HIGH; break;
          case climate::CLIMATE_FAN_AUTO: t.fan = Fan::ESP; break;
          default: t.has_fan = false; break;
        }
      } else if (call.has_custom_fan_mode()) {
        const char *name = call.get_custom_fan_mode().c_str();
        t.has_fan = true;
        if (std::strcmp(name, CUSTOM_FAN_MODES[0]) == 0) {
          t.fan = Fan::LOW_CONT;
        } else if (std::strcmp(name, CUSTOM_FAN_MODES[1]) == 0) {
          t.fan = Fan::MEDIUM_CONT;
        } else if (std::strcmp(name, CUSTOM_FAN_MODES[2]) == 0) {
          t.fan = Fan::HIGH_CONT;
        } else if (std::strcmp(name, CUSTOM_FAN_MODES[3]) == 0) {
          t.fan = Fan::ESP_CONT;
        } else {
          t.has_fan = false;
        }
      }

      if (!t.has_mode && !t.has_setpoint && !t.has_fan) {
        ESP_LOGW(TAG, "Climate call with nothing this entity supports; ignored");
        return;
      }

      machine_.request(t, millis());
      const std::string wanted = actron_logic::describe_target(machine_.target());
      ESP_LOGI(TAG, "Climate request: %s", wanted.c_str());
      set_last_command_("busy: " + wanted);
      // The state shown in HA stays what the lights say; it changes when the
      // unit does, not when the request arrives.
    }

    void ActronAirClimate::raw_press(int idx) {
      const actron_logic::Action a = machine_.raw_press(idx, "HA");
      if (a.kind != ActionKind::CANCELLED) return;
      ESP_LOGW(TAG, "Climate %s", a.text.c_str());
      set_last_command_(a.text);
    }

    actron_logic::Settings ActronAirClimate::settings_() const {
      actron_logic::Settings s;  // defaults are the fallbacks
      auto valid = [](number::Number *n) { return n != nullptr && n->has_state() && !std::isnan(n->state); };
      if (valid(settle_ms_) && settle_ms_->state >= 500.0f) {
        s.settle_ms = static_cast<uint32_t>(settle_ms_->state);
      }
      if (valid(light_wait_s_) && light_wait_s_->state >= 1.0f) {
        s.light_wait_ms = static_cast<uint32_t>(light_wait_s_->state * 1000.0f);
      }
      if (valid(max_mode_presses_) && max_mode_presses_->state >= 1.0f) {
        s.max_mode_presses = static_cast<int>(max_mode_presses_->state);
      }
      if (valid(fan_wait_s_) && fan_wait_s_->state >= 1.0f) {
        s.fan_wait_ms = static_cast<uint32_t>(fan_wait_s_->state * 1000.0f);
      }
      return s;
    }

    void ActronAirClimate::set_last_command_(const std::string &text) {
      if (last_command_ != nullptr) last_command_->publish_state(text);
    }

    void ActronAirClimate::tick_() {
      const actron_logic::Lights l = keypad_->lights();
      if (keypad_->has_frame()) publish_from_lights_(l);
      if (!machine_.active()) return;

      actron_logic::Inputs in;
      in.now_ms = millis();
      in.queue_idle = queue_busy_ ? !queue_busy_() : true;
      in.last_frame_ms = keypad_->last_frame_ms();
      machine_.set_settings(settings_());

      const actron_logic::Action a = machine_.step(l, in);
      switch (a.kind) {
        case ActionKind::PRESS:
          ESP_LOGI(TAG, "Climate presses %s", actron_logic::button_name(a.button));
          press_callback_.call(static_cast<int>(a.button), a.want);
          break;
        case ActionKind::DONE:
          ESP_LOGI(TAG, "Climate %s", a.text.c_str());
          set_last_command_(a.text);
          break;
        case ActionKind::FAILED:
        case ActionKind::CANCELLED:
          ESP_LOGW(TAG, "Climate %s", a.text.c_str());
          set_last_command_(a.text);
          break;
        case ActionKind::IDLE:
        case ActionKind::WAIT:
          break;
      }
    }

    void ActronAirClimate::publish_from_lights_(const actron_logic::Lights &l) {
      bool changed = !published_once_;
      const Mode m = actron_logic::decode_mode(l);

      // Mode: an unreadable pattern (two mode lights) keeps the last one.
      if (m != Mode::UNKNOWN) {
        climate::ClimateMode cm = climate::CLIMATE_MODE_OFF;
        switch (m) {
          case Mode::COOL: cm = climate::CLIMATE_MODE_COOL; break;
          case Mode::HEAT: cm = climate::CLIMATE_MODE_HEAT; break;
          case Mode::AUTO: cm = climate::CLIMATE_MODE_HEAT_COOL; break;
          case Mode::FAN_ONLY: cm = climate::CLIMATE_MODE_FAN_ONLY; break;
          default: break;
        }
        if (cm != this->mode) {
          this->mode = cm;
          changed = true;
        }
      }

      // Fan: while off (no fan light) or unreadable, keep the last one.
      switch (actron_logic::decode_fan(l)) {
        case Fan::LOW: changed |= this->set_fan_mode_(climate::CLIMATE_FAN_LOW); break;
        case Fan::MEDIUM: changed |= this->set_fan_mode_(climate::CLIMATE_FAN_MEDIUM); break;
        case Fan::HIGH: changed |= this->set_fan_mode_(climate::CLIMATE_FAN_HIGH); break;
        case Fan::ESP: changed |= this->set_fan_mode_(climate::CLIMATE_FAN_AUTO); break;
        case Fan::LOW_CONT: changed |= this->set_custom_fan_mode_(CUSTOM_FAN_MODES[0]); break;
        case Fan::MEDIUM_CONT: changed |= this->set_custom_fan_mode_(CUSTOM_FAN_MODES[1]); break;
        case Fan::HIGH_CONT: changed |= this->set_custom_fan_mode_(CUSTOM_FAN_MODES[2]); break;
        case Fan::ESP_CONT: changed |= this->set_custom_fan_mode_(CUSTOM_FAN_MODES[3]); break;
        case Fan::NONE:
        case Fan::UNKNOWN:
          break;
      }

      // Target: the displayed setpoint; while off, one kept for the next start.
      float target = this->target_temperature;
      if (l.setpoint_shown) {
        target = l.setpoint;
      } else if (m == Mode::OFF && machine_.carried().has_setpoint) {
        target = machine_.carried().setpoint;
      }
      if (differs(target, this->target_temperature)) {
        this->target_temperature = target;
        changed = true;
      }

      float current = NAN;
      if (current_temp_ != nullptr && current_temp_->has_state()) current = current_temp_->state;
      if (differs(current, this->current_temperature)) {
        this->current_temperature = current;
        changed = true;
      }

      // Action from the smoothed Run signal. Auto cannot show heating or
      // cooling on the lights, so it compares the indoor average with the
      // setpoint (Nevil, 21 Nov 2026), and is idle if either is unknown.
      climate::ClimateAction act = this->action;
      if (m == Mode::OFF) {
        act = climate::CLIMATE_ACTION_OFF;
      } else if (m == Mode::FAN_ONLY) {
        act = climate::CLIMATE_ACTION_FAN;
      } else if (m != Mode::UNKNOWN) {
        const bool running = running_ != nullptr && running_->state;
        if (!running) {
          act = climate::CLIMATE_ACTION_IDLE;
        } else if (m == Mode::COOL) {
          act = climate::CLIMATE_ACTION_COOLING;
        } else if (m == Mode::HEAT) {
          act = climate::CLIMATE_ACTION_HEATING;
        } else if (std::isnan(current) || std::isnan(this->target_temperature)) {
          act = climate::CLIMATE_ACTION_IDLE;
        } else {
          act = current > this->target_temperature ? climate::CLIMATE_ACTION_COOLING
                                                   : climate::CLIMATE_ACTION_HEATING;
        }
      }
      if (act != this->action) {
        this->action = act;
        changed = true;
      }

      if (changed) {
        published_once_ = true;
        this->publish_state();
      }
    }

  } // namespace actron_air_esphome
} // namespace esphome
