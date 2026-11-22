#include "actron_air_keypad.h"

#include <cctype>
#include <charconv>
#include <cmath>

#include "esphome/core/log.h"

namespace esphome {
  namespace actron_air_esphome {

    static const char *const TAG = "actron_air_esphome";

    // Mapping from BinarySensorId to LedIndex with inversion flag
    struct BinarySensorMapping {
      LedIndex led_index;
      bool invert;
    };

    // Static mapping table - order must match BinarySensorId enum
    static constexpr std::array<BinarySensorMapping, BINARY_SENSOR_COUNT>
        BINARY_SENSOR_MAPPINGS = {{
            {LedIndex::FAN_CONT, false},
            {LedIndex::FAN_HIGH, false},
            {LedIndex::FAN_MID, false},
            {LedIndex::FAN_LOW, false},
            {LedIndex::COOL, false},
            {LedIndex::AUTO_MODE, false},
            {LedIndex::HEAT, false},
            {LedIndex::RUN, false},
            {LedIndex::TIMER, false},
            {LedIndex::SETPOINT, false},
        }};

    // Mapping from ZoneSensorId to LedIndex with inversion flag
    struct ZoneSensorMapping {
      LedIndex led_index;
      bool invert;
    };

    // Static mapping table - order must match ZoneSensorId enum
    static constexpr std::array<ZoneSensorMapping, ZONE_SENSOR_COUNT>
        ZONE_SENSOR_MAPPINGS = {{
            {LedIndex::ZONE_1, false},
            {LedIndex::ZONE_2, false},
            {LedIndex::ZONE_3, false},
            {LedIndex::ZONE_4, false},
            {LedIndex::ZONE_5, true},  // Zones 5-8 have inverted logic
            {LedIndex::ZONE_6, true},
            {LedIndex::ZONE_7, true},
            {LedIndex::ZONE_8, true},
        }};

    // Decode 7-segment pattern to character.
    // Bit order is GFEDCBA: A = 0x01, B = 0x02, C = 0x04, D = 0x08,
    // E = 0x10, F = 0x20, G = 0x40.
    //    AAA
    //   F   B
    //    GGG
    //   E   C
    //    DDD
    char ActronAirKeypad::decode_digit(uint8_t pattern) {
      switch (pattern) {
      case 0x3F:
        return '0'; // ABCDEF
      case 0x06:
        return '1'; // BC
      case 0x5B:
        return '2'; // ABDEG
      case 0x4F:
        return '3'; // ABCDG
      case 0x66:
        return '4'; // BCFG
      case 0x6D:
        return '5'; // ACDFG
      case 0x7C:
        return '6'; // CDEFG (no A)
      case 0x07:
        return '7'; // ABC
      case 0x7F:
        return '8'; // ABCDEFG
      case 0x67:
        return '9'; // ABCFG (no D)

      case 0x00:
        return ' '; // blank
      case 0x40:
        return '-'; // G (dash)

      case 0x71:
        return 'F'; // AEFG
      case 0x79:
        return 'E'; // ADEFG
      case 0x73:
        return 'P'; // ABEFG

      // ---------------------------------------------------------------------
      // TODO (review bug 4): the three letter mappings below look wrong.
      // Their bit patterns do not light the segments needed for H, L or S;
      // they light the segments for lowercase o, n and a. They are left
      // exactly as they were so behaviour is unchanged until checked against
      // the real keypad (watch the "LCD String" sensor while the keypad
      // shows a word, e.g. it may be showing "on", which currently decodes
      // as "HL").
      //
      //   pattern  segments lit   shape   currently returns
      //   0x5C     C D E G        'o'     'H'  (a real H is B C E F G = 0x76)
      //   0x54     C E G          'n'     'L'  (a real L is D E F     = 0x38)
      //   0x5F     A B C D E G    'a'     'S'  (a real S is identical to 5 = 0x6D)
      // ---------------------------------------------------------------------
      case 0x5C:
        return 'H'; // segments CDEG - see TODO above
      case 0x54:
        return 'L'; // segments CEG - see TODO above
      case 0x5F:
        return 'S'; // segments ABCDEG - see TODO above

      // Proposed replacement for the three cases above. To apply, delete the
      // three cases above and uncomment these:
      //
      // case 0x5C:
      //   return 'o'; // CDEG
      // case 0x54:
      //   return 'n'; // CEG
      // case 0x5F:
      //   return 'a'; // ABCDEG
      //
      // Proposed additions (no existing case uses these patterns, so they can
      // be uncommented on their own):
      //
      // True H and L, in case the keypad does show them:
      // case 0x76:
      //   return 'H'; // BCEFG
      // case 0x38:
      //   return 'L'; // DEF
      //
      // Alternative digit shapes used by many 7-segment displays. Harmless if
      // this keypad never shows them, but avoids '?' if it does:
      // case 0x7D:
      //   return '6'; // ACDEFG (6 with top bar)
      // case 0x6F:
      //   return '9'; // ABCDFG (9 with bottom bar)
      // case 0x27:
      //   return '7'; // ABCF (7 with left hook)

      default:
        ESP_LOGW(TAG, "Unknown 7-segment pattern: 0x%02X", pattern);
        return '?';
      }
    }

