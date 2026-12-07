#pragma once
// Actron keypad climate entity (ESPHome glue).
//
// Part of the actron_air_esphome component, which started as
// johnf/actron-air-esphome (MIT licence, Copyright (c) 2025 John Ferlito;
// see LICENSE in this folder). New for the climate entity (design brief
// docs/briefs/2026-11-19-actron-climate-firmware/brief.md, 4.1 and 4.2).
//
// The decisions are made in actron_climate_logic.* (pure C++, unit-tested).
// This class only:
//   - turns climate calls from HA into a Target for the CommandMachine;
//   - every 100 ms gives the machine the decoded keypad lights and whether
//     the YAML "press" script is idle, and fires on_press for the one button
//     the machine asks for (the YAML sends it to the press script, so manual
//     buttons and the climate entity share one queue);
//   - publishes mode, fan, setpoint and action from the lights (never from
//     what was asked for), and the Last Command text.

#include <functional>

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/climate/climate.h"
#include "esphome/components/number/number.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"

#include "actron_air_keypad.h"
#include "actron_climate_logic.h"

namespace esphome {
  namespace actron_air_esphome {

    class ActronAirClimate : public climate::Climate, public Component {
      public:
        ActronAirClimate();
        void setup() override;
        void dump_config() override;
        // After the keypad (IO), so its first frame handling is in place.
        float get_setup_priority() const override { return setup_priority::DATA; }

        void set_keypad(ActronAirKeypad *k) { keypad_ = k; }
        void set_queue_busy(std::function<bool()> &&f) { queue_busy_ = std::move(f); }
        void set_running_sensor(binary_sensor::BinarySensor *s) { running_ = s; }
        void set_current_temperature_sensor(sensor::Sensor *s) { current_temp_ = s; }
        void set_last_command_sensor(text_sensor::TextSensor *s) { last_command_ = s; }
        void set_settle_time_number(number::Number *n) { settle_ms_ = n; }
        void set_light_wait_number(number::Number *n) { light_wait_s_ = n; }
        void set_max_mode_presses_number(number::Number *n) { max_mode_presses_ = n; }
        void set_fan_wait_number(number::Number *n) { fan_wait_s_ = n; }

        template<typename F> void add_on_press_callback(F &&f) { press_callback_.add(std::forward<F>(f)); }

        // Called by the YAML press script for every press that did not come
        // from this entity (idx as in the script). Power, Mode, Fan, Temp and
        // Timer presses cancel an active request; zones do not.
        void raw_press(int idx);

      protected:
        climate::ClimateTraits traits() override;
        void control(const climate::ClimateCall &call) override;

        void tick_();
        void restore_fan_mode_();
        void publish_from_lights_(const actron_logic::Lights &l);
        void set_last_command_(const std::string &text);
        actron_logic::Settings settings_() const;

        ActronAirKeypad *keypad_{nullptr};
        std::function<bool()> queue_busy_;
        binary_sensor::BinarySensor *running_{nullptr};
        sensor::Sensor *current_temp_{nullptr};
        text_sensor::TextSensor *last_command_{nullptr};
        number::Number *settle_ms_{nullptr};
        number::Number *light_wait_s_{nullptr};
        number::Number *max_mode_presses_{nullptr};
        number::Number *fan_wait_s_{nullptr};

        CallbackManager<void(int, int)> press_callback_;
        actron_logic::CommandMachine machine_;
        bool published_once_{false};
    };

    /// on_press: x = press-script button index, want = press-script "want".
    class ActronAirClimatePressTrigger : public Trigger<int, int> {
      public:
        explicit ActronAirClimatePressTrigger(ActronAirClimate *parent) {
          parent->add_on_press_callback([this](int idx, int want) { this->trigger(idx, want); });
        }
    };

  } // namespace actron_air_esphome
} // namespace esphome
