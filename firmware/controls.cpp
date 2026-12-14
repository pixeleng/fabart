#include "controls.h"

#include <Preferences.h>
#include <WiFi.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <freertos/queue.h>
#include <sys/time.h>
#include "board_display.h"
#include "transit.h"
#include "wifi_connection.h"

BoardSettings boardSettings;

void loadBoardSettings() {
  Preferences storage;
  BoardSettings saved;
  if (storage.begin("fabart", true) &&
      storage.getBytesLength("settings-v1") == sizeof(saved) &&
      storage.getBytes("settings-v1", &saved, sizeof(saved)) == sizeof(saved) && saved.valid()) {
    boardSettings = saved;
  }
}

static bool saveBoardSettings(const BoardSettings &settings) {
  Preferences storage;
  return storage.begin("fabart") &&
      storage.putBytes("settings-v1", &settings, sizeof(settings)) == sizeof(settings);
}

ClockEditor clockEditor;
BoardSettings draftSettings;

namespace {
constexpr gpio_num_t CLOCK_KEYS[] = {GPIO_NUM_2, GPIO_NUM_3, GPIO_NUM_5};
constexpr unsigned long KEY_DEBOUNCE_MS = 8;
constexpr unsigned long SAVE_HOLD_MS = 700;
struct ClockKeyEdge {
  unsigned long at;
  uint8_t key;
  bool down;
};
QueueHandle_t clockKeyEdges;
bool buttonWakeReady = false;
}

void openClockEditor(time_t now) {
  const bool missingTime = now < CLOCK_SET;
  const auto seed = missingTime ? latestTimetable() : now;
  clockEditor.open(seed, missingTime);
  draftSettings = boardSettings;
}

static void adjustSetting(int step) {
  const auto stepChoice = [step](int current, int count) {
    return (current + step + count) % count;
  };
  switch (clockEditor.field) {
    case ClockEditor::Country:
      draftSettings.country = stepChoice(draftSettings.country, std::size(COUNTRY_CODES));
      break;
    case ClockEditor::TimeZone: {
      const auto index = findTimeZone(draftSettings.timeZone) - std::begin(TIME_ZONES);
      draftSettings.timeZone = TIME_ZONES[stepChoice(index, std::size(TIME_ZONES))].id;
      break;
    }
    case ClockEditor::Refresh:
      draftSettings.refreshSeconds = stepInterval(
          std::begin(REFRESH_INTERVALS), std::end(REFRESH_INTERVALS),
          draftSettings.refreshSeconds, step);
      break;
    case ClockEditor::FullRefresh:
      draftSettings.fullRefreshSeconds = stepInterval(
          std::begin(FULL_REFRESH_INTERVALS), std::end(FULL_REFRESH_INTERVALS),
          draftSettings.fullRefreshSeconds, step);
      break;
    case ClockEditor::Countdowns:
      draftSettings.countdowns = !draftSettings.countdowns;
      break;
    case ClockEditor::WalkingTime:
      draftSettings.walkingTime = !draftSettings.walkingTime;
      break;
    default:
      clockEditor.adjust(step);
      break;
  }
  clockEditor.error = nullptr;
}

bool setBoardTimeZone(uint8_t zone) {
  if (setenv("TZ", findTimeZone(zone)->rule, 1) != 0) {
    return false;
  }
  tzset();
  return true;
}

static void saveEditor() {
  const bool setClock = clockEditor.timeEdited ||
      (time(nullptr) < CLOCK_SET && clockEditor.field <= ClockEditor::Minute);
  const bool zoneChanged = draftSettings.timeZone != boardSettings.timeZone;
  const bool countryChanged = draftSettings.country != boardSettings.country;
  if (zoneChanged && !setBoardTimeZone(draftSettings.timeZone)) {
    clockEditor.error = "Zeitzone konnte nicht gesetzt werden.";
    return;
  }
  const time_t timestamp = setClock ? clockEditor.timestamp() : 0;
  if (setClock && timestamp < CLOCK_SET) {
    if (zoneChanged) {
      setBoardTimeZone(boardSettings.timeZone);
    }
    clockEditor.error = "Diese Ortszeit ist ungültig.";
    clockEditor.field = ClockEditor::Hour;
    return;
  }
  if (draftSettings != boardSettings) {
    if (!saveBoardSettings(draftSettings)) {
      if (zoneChanged) {
        setBoardTimeZone(boardSettings.timeZone);
      }
      clockEditor.error = "Einstellungen konnten nicht gespeichert werden.";
      return;
    }
    boardSettings = draftSettings;
  }
  if (countryChanged) {
    stopWifi();
    if (wifiState == WifiState::Offline) {
      WiFi.scanDelete();
      beginWifiScan();
    }
  }
  const timeval value{timestamp, 0};
  if (setClock && settimeofday(&value, nullptr) != 0) {
    clockEditor.error = "Uhrzeit konnte nicht gesetzt werden.";
    return;
  }
  const auto now = time(nullptr);
  if (now < CLOCK_SET) {
    openClockEditor(now);
  } else {
    clockEditor.field = ClockEditor::Closed;
  }
}

