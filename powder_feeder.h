// Motor code for the powder feeder: MKS DLC32 V2.1, driver in the X socket.
// The board's X step, direction and enable lines hang off one 74HC595 output chip,
// so a hardware timer works out each step and clocks it out to that chip.
#pragma once
#include <cstdint>
#include "driver/gpio.h"
#include "driver/gptimer.h"
#include "esp_attr.h"
#include "soc/gpio_struct.h"

namespace powder {

static const uint32_t TICK_HZ = 25000;

// CORE-BEGIN (plain logic with no hardware calls, so it can be tested on a PC)
class Core {
 public:
  volatile uint32_t inc = 0;        // speed, as a fraction of a step per tick (2^32 = one step)
  volatile int32_t remaining = 0;   // steps left in this move
  uint32_t phase = 0;
  float speed = 0;                  // steps per second
  float top = 0;
  float accel = 8000;               // steps per second, per second
  int32_t after = 0;                // follow-up move in steps (signed), used to pull powder back
  int32_t pending = 0;              // move waiting for the driver to wake up (signed)
  bool forward = true;
  bool enabled = false;
  bool held = false;
  bool easing = false;
  float idle = 0;

  bool busy() { return this->remaining > 0 || this->pending != 0 || this->after != 0; }

  // Returns false if something is already running.
  bool start(int32_t steps, float steps_per_s, bool while_held, int32_t then_steps) {
    if (this->busy() || steps == 0) return false;
    this->top = steps_per_s;
    this->held = while_held;
    this->after = then_steps;
    this->arm(steps);
    return true;
  }

  void arm(int32_t steps) {
    this->pending = steps;
    this->forward = steps > 0;
    this->enabled = true;
    this->easing = false;
    this->speed = 0;
    this->idle = 0;
  }

  // Button let go: slow down and stop. Leaves a scoop alone.
  void release() {
    if (!this->held) return;
    this->pending = 0;
    this->easing = true;
  }

  // Stop now, and forget anything queued.
  void stop() {
    this->remaining = 0;
    this->pending = 0;
    this->after = 0;
    this->inc = 0;
    this->speed = 0;
    this->held = false;
  }

  // Called about every 10 ms.
  void update(float dt) {
    if (dt > 0.05f) dt = 0.05f;
    if (this->pending != 0) {  // direction and enable went out last time round, so go
      this->speed = 200;
      this->set_rate();
      this->phase = 0;
      this->remaining = this->pending > 0 ? this->pending : -this->pending;
      this->pending = 0;
      return;
    }
    if (this->remaining > 0) {
      float stopping = this->speed * this->speed / (2 * this->accel);
      if (this->easing || this->remaining <= stopping) {
        this->speed -= this->accel * dt;
      } else {
        this->speed += this->accel * dt;
      }
      if (this->speed > this->top) this->speed = this->top;
      if (this->speed < 200) {
        this->speed = 200;
        if (this->easing) this->remaining = 0;
      }
      this->set_rate();
      return;
    }
    this->speed = 0;
    this->inc = 0;
    this->held = false;
    if (this->after != 0) {
      int32_t next = this->after;
      this->after = 0;
      this->arm(next);
      return;
    }
    this->idle += dt;
    if (this->idle > 0.5f) this->enabled = false;  // let the motor go cool when idle
  }

  void set_rate() { this->inc = (uint32_t) (this->speed / 25000.0f * 4294967296.0f); }

  // Called 25,000 times a second. True means "make a step now".
  inline __attribute__((always_inline)) bool tick() {
    if (this->remaining <= 0) return false;
    uint32_t next = this->phase + this->inc;
    bool step = next < this->phase;
    this->phase = next;
    if (step) this->remaining = this->remaining - 1;
    return step;
  }
};
// CORE-END

static bool on_tick(gptimer_handle_t timer, const gptimer_alarm_event_data_t *event, void *arg);

class Feeder {
 public:
  Core core;
  bool reverse_wiring = false;
  float steps_per_turn = 8000;
  bool armed = false;  // stays off until the buttons have been checked
  bool stop_held = false;  // stop is pressed, or its wire is loose: nothing may start