    std::string ActronAirKeypad::get_display_string() const {

      using L = LedIndex;

      // Extract segment bits for each digit (GFEDCBA pattern)
      auto extract = [this](L a, L b, L c, L d, L e, L f, L g) {
        return static_cast<uint8_t>((get_pulse(g) << 6) | (get_pulse(f) << 5) |
                                    (get_pulse(e) << 4) | (get_pulse(d) << 3) |
                                    (get_pulse(c) << 2) | (get_pulse(b) << 1) |
                                    get_pulse(a));
      };

      uint8_t d1 = extract(L::DIGIT1_A, L::DIGIT1_B, L::DIGIT1_C, L::DIGIT1_D,
                          L::DIGIT1_E, L::DIGIT1_F, L::DIGIT1_G);
      uint8_t d2 = extract(L::DIGIT2_A, L::DIGIT2_B, L::DIGIT2_C, L::DIGIT2_D,
                          L::DIGIT2_E, L::DIGIT2_F, L::DIGIT2_G);
      uint8_t d3 = extract(L::DIGIT3_A, L::DIGIT3_B, L::DIGIT3_C, L::DIGIT3_D,
                          L::DIGIT3_E, L::DIGIT3_F, L::DIGIT3_G);

      char c1 = decode_digit(d1);
      char c2 = decode_digit(d2);
      char c3 = decode_digit(d3);

      std::string result;
      result += c1;
      result += c2;
      if (get_pulse(L::DP)) {
        result += '.';
      }
      result += c3;
      return result;

    }

    float ActronAirKeypad::get_setpoint_value(const std::string &display_string) const {

      if (display_string.length() < 3) {
        return NAN; // Invalid display length
      }

      const char *start = display_string.data();
      const char *end = display_string.data() + display_string.size();

      // Trim leading and trailing spaces (blank digits)
      while (start < end && std::isspace(static_cast<unsigned char>(*start))) {
        ++start;
      }
      while (end > start && std::isspace(static_cast<unsigned char>(*(end - 1)))) {
        --end;
      }

      float display_value = 0;
      const auto res = std::from_chars(start, end, display_value, std::chars_format::general);

      // from_chars reports success after parsing only a prefix ("2?.5" -> 2),
      // so also require that the whole string was consumed.
      if (res.ec != std::errc() || res.ptr != end) {
        ESP_LOGD(TAG, "Display is not a number: '%s'", display_string.c_str());
        return NAN;
      }

      if (display_value < SETPOINT_MIN_C || display_value > SETPOINT_MAX_C) {
        ESP_LOGD(TAG, "Display value %.1f is outside the setpoint range, ignoring", display_value);
        return NAN;
      }

      return display_value;
    }

