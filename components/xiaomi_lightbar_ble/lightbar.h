// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include "esphome/components/light/light_output.h"
#include "esphome/core/component.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

namespace esphome::xiaomi_lightbar_ble {

// Command codes of the dial, see lamperez/xiaomi-lightbar-nrf24.
static constexpr uint8_t OP_POWER = 1;
static constexpr uint8_t OP_COOLER = 2;
static constexpr uint8_t OP_BRIGHTER = 4;
static constexpr int MAX_LEVEL = 15;

// Owns the Bluetooth controller. All radio work runs in its own task.
class LightbarHub : public Component {
 public:
  struct Command {
    uint8_t op;
    int8_t step;
  };

  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }
  void set_remote_id(uint32_t id) { this->remote_id_ = id; }
  void set_send_time(uint32_t ms) { this->send_time_ = ms; }
  uint32_t get_send_time() const { return this->send_time_; }

  void toggle_power() {
    const Command cmd{OP_POWER, 0};
    this->queue_(&cmd, 1);
  }
  // Absolute level. The first frame saturates at the minimum without being shown, the second applies the level.
  void set_level(uint8_t op, int level) {
    const Command cmds[2] = {{op, -16}, {op, (int8_t) level}};
    this->queue_(cmds, 2);
  }
  bool busy() const { return this->pending_ > 0; }
  uint32_t frames_sent() const { return this->frames_; }
  uint32_t errors() const { return this->errors_; }

 protected:
  void queue_(const Command *commands, int count);
  void task_();
  bool configure_();
  void transmit_(const Command &cmd);
  int hci_(uint16_t opcode, const uint8_t *data, uint8_t len);

  uint32_t remote_id_{0};
  std::atomic<uint32_t> send_time_{240};
  std::atomic<int> pending_{0};
  std::atomic<uint32_t> frames_{0};
  std::atomic<uint32_t> errors_{0};
  QueueHandle_t commands_{nullptr};
  uint8_t sequence_{0};
};

// The lamp sends nothing back, so the state is an estimate.
class LightbarLight : public light::LightOutput, public Component {
 public:
  void set_hub(LightbarHub *hub) { this->hub_ = hub; }
  light::LightTraits get_traits() override;
  void setup_state(light::LightState *state) override { this->state_ = state; }
  void write_state(light::LightState *state) override;
  void loop() override;
  // Flip the shown power state without sending anything.
  void sync_power();
  // Send brightness and color again, for example after the dial was used.
  void resend();

  bool is_on() const { return this->want_.on; }
  int brightness_level() const { return this->want_.brightness; }
  int color_level() const { return this->want_.color; }
  // Change by steps (axis 0 = brightness, 1 = color). Turns the estimate on if it was off.
  void step(int axis, int delta);
  void set_levels(int brightness, int color);

 protected:
  struct Levels {
    bool on{false};
    int brightness{MAX_LEVEL};
    int color{0};
  };
  LightbarHub *hub_{nullptr};
  light::LightState *state_{nullptr};
  Levels want_;
  Levels sent_;
  bool adopt_{true};  // take the next state over without sending (boot, sync)
  bool dirty_{false};
  uint32_t dirty_since_{0};
};

}  // namespace esphome::xiaomi_lightbar_ble