  void setup(float steps_per_turn, bool reverse_wiring) {
    this->steps_per_turn = steps_per_turn;
    this->reverse_wiring = reverse_wiring;
    for (gpio_num_t pin : {GPIO_NUM_21, GPIO_NUM_16, GPIO_NUM_17}) {
      gpio_reset_pin(pin);
      gpio_set_direction(pin, GPIO_MODE_OUTPUT);
      gpio_set_level(pin, 0);
    }
    this->base_ = this->outputs_();
    shift_out(this->base_);

    gptimer_config_t config = {};
    config.clk_src = GPTIMER_CLK_SRC_DEFAULT;
    config.direction = GPTIMER_COUNT_UP;
    config.resolution_hz = 1000000;
    if (gptimer_new_timer(&config, &this->timer_) != ESP_OK) return;
    gptimer_event_callbacks_t callbacks = {};
    callbacks.on_alarm = on_tick;
    gptimer_register_event_callbacks(this->timer_, &callbacks, this);
    gptimer_alarm_config_t alarm = {};
    alarm.alarm_count = 1000000 / TICK_HZ;
    alarm.reload_count = 0;
    alarm.flags.auto_reload_on_alarm = true;
    gptimer_set_alarm_action(this->timer_, &alarm);
    gptimer_enable(this->timer_);
    gptimer_start(this->timer_);
  }

  void update(uint32_t now_ms) {
    float dt = (now_ms - this->last_ms_) / 1000.0f;
    this->last_ms_ = now_ms;
    this->core.update(dt);
    uint8_t want = this->outputs_();
    if (want != this->base_) {
      this->base_ = want;
      this->dirty_ = true;
    }
  }

  // Turn a set amount, then pull back a little to stop dribbles.
  void turn(float turns, float rpm, float pull_back) {
    if (!this->armed || this->stop_held) return;
    this->core.start((int32_t) (turns * this->steps_per_turn), this->rate_(rpm), false,
                     -(int32_t) (pull_back * this->steps_per_turn));
  }

  // Run until released. Gives up after 15 seconds in case a button sticks or its wire comes loose.
  void run(bool forward, float rpm) {
    if (!this->armed || this->stop_held) return;
    int32_t steps = (int32_t) (this->rate_(rpm) * 15);
    this->core.start(forward ? steps : -steps, this->rate_(rpm), true, 0);
  }

  void release() { this->core.release(); }
  void stop() { this->core.stop(); }
  void hold_stop(bool pressed) {
    this->stop_held = pressed;
    if (pressed) this->core.stop();
  }
  bool busy() { return this->core.busy(); }

  // One timer tick: start a step, or end the last one.
  inline __attribute__((always_inline)) void tick() {
    if (this->core.tick()) {
      shift_out(this->base_ | (1 << 1));
      this->high_ = true;
    } else if (this->high_ || this->dirty_) {
      this->high_ = false;
      this->dirty_ = false;
      shift_out(this->base_);
    }
  }

 protected:
  gptimer_handle_t timer_ = nullptr;
  uint32_t last_ms_ = 0;
  volatile uint8_t base_ = 0;
  volatile bool dirty_ = false;
  bool high_ = false;

  float rate_(float rpm) {
    float rate = rpm / 60.0f * this->steps_per_turn;
    return rate > 10000 ? 10000 : rate;
  }

  // Output chip: 0 = driver enable (low is on), 1 = X step, 2 = X direction, 7 = beeper.
  uint8_t outputs_() {
    uint8_t value = 0;
    if (!this->core.enabled) value |= 1 << 0;
    if (this->core.forward != this->reverse_wiring) value |= 1 << 2;
    return value;
  }

  static inline __attribute__((always_inline)) void shift_out(uint8_t value) {
    for (int bit = 7; bit >= 0; bit--) {
      if (value & (1 << bit)) {
        GPIO.out_w1ts = 1UL << 21;
      } else {
        GPIO.out_w1tc = 1UL << 21;
      }
      GPIO.out_w1ts = 1UL << 16;
      GPIO.out_w1ts = 1UL << 16;  // repeated to hold the clock high a little longer
      GPIO.out_w1tc = 1UL << 16;
    }
    GPIO.out_w1ts = 1UL << 17;
    GPIO.out_w1ts = 1UL << 17;
    GPIO.out_w1tc = 1UL << 17;
  }
};

// Runs 25,000 times a second. It has to sit outside the class: the ESP32 linker
// rejects a class's own inline function when it is placed in fast memory.
static bool IRAM_ATTR on_tick(gptimer_handle_t, const gptimer_alarm_event_data_t *, void *arg) {
  static_cast<Feeder *>(arg)->tick();
  return false;
}

}  // namespace powder

static powder::Feeder feeder;