    void IRAM_ATTR ActronAirKeypad::handle_interrupt(ActronAirKeypad *keypad) {
      const uint64_t now_us = esp_timer_get_time();

      if (keypad->last_intr_us_ == 0) {
        // First interrupt - just initialize timestamp
        keypad->last_intr_us_ = now_us;
        return;
      }

      // Calculate time since last pulse and save timestamp for next calculation
      const uint64_t prev_intr_us = keypad->last_intr_us_;
      const uint64_t delta_us = now_us - prev_intr_us;

      if (delta_us < DEBOUNCE_US) {
        // We are within the debounce period - ignore this pulse
        return;
      }

      keypad->last_intr_us_ = now_us;

      uint64_t frame_age_us = 0;
      // Calculate age of current frame if we have seen a start condition - this is used to detect if we have timed out waiting for the rest of the frame
      if (keypad->frame_start_us_ != 0) {
        frame_age_us = now_us - keypad->frame_start_us_;
      }

      const uint8_t idx = keypad->local_num_pulses_;

      // Buffer start is the first pulse after an extended period of inactivity
      // (start condition = START_CONDITION_US without pulses).
      // This indicates the start of a new frame - publish last frame (if valid), reset state and start collecting pulses.
      // Note: a frame is therefore handed to the main loop one frame-gap after
      // it was received, when the next frame begins.
      if (delta_us >= START_CONDITION_US) {

        if (keypad->in_frame_) {
          // We have a full frame - publish it
          if (idx == NPULSE) {
            keypad->pulse_bits_.store(keypad->local_pulse_bits_, std::memory_order_relaxed);
            keypad->last_error_code_.store(ERROR_NONE, std::memory_order_relaxed);
          }
          else if (idx > NPULSE) {
            // We have more pulses than expected
            keypad->last_error_code_.store(ERROR_FRAME_OVERFLOW, std::memory_order_relaxed);
            keypad->error_count_.fetch_add(1, std::memory_order_relaxed);
          } else {
            // Not a full frame
            keypad->last_error_code_.store(ERROR_INCOMPLETE_FRAME, std::memory_order_relaxed);
            keypad->error_count_.fetch_add(1, std::memory_order_relaxed);
          }

          // Save state and signal main loop to process frame or error
          keypad->num_pulses_.store(idx, std::memory_order_release);
          keypad->signal_main_loop_.store(true, std::memory_order_release);
          keypad->enable_loop_soon_any_context();
        }

        // Reset staging buffer for new frame
        keypad->local_pulse_bits_ = 0;
        keypad->local_num_pulses_ = 0;
        keypad->frame_start_us_ = now_us;
        keypad->in_frame_ = true;

        return;
      }

      if (!keypad->in_frame_) {
        // We haven't seen a start condition yet - ignore any pulses
        return;
      }

      // Check error conditions before processing pulse - if any of these are true then the current frame is invalid and we can abort early.
      // If a bit boundary time has elapsed then we missed some pulses.
      if (delta_us > BIT_BOUNDARY_US) {
        if (idx == NPULSE) {
          // The frame is already complete and is waiting for the next start
          // condition, so this edge is noise in the inter-frame gap. Ignore
          // it entirely: restoring the timestamp means the complete frame is
          // kept and the next real start condition is still recognised.
          keypad->last_intr_us_ = prev_intr_us;
          return;
        }
        keypad->in_frame_ = false;
        keypad->num_pulses_.store(idx, std::memory_order_release);
        keypad->last_error_code_.store(ERROR_BIT_BOUNDARY, std::memory_order_relaxed);
        keypad->error_count_.fetch_add(1, std::memory_order_relaxed);
        keypad->signal_main_loop_.store(true, std::memory_order_release);
        keypad->enable_loop_soon_any_context();
        return;
      }

      // If the frame has run for longer than a frame can last then it is invalid.
      if (frame_age_us > FRAME_TIMEOUT_US) {
        keypad->in_frame_ = false;
        keypad->num_pulses_.store(idx, std::memory_order_release);
        keypad->last_error_code_.store(ERROR_FRAME_TIMEOUT, std::memory_order_relaxed);
        keypad->error_count_.fetch_add(1, std::memory_order_relaxed);
        keypad->signal_main_loop_.store(true, std::memory_order_release);
        keypad->enable_loop_soon_any_context();
        return;
      }

      // Set bit in staging buffer if pulse is short (logic 1)
      if (delta_us < PULSE_THRESHOLD_US && idx < NPULSE) {
        keypad->local_pulse_bits_ |= (1ULL << idx);
      }

      keypad->local_num_pulses_ = idx + 1;

    }

