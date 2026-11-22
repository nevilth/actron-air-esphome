#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

#include "actron_climate_logic.h"

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/component.h"
#include "esphome/core/gpio.h"
#include "esphome/core/hal.h"
#include <esp_timer.h>

namespace esphome {
  namespace actron_air_esphome {

    // Protocol frame size (40 bits per frame)
    constexpr std::size_t NPULSE = 40;

    // Protocol timing constants (microseconds)
    constexpr uint64_t BIT_BOUNDARY_US = 2000;     // longest gap allowed between two bits
    constexpr uint64_t START_CONDITION_US = 80000; // idle time that marks the start of a frame
    constexpr uint64_t PULSE_THRESHOLD_US = 1000;  // shorter than this = logic 1
    constexpr uint64_t DEBOUNCE_US = 250;
    // Longest a legitimate frame can take is NPULSE bits at BIT_BOUNDARY_US each
    // (80ms). The previous value of 50ms could reject frames made mostly of long
    // pulses, so allow the full length plus a small margin.
    constexpr uint64_t FRAME_TIMEOUT_US = NPULSE * BIT_BOUNDARY_US + 5000;

    // A changed frame must be seen this many times in a row before it is
    // accepted, so a single corrupted frame cannot publish wrong states.
    // Set to 1 to accept every frame immediately (the old behaviour).
    constexpr uint8_t REQUIRED_MATCHING_FRAMES = 2;

    // Signal-loss detection (milliseconds)
    constexpr uint32_t SIGNAL_TIMEOUT_MS = 10000;
    constexpr uint32_t SIGNAL_CHECK_INTERVAL_MS = 5000;

    // Setpoint values outside this range are treated as "not a temperature"
    // (timer values, error codes, partial displays) and are not published.
    constexpr float SETPOINT_MIN_C = 5.0f;
    constexpr float SETPOINT_MAX_C = 40.0f;

    // Error codes
    constexpr uint8_t ERROR_NONE = 0;
    constexpr uint8_t ERROR_BIT_BOUNDARY = 1;
    constexpr uint8_t ERROR_FRAME_TIMEOUT = 2;
    constexpr uint8_t ERROR_FRAME_OVERFLOW = 3;
    constexpr uint8_t ERROR_INCOMPLETE_FRAME = 4;

    // LED/segment bit indices in the protocol frame.
    // Status LEDs (modes, fan speeds, zones) and 7-segment display segments.
    // Digit segments follow standard naming: A-G where A is top, G is middle.
    enum class LedIndex : std::size_t {
      // Mode indicators
      COOL = 0,
      AUTO_MODE = 1,
      RUN = 3,
      HEAT = 15,

      // Fan speed indicators
      FAN_CONT = 8,
      FAN_HIGH = 9,
      FAN_MID = 10,
      FAN_LOW = 11,

      // Zone indicators (1-8)
      ZONE_1 = 21,
      ZONE_2 = 14,
      ZONE_3 = 12,
      ZONE_4 = 13,
      ZONE_5 = 2,
      ZONE_6 = 6,
      ZONE_7 = 5,
      ZONE_8 = 4,

      // Other status indicators
      TIMER = 7,
      SETPOINT = 33,

      // 7-segment display - Digit 1 (leftmost)
      DIGIT1_A = 39,
      DIGIT1_B = 35,
      DIGIT1_C = 34,
      DIGIT1_D = 32,
      DIGIT1_E = 36,
      DIGIT1_F = 38,
      DIGIT1_G = 37,

      // 7-segment display - Digit 2 (middle)
      DIGIT2_A = 31,
      DIGIT2_B = 24,
      DIGIT2_C = 29,
      DIGIT2_D = 30,
      DIGIT2_E = 27,
      DIGIT2_F = 25,
      DIGIT2_G = 26,

      // 7-segment display - Digit 3 (rightmost)
      DIGIT3_A = 20,
      DIGIT3_B = 19,
      DIGIT3_C = 16,
      DIGIT3_D = 23,
      DIGIT3_E = 22,
      DIGIT3_F = 17,
      DIGIT3_G = 18,

      // Decimal point (between digit 2 and 3)
      DP = 28,
    };

    // Binary sensor identifiers for array indexing
    enum class BinarySensorId : uint8_t {
      FAN_CONT,
      FAN_HIGH,
      FAN_MID,
      FAN_LOW,
      COOL,
      AUTO_MODE,
      HEAT,
      RUN,
      TIMER,
      SETPOINT,
      COUNT,
    };

    // Number of binary sensors
    constexpr std::size_t BINARY_SENSOR_COUNT =
        static_cast<std::size_t>(BinarySensorId::COUNT);

    // Zone sensor identifiers for array indexing
    enum class ZoneSensorId : uint8_t {
      ZONE_1,
      ZONE_2,
      ZONE_3,
      ZONE_4,
      ZONE_5,
      ZONE_6,
      ZONE_7,
      ZONE_8,
      COUNT,
    };

    // Number of zone sensors
    constexpr std::size_t ZONE_SENSOR_COUNT =
        static_cast<std::size_t>(ZoneSensorId::COUNT);

