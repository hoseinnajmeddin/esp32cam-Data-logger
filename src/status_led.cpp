#include <Arduino.h>
#include <esp_timer.h>
#include "config.h"
#include "status_led.h"
#include "status_logic.h"

namespace {
constexpr bool isolatedPin(int pin) {
    // Camera-only or on-board LED pins; no UART, SD, flash or PSRAM nets.
    return pin == 0 || pin == 5 || pin == 18 || pin == 19 || pin == 21 ||
           pin == 22 || pin == 23 || pin == 25 || pin == 26 || pin == 27 ||
           pin == 32 || pin == 33;
}
static_assert(isolatedPin(cfg::BLUE_LED_PIN),
              "LED pin conflicts with SD/UART/PSRAM or is not a supported output");
static_assert(cfg::LED_SILENCE_MS > 0 && cfg::LED_SILENCE_MS < cfg::SESSION_GAP_MS,
              "Silence timeout must be shorter than session gap");
static_assert(cfg::LED_SLOW_HALF_MS > 0 && cfg::LED_FAST_HALF_MS > 0,
              "Blink durations must be nonzero");
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
indicators::State state({cfg::LED_SILENCE_MS, cfg::SESSION_GAP_MS,
    cfg::LED_SLOW_HALF_MS, cfg::LED_FAST_HALF_MS});

void drive(int pin, bool on, bool activeLow) {
    digitalWrite(pin, (on != activeLow) ? HIGH : LOW);
}
void apply(const indicators::Lights &lights) {
    drive(cfg::BLUE_LED_PIN, lights.blue, cfg::BLUE_LED_ACTIVE_LOW);
}
uint64_t nowMs() { return static_cast<uint64_t>(esp_timer_get_time()) / 1000; }
void task(void *) {
    for (;;) {
        const uint64_t now = nowMs();
        // Keep GPIO updates in the same short lock as fault(), avoiding a
        // stale normal pattern being applied after a fault from another task.
        portENTER_CRITICAL(&lock);
        apply(state.sample(now));
        portEXIT_CRITICAL(&lock);
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
}
namespace statusLed {
void begin() {
    pinMode(cfg::BLUE_LED_PIN, OUTPUT);
    apply({true, indicators::Phase::Boot});
}
bool startTask() {
    return xTaskCreatePinnedToCore(task, "status_led", 2048, nullptr, 1, nullptr, 1) == pdPASS;
}
void ready() {
    portENTER_CRITICAL(&lock); state.ready(); portEXIT_CRITICAL(&lock);
}
void received(uint64_t ms) {
    portENTER_CRITICAL(&lock); state.received(ms); portEXIT_CRITICAL(&lock);
}
void syncedThrough(uint64_t ms) {
    portENTER_CRITICAL(&lock); state.syncedThrough(ms); portEXIT_CRITICAL(&lock);
}
void warning() {
    portENTER_CRITICAL(&lock);
    state.warning(); apply({false, indicators::Phase::Error});
    portEXIT_CRITICAL(&lock);
}
void fault() {
    portENTER_CRITICAL(&lock);
    state.fault(); apply({false, indicators::Phase::Error});
    portEXIT_CRITICAL(&lock);
}
}
