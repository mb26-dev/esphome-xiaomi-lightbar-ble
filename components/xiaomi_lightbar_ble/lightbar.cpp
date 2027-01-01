// SPDX-License-Identifier: GPL-3.0-or-later
#include "lightbar.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include "esp_bt.h"
#include "esp_random.h"
#include "esphome/core/log.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "proto.h"

namespace esphome::xiaomi_lightbar_ble {

static const char *const TAG = "lightbar_ble";

// BLE data channels 1 (2406 MHz) and 31 (2468 MHz) match two of the four dial frequencies.
static const uint8_t CHANNELS[2] = {1, 31};
// Possible bytes in front of the payload: ADI only, or advertiser address plus ADI.
static const uint8_t HEADER_LENGTHS[2] = {6, 12};
static constexpr int PREAMBLE = 5;
static constexpr int COPIES = 2;
static constexpr float COLD_KELVIN = 6500.0f;
static constexpr float WARM_KELVIN = 2700.0f;
static constexpr uint32_t DEBOUNCE_MS = 120;

static SemaphoreHandle_t hci_done;
static std::atomic<uint16_t> hci_opcode;
static std::atomic<int> hci_status;

static void hci_can_send() {}
static int hci_received(uint8_t *d, uint16_t n) {
  if (n < 7 || d[0] != 0x04)
    return 0;
  uint16_t opcode;
  uint8_t status;
  if (d[1] == 0x0E) {  // command complete
    opcode = d[4] | d[5] << 8;
    status = d[6];
  } else if (d[1] == 0x0F) {  // command status
    opcode = d[5] | d[6] << 8;
    status = d[3];
  } else {
    return 0;
  }
  // Opcode 0 means nobody waits, so a late answer never counts for the next command.
  if (opcode != 0 && hci_opcode.load() == opcode) {
    hci_status = status;
    hci_opcode = 0;
    xSemaphoreGive(hci_done);
  }
  return 0;
}
static const esp_vhci_host_callback_t HCI_CALLBACKS = {hci_can_send, hci_received};

int LightbarHub::hci_(uint16_t opcode, const uint8_t *data, uint8_t len) {
  uint8_t buf[260] = {0x01, (uint8_t) opcode, (uint8_t) (opcode >> 8), len};
  if (len)
    memcpy(buf + 4, data, len);
  for (int i = 0; i < 50 && !esp_vhci_host_check_send_available(); i++)
    vTaskDelay(1);
  int status = -1;
  if (esp_vhci_host_check_send_available()) {
    xSemaphoreTake(hci_done, 0);
    hci_opcode = opcode;
    esp_vhci_host_send_packet(buf, len + 4);
    if (xSemaphoreTake(hci_done, pdMS_TO_TICKS(1000)))
      status = hci_status;
    hci_opcode = 0;
  }
  if (status != 0) {
    this->errors_++;
    ESP_LOGW(TAG, "HCI command %04X failed: %d", opcode, status);
  }
  return status;
}

bool LightbarHub::configure_() {
  if (this->hci_(0x0C03, nullptr, 0) != 0)  // reset
    return false;
  uint8_t map[5] = {};
  for (uint8_t ch : CHANNELS)
    map[ch / 8] |= 1 << (ch % 8);
  // Extended advertising: anonymous, not connectable, 20 ms, primary LE 1M, secondary LE 2M
  uint8_t params[25] = {};
  params[1] = 0x20;
  params[3] = 0x20;
  params[6] = 0x20;
  params[9] = 7;
  params[10] = 1;
  params[19] = 20;
  params[20] = 1;
  params[22] = 2;
  params[23] = 1;
  const uint8_t address[7] = {0, 0x11, 0x22, 0x33, 0x44, 0x55, 0xC6};
  return this->hci_(0x2014, map, sizeof(map)) == 0 && this->hci_(0x2036, params, sizeof(params)) == 0 &&
         this->hci_(0x2035, address, sizeof(address)) == 0;
}

void LightbarHub::transmit_(const Command &cmd) {
  uint8_t frame[FRAME];
  frame_make(frame, this->remote_id_, ++this->sequence_, cmd.op, cmd.step);
  uint8_t data[255];
  const size_t len =
      payload_make(data + 4, 245, frame, CHANNELS, 2, HEADER_LENGTHS, 2, COPIES, PREAMBLE);
  data[0] = 0;
  data[1] = 3;
  data[2] = 1;
  data[3] = len;
  uint8_t enable[6] = {1, 1, 0, 0, 0, 0};
  if (this->hci_(0x2037, data, len + 4) != 0 || this->hci_(0x2039, enable, sizeof(enable)) != 0)
    return;
  vTaskDelay(pdMS_TO_TICKS(this->send_time_.load()));
  enable[0] = 0;
  this->hci_(0x2039, enable, sizeof(enable));
  this->frames_++;
}

void LightbarHub::task_() {
  const bool ready = this->configure_();
  if (!ready)
    ESP_LOGE(TAG, "Bluetooth controller setup failed");
  Command cmd;
  while (true) {
    if (xQueueReceive(this->commands_, &cmd, portMAX_DELAY) != pdTRUE)
      continue;
    if (ready)
      this->transmit_(cmd);
    this->pending_--;
  }
}

void LightbarHub::queue_(const Command *commands, int count) {
  if (this->commands_ == nullptr)
    return;
  // All or nothing: a level needs both of its frames.
  if (uxQueueSpacesAvailable(this->commands_) < (UBaseType_t) count) {
    this->errors_++;
    return;
  }
  for (int i = 0; i < count; i++) {
    this->pending_++;
    xQueueSend(this->commands_, &commands[i], 0);
  }
}

void LightbarHub::setup() {
  hci_done = xSemaphoreCreateBinary();
  QueueHandle_t queue = xQueueCreate(16, sizeof(Command));
  if (hci_done == nullptr || queue == nullptr) {
    ESP_LOGE(TAG, "Not enough memory");
    this->mark_failed();
    return;
  }
  esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT);
  esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
  esp_err_t err = esp_bt_controller_init(&cfg);
  if (err == ESP_OK)
    err = esp_bt_controller_enable(ESP_BT_MODE_BLE);
  if (err == ESP_OK)
    err = esp_vhci_host_register_callback(&HCI_CALLBACKS);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Bluetooth controller: %s", esp_err_to_name(err));
    this->mark_failed();
    return;
  }
  esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_DEFAULT, ESP_PWR_LVL_P20);
  esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, ESP_PWR_LVL_P20);
  this->sequence_ = esp_random();
  this->commands_ = queue;
  if (xTaskCreate([](void *arg) { static_cast<LightbarHub *>(arg)->task_(); }, "lightbar", 4096, this, 5, nullptr) !=
      pdPASS) {
    ESP_LOGE(TAG, "Could not start the radio task");
    this->commands_ = nullptr;
    this->mark_failed();
  }
}