    /// ESPHome component that decodes Actron Air keypad display data.
    ///
    /// Captures a pulse train from the keypad's display wire and decodes it to
    /// extract temperature setpoint, mode indicators, fan speeds, and zone states.
    class ActronAirKeypad : public Component {
      public:
        void setup() override;
        void loop() override;
        void dump_config() override;
        float get_setup_priority() const override { return setup_priority::IO; }

        // Must be a pin on the ESP itself (an interrupt is attached to it).
        void set_pin(InternalGPIOPin *pin) { pin_ = pin; }

        // Sensor setters
        void set_setpoint_temp_sensor(sensor::Sensor *s) { setpoint_temp_ = s; }
        void set_error_count_sensor(sensor::Sensor *s) { error_count_sensor_ = s; }
        void set_status_count_sensor(sensor::Sensor *s) { status_count_sensor_ = s; }
        void set_bit_string_sensor(text_sensor::TextSensor *s) { bit_string_ = s; }
        void set_lcd_string_sensor(text_sensor::TextSensor *s) { lcd_string_ = s; }
        void set_binary_sensor(BinarySensorId id, binary_sensor::BinarySensor *s) {
          binary_sensors_[static_cast<std::size_t>(id)] = s;
        }
        void set_zone_sensor(ZoneSensorId id, binary_sensor::BinarySensor *s) {
          zone_sensors_[static_cast<std::size_t>(id)] = s;
        }
        void set_inside_sensor(binary_sensor::BinarySensor *s) { inside_ = s; }

        // Read-only view of the decoded keypad for the climate entity
        // (actron_air_climate). Everything comes from the last accepted frame.
        bool has_frame() const { return have_frame_; }
        /// millis() of the newest complete frame (accepted or a repeat).
        uint32_t last_frame_ms() const { return last_frame_ms_; }
        actron_logic::Lights lights() const {
          actron_logic::Lights l;
          if (!have_frame_) return l;
          l.cool = get_pulse(LedIndex::COOL);
          l.heat = get_pulse(LedIndex::HEAT);
          l.auto_mode = get_pulse(LedIndex::AUTO_MODE);
          l.fan_low = get_pulse(LedIndex::FAN_LOW);
          l.fan_mid = get_pulse(LedIndex::FAN_MID);
          l.fan_high = get_pulse(LedIndex::FAN_HIGH);
          l.fan_cont = get_pulse(LedIndex::FAN_CONT);
          l.setpoint_shown = !std::isnan(display_setpoint_);
          l.setpoint = l.setpoint_shown ? display_setpoint_ : 0.0f;
          l.display_esp = display_esp_;
          return l;
        }

      private:
        static void IRAM_ATTR handle_interrupt(ActronAirKeypad *arg);
        void check_signal_();
        std::string get_display_string() const;
        /// Returns the displayed number, or NAN if the display is not a
        /// plausible temperature.
        float get_setpoint_value(const std::string &display_string) const;
        static char decode_digit(uint8_t segment_bits);

        bool get_pulse(LedIndex idx) const {
          return (pulses_ >> static_cast<std::size_t>(idx)) & 1;
        }

        InternalGPIOPin *pin_{nullptr};

        // Sensors
        sensor::Sensor *setpoint_temp_{nullptr};
        sensor::Sensor *error_count_sensor_{nullptr};
        sensor::Sensor *status_count_sensor_{nullptr};
        text_sensor::TextSensor *bit_string_{nullptr};
        text_sensor::TextSensor *lcd_string_{nullptr};
        std::array<binary_sensor::BinarySensor *, BINARY_SENSOR_COUNT>
            binary_sensors_{};
        std::array<binary_sensor::BinarySensor *, ZONE_SENSOR_COUNT>
            zone_sensors_{};
        binary_sensor::BinarySensor *inside_{nullptr};

        // Protocol state (main loop only)
        uint64_t pulses_{0};        // Last accepted frame, used for publishing
        bool have_frame_{false};    // True once a first frame has been accepted
        uint64_t candidate_{0};     // Changed frame waiting to be confirmed
        uint8_t match_count_{0};    // Times candidate_ has been seen in a row
        uint32_t status_count_{0};
        bool inside_temp_{false};   // Display is showing inside temperature, not the setpoint
        float display_setpoint_{NAN}; // Setpoint on the display in the last frame, NAN if not shown
        bool display_esp_{false};     // Display shows "E5P" (just after a Fan press to ESP / ESP Cont)
        uint32_t last_frame_ms_{0}; // millis() of the last complete frame
        bool signal_lost_{false};

        // ISR-only state (not shared)
        uint64_t last_intr_us_{0};
        uint64_t frame_start_us_{0};   // Time of start bit of current frame - used for timeout detection
        uint64_t local_pulse_bits_{0}; // Staging buffer - only ISR writes
        uint8_t local_num_pulses_{0};  // Staging buffer for pulse count - only ISR writes
        bool in_frame_{false};

        // Atomic shared state (ISR writes, loop reads)
        std::atomic<uint64_t> pulse_bits_{0}; // Bitmap: bit N = pulse N value
        std::atomic<uint8_t> num_pulses_{0};
        std::atomic<uint32_t> error_count_{0};
        std::atomic<bool> signal_main_loop_{false};
        std::atomic<uint8_t> last_error_code_{ERROR_NONE};
    };
  } // namespace actron_air_esphome
} // namespace esphome