    void ActronAirKeypad::setup() {
      if (!pin_) {
        ESP_LOGE(TAG, "Pin not configured");
        this->mark_failed();
        return;
      }

      pin_->setup();
      pin_->attach_interrupt(handle_interrupt, this, gpio::INTERRUPT_FALLING_EDGE);

      // Publish the counters straight away so they read 0 rather than unknown.
      if (error_count_sensor_) {
        error_count_sensor_->publish_state(0);
      }
      if (status_count_sensor_) {
        status_count_sensor_->publish_state(0);
      }

      // loop() is disabled while no frames arrive, so signal loss is checked
      // from a timer instead.
      this->set_interval("signal_check", SIGNAL_CHECK_INTERVAL_MS,
                         [this]() { this->check_signal_(); });
    }

    void ActronAirKeypad::check_signal_() {
      if (signal_lost_) {
        return;
      }
      if (millis() - last_frame_ms_ > SIGNAL_TIMEOUT_MS) {
        signal_lost_ = true;
        ESP_LOGW(TAG, "No valid frame from the keypad for %u ms - check the status wire",
                 static_cast<unsigned>(SIGNAL_TIMEOUT_MS));
        this->status_set_warning();
      }
    }

    void ActronAirKeypad::loop() {

      // If we haven't been signaled by the ISR then nothing to do
      if (!this->signal_main_loop_.load(std::memory_order_acquire)) {
        this->disable_loop();
        return;
      }

      // Reset signal for main loop
      this->signal_main_loop_.store(false, std::memory_order_release);

      const uint8_t num_pulses = num_pulses_.load(std::memory_order_acquire);

      if (num_pulses != NPULSE) {
        const uint8_t error_code = this->last_error_code_.load(std::memory_order_relaxed);
        ESP_LOGD(TAG, "%u bits received (data error code: %u)", num_pulses, error_code);

        // Publish error count even if we don't have a full frame - useful for troubleshooting partial frames
        if (error_count_sensor_) {
          error_count_sensor_->publish_state(
              error_count_.load(std::memory_order_relaxed));
        }
        return;
      }

      // Full frame. No InterruptLock needed - single atomic load
      const uint64_t bits = pulse_bits_.load(std::memory_order_acquire);

      last_frame_ms_ = millis();
      if (signal_lost_) {
        signal_lost_ = false;
        ESP_LOGI(TAG, "Keypad signal restored");
        this->status_clear_warning();
      }

      // Same as the frame already published - nothing to do
      if (have_frame_ && bits == this->pulses_) {
        match_count_ = 0;
        return;
      }

      // Changed frame: only accept it once it has been seen
      // REQUIRED_MATCHING_FRAMES times in a row.
      if (match_count_ > 0 && bits == candidate_) {
        match_count_++;
      } else {
        candidate_ = bits;
        match_count_ = 1;
      }
      if (match_count_ < REQUIRED_MATCHING_FRAMES) {
        return;
      }

      match_count_ = 0;
      this->pulses_ = bits;
      this->have_frame_ = true;
      this->status_count_++;

      if (status_count_sensor_) { // update status count when data changes
        status_count_sensor_->publish_state(status_count_);
      }

      ESP_LOGD(TAG, "New data available");

      const bool setpoint = get_pulse(LedIndex::SETPOINT);
      const bool dp = get_pulse(LedIndex::DP);

      // Heuristic, based on observed keypad behaviour, for whether the display
      // is showing the inside temperature instead of the setpoint:
      //   - it enters inside-temperature mode when the setpoint LED goes off
      //   - it leaves that mode when the setpoint LED and the decimal point
      //     are both on again
      // This may need refining with further observation of the keypad.
      if (!inside_temp_) {
        if (!setpoint) {
          inside_temp_ = true;
          ESP_LOGD(TAG, "Display switched to inside temperature (setpoint LED off)");
        }
      } else if (setpoint && dp) {
        inside_temp_ = false;
        ESP_LOGD(TAG, "Display switched back to setpoint (setpoint LED and decimal point on)");
      }

      if (bit_string_) {
        std::string text;
        text.reserve(NPULSE);
        for (std::size_t i = 0; i < NPULSE; ++i) {
          text += ((pulses_ >> i) & 1) ? '1' : '0';
        }
        ESP_LOGD(TAG, "bit string: %s", text.c_str());
        bit_string_->publish_state(text);
      }

      // While showing inside temperature with the setpoint LED off, the zone 8
      // bit drives the "inside" indicator.
      const bool inside = (inside_temp_ && !setpoint && get_pulse(LedIndex::ZONE_8));

      const std::string display_string = get_display_string();
      display_esp_ = display_string == "E5P";
      if (lcd_string_) {
        lcd_string_->publish_state(display_string);
      }

      // If we are not displaying inside temps, we assume the display is showing
      // the setpoint temperature. Anything that is not a plausible temperature
      // is skipped, so the sensor keeps its last good value. The climate
      // entity reads display_setpoint_, which is NAN whenever the setpoint is
      // not on the display (it never uses a stale value).
      display_setpoint_ = NAN;
      if (!inside_temp_) {
        const float value = get_setpoint_value(display_string);
        display_setpoint_ = value;
        if (setpoint_temp_ && !std::isnan(value)) {
          setpoint_temp_->publish_state(value);
        }
      }

      // Set the virtual inside binary sensor.
      if (inside_) {
        inside_->publish_state(inside);
      }

      // Populate binary sensors based on mapping table.
      for (std::size_t i = 0; i < BINARY_SENSOR_COUNT; ++i) {
        if (binary_sensors_[i]) {
          const auto &mapping = BINARY_SENSOR_MAPPINGS[i];
          const bool state = get_pulse(mapping.led_index);
          binary_sensors_[i]->publish_state(mapping.invert ? !state : state);
        }
      }

      // Zones. Normally each zone sensor follows its LED.
      //
      // Inside-temperature mode is different: the user has pressed a zone key
      // and the controller is showing that zone's temperature. The keypad
      // turns every zone LED off except the zone being displayed, which
      // flashes on/off. The sensors mirror that deliberately: all zones read
      // off except the displayed zone, which follows the flashing LED.
      // In this mode only half of the zone bits carry zone information in any
      // one frame (zones 1-4 while the setpoint LED is off, zones 5-8 while it
      // is on), so the other half is forced off rather than read.
      for (std::size_t i = 0; i < ZONE_SENSOR_COUNT; ++i) {
        if (!zone_sensors_[i]) {
          continue;
        }
        const auto &mapping = ZONE_SENSOR_MAPPINGS[i];
        bool state = get_pulse(mapping.led_index);
        state = mapping.invert ? !state : state; // zones 5-8 use inverted logic
        if (inside_temp_) {
          const bool bits_valid = (i < 4) ? !setpoint : setpoint;
          state = state && bits_valid;
        }
        zone_sensors_[i]->publish_state(state);
      }

    }

    void ActronAirKeypad::dump_config() {
      ESP_LOGCONFIG(TAG, "Actron Air ESPHome:");
      LOG_PIN("  Pin: ", this->pin_);
      ESP_LOGCONFIG(TAG, "  Matching frames required: %u",
                    static_cast<unsigned>(REQUIRED_MATCHING_FRAMES));
    }

  } // namespace actron_air_esphome
} // namespace esphome