void LightbarHub::dump_config() {
  ESP_LOGCONFIG(TAG, "Xiaomi light bar over BLE:\n  Send time per frame: %u ms", (unsigned) this->send_time_.load());
}

light::LightTraits LightbarLight::get_traits() {
  auto traits = light::LightTraits();
  traits.set_supported_color_modes({light::ColorMode::COLOR_TEMPERATURE});
  traits.set_min_mireds(1000000.0f / COLD_KELVIN);
  traits.set_max_mireds(1000000.0f / WARM_KELVIN);
  return traits;
}

static int to_level(float fraction) {
  return std::clamp((int) lroundf(fraction * MAX_LEVEL), 0, MAX_LEVEL);
}

void LightbarLight::write_state(light::LightState *state) {
  const auto &v = state->current_values;
  this->want_.on = v.is_on();
  if (this->want_.on || this->adopt_) {
    this->want_.brightness = to_level(v.get_brightness());
    const float mireds = v.get_color_temperature();
    if (mireds > 0)
      this->want_.color = to_level((1000000.0f / mireds - WARM_KELVIN) / (COLD_KELVIN - WARM_KELVIN));
  }
  if (this->adopt_) {
    this->adopt_ = false;
    this->sent_ = this->want_;
    this->dirty_ = false;
    return;
  }
  this->dirty_ = true;
  this->dirty_since_ = millis();
}

void LightbarLight::loop() {
  // Waiting while the radio is busy merges slider movements into the latest value.
  if (!this->dirty_ || this->hub_->busy() || millis() - this->dirty_since_ < DEBOUNCE_MS)
    return;
  this->dirty_ = false;
  bool sent = false;
  if (this->want_.on != this->sent_.on) {
    this->hub_->toggle_power();
    sent = true;
  }
  if (this->want_.on) {
    // The same values again mean "apply them", for example after the dial was used.
    const bool brightness = this->want_.brightness != this->sent_.brightness;
    const bool color = this->want_.color != this->sent_.color;
    const bool all = !sent && !brightness && !color;
    if (brightness || all)
      this->hub_->set_level(OP_BRIGHTER, this->want_.brightness);
    if (color || all)
      this->hub_->set_level(OP_COOLER, this->want_.color);
  }
  this->sent_ = this->want_;
}

void LightbarLight::sync_power() {
  if (this->state_ == nullptr)
    return;
  this->adopt_ = true;
  this->state_->toggle().set_transition_length(0).perform();
}

void LightbarLight::resend() {
  if (!this->want_.on)
    return;
  this->hub_->set_level(OP_BRIGHTER, this->want_.brightness);
  this->hub_->set_level(OP_COOLER, this->want_.color);
}

void LightbarLight::set_levels(int brightness, int color) {
  auto call = this->state_->turn_on();
  // Level 0 is still lit, so never pass a brightness of zero.
  call.set_brightness(std::max(brightness / (float) MAX_LEVEL, 0.01f));
  call.set_color_temperature(1000000.0f / (WARM_KELVIN + color * (COLD_KELVIN - WARM_KELVIN) / MAX_LEVEL));
  call.set_transition_length(0);
  call.perform();
}

void LightbarLight::step(int axis, int delta) {
  int brightness = this->want_.brightness, color = this->want_.color;
  int &value = axis == 0 ? brightness : color;
  value = std::clamp(value + delta, 0, MAX_LEVEL);
  if (this->want_.on && brightness == this->want_.brightness && color == this->want_.color)
    return;  // already at the end of the scale
  this->set_levels(brightness, color);
}

}  // namespace esphome::xiaomi_lightbar_ble