static bool applyClockKey(uint8_t key, bool held) {
  if (!clockEditor.active()) {
    if (key != 2) {
      return false;
    }
    openClockEditor(time(nullptr));
  } else if (key != 2) {
    adjustSetting(key == 0 ? -1 : 1);
  } else if (!held) {
    clockEditor.nextField();
  } else {
    saveEditor();
  }
  return true;
}

static void ARDUINO_ISR_ATTR recordClockKey(void *arg) {
  const auto key = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(arg));
  const ClockKeyEdge edge{millis(), key, gpio_get_level(CLOCK_KEYS[key]) == 0};
  xQueueSendFromISR(clockKeyEdges, &edge, nullptr);
}

bool updateClockEditor(bool &keysIdle) {
  struct Button {
    unsigned long changedAt = 0;
    unsigned long pressedAt = 0;
    bool raw = false;
    bool down = false;
    bool handled = false;
  };
  static Button buttons[std::size(CLOCK_KEYS)];
  bool edited = false;
  const auto advance = [&](unsigned long now) {
    for (uint8_t key = 0; key < std::size(CLOCK_KEYS); ++key) {
      auto &button = buttons[key];
      if (button.raw != button.down && now - button.changedAt >= KEY_DEBOUNCE_MS) {
        button.down = button.raw;
        if (button.down) {
          button.pressedAt = button.changedAt;
          button.handled = key != 2 || !clockEditor.active();
          if (button.handled) {
            edited |= applyClockKey(key, false);
          }
        } else if (!button.handled) {
          edited |= applyClockKey(key, button.changedAt - button.pressedAt >= SAVE_HOLD_MS);
        }
      }
      if (button.down && button.raw && !button.handled &&
          now - button.pressedAt >= SAVE_HOLD_MS) {
        button.handled = true;
        edited |= applyClockKey(key, true);
      }
    }
  };

  ClockKeyEdge edge;
  while (xQueueReceive(clockKeyEdges, &edge, 0) == pdTRUE) {
    advance(edge.at);
    auto &button = buttons[edge.key];
    if (button.raw != edge.down) {
      button.raw = edge.down;
      button.changedAt = edge.at;
    }
  }
  advance(millis());
  keysIdle = std::none_of(std::begin(buttons), std::end(buttons),
                         [](const Button &button) { return button.raw || button.down; });
  return edited;
}

static void recordClockWake() {
  const auto wakePins = esp_sleep_get_ext1_wakeup_status();
  const auto now = millis();
  for (uint8_t key = 0; key < std::size(CLOCK_KEYS); ++key) {
    if (wakePins & (1ULL << CLOCK_KEYS[key])) {
      // The wake latch can report a press even if the key is already released.
      const ClockKeyEdge press{now - KEY_DEBOUNCE_MS, key, true};
      xQueueSendToFront(clockKeyEdges, &press, 0);
      if (gpio_get_level(CLOCK_KEYS[key]) != 0) {
        const ClockKeyEdge release{now, key, false};
        xQueueSend(clockKeyEdges, &release, 0);
      }
    }
  }
}

void initControls() {
  static StaticQueue_t keyQueue;
  static uint8_t keyStorage[64 * sizeof(ClockKeyEdge)];
  clockKeyEdges = xQueueCreateStatic(64, sizeof(ClockKeyEdge), keyStorage, &keyQueue);
  uint64_t wakePins = 0;
  for (uintptr_t key = 0; key < std::size(CLOCK_KEYS); ++key) {
    const auto pin = CLOCK_KEYS[key];
    pinMode(pin, INPUT_PULLUP);
    attachInterruptArg(pin, recordClockKey, reinterpret_cast<void *>(key), CHANGE);
    wakePins |= 1ULL << pin;
  }
  buttonWakeReady = esp_sleep_enable_ext1_wakeup_io(wakePins, ESP_EXT1_WAKEUP_ANY_LOW) == ESP_OK;
  if (!buttonWakeReady) {
    Serial.println("Clock button wakeup unavailable");
  }
}

void sleepBetweenRefreshes(bool keysIdle, unsigned long lastDraw, unsigned long refreshMs) {
  if (!clockEditor.active() && wifiState == WifiState::Offline &&
      keysIdle && buttonWakeReady &&
      WiFi.getMode() == WIFI_OFF) {
    const auto sinceRetry = millis() - wifiStateSince;
    const auto sinceDraw = millis() - lastDraw;
    if (sinceRetry >= WIFI_RETRY_MS || sinceDraw >= refreshMs) {
      return;
    }
    const auto untilRetry = WIFI_RETRY_MS - sinceRetry;
    const auto sleepMs = std::min(untilRetry, refreshMs - sinceDraw);
    if (esp_sleep_enable_timer_wakeup(uint64_t(sleepMs) * 1000) == ESP_OK &&
        uxQueueMessagesWaiting(clockKeyEdges) == 0 &&
        esp_light_sleep_start() == ESP_OK) {
      recordClockWake();
      return;
    }
  }
  delay(5);
}
