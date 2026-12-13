#include "board_display.h"

#include <Seeed_GFX.h>
#include <optional>
#include <regex>
#include <utility>
#include "transit.h"

namespace {
constexpr int BATTERY_ADC_ENABLE_PIN = 6;
Seeed_GFX display(Seeed_Product::Seeed_ePaper_7INCH5);
std::optional<std::regex> headsignPatterns[STOP_COUNT];

uint8_t bitmapGlyph(uint16_t code) {
  if (code >= ' ' && code <= '~') {
    return code;
  }
  // The built-in bitmap font indexes glyphs by CP437 byte.
  // shortcut: only the listed non-ASCII glyphs are supported, use a Unicode font for more scripts.
  static constexpr std::pair<char16_t, uint8_t> glyphs[] = {
    {u'Ç', 0x80}, {u'ü', 0x81}, {u'é', 0x82}, {u'â', 0x83},
    {u'ä', 0x84}, {u'à', 0x85}, {u'å', 0x86}, {u'ç', 0x87},
    {u'ê', 0x88}, {u'ë', 0x89}, {u'è', 0x8A}, {u'ï', 0x8B},
    {u'î', 0x8C}, {u'ì', 0x8D}, {u'Ä', 0x8E}, {u'Å', 0x8F},
    {u'É', 0x90}, {u'æ', 0x91}, {u'Æ', 0x92}, {u'ô', 0x93},
    {u'ö', 0x94}, {u'ò', 0x95}, {u'û', 0x96}, {u'ù', 0x97},
    {u'ÿ', 0x98}, {u'Ö', 0x99}, {u'Ü', 0x9A}, {u'¢', 0x9B},
    {u'£', 0x9C}, {u'¥', 0x9D}, {u'₧', 0x9E}, {u'ƒ', 0x9F},
    {u'á', 0xA0}, {u'í', 0xA1}, {u'ó', 0xA2}, {u'ú', 0xA3},
    {u'ñ', 0xA4}, {u'Ñ', 0xA5}, {u'ª', 0xA6}, {u'º', 0xA7},
    {u'¿', 0xA8}, {u'⌐', 0xA9}, {u'¬', 0xAA}, {u'½', 0xAB},
    {u'¼', 0xAC}, {u'¡', 0xAD}, {u'«', 0xAE}, {u'»', 0xAF},
    {u'ß', 0xE1},
  };
  for (const auto &[unicode, glyph] : glyphs) {
    if (unicode == code) {
      return glyph;
    }
  }
  return '?';
}

void drawText(int x, int y, const char *text, uint8_t scale, int width,
              bool right = false, bool inverted = false) {
  uint8_t glyphs[64];
  const int advance = 6 * scale;
  const auto limit = std::min<size_t>(width / advance, sizeof(glyphs));
  const uint16_t length = strnlen(text, UINT16_MAX);
  uint16_t offset = 0;
  size_t count = 0;
  while (offset < length && count < limit) {
    uint16_t code = display.decodeUTF8(reinterpret_cast<uint8_t *>(const_cast<char *>(text)),
                                       &offset, length - offset);
    glyphs[count++] = bitmapGlyph(code);
  }
  if (offset < length && count >= 3) {
    std::fill_n(glyphs + count - 3, 3, '.');
  }
  if (right) {
    x -= count * advance;
  }
  const uint32_t foreground = inverted ? TFT_WHITE : TFT_BLACK;
  const uint32_t background = inverted ? TFT_BLACK : TFT_WHITE;
  for (size_t i = 0; i < count; ++i) {
    display.drawChar(x, y, glyphs[i], foreground, background, scale);
    x += advance;
  }
}

int batteryPercent(int millivolts) {
  // Approximate single-cell LiPo curve. USB charging and load shift the voltage.
  constexpr int voltage[] = {3300, 3550, 3700, 3800, 3950, 4100, 4200};
  constexpr int percent[] = {0, 5, 20, 50, 75, 90, 100};
  if (millivolts <= voltage[0]) {
    return 0;
  }
  for (size_t i = 1; i < sizeof(voltage) / sizeof(voltage[0]); ++i) {
    if (millivolts <= voltage[i]) {
      return map(millivolts, voltage[i - 1], voltage[i], percent[i - 1], percent[i]);
    }
  }
  return 100;
}

void drawBatteryLevel() {
  constexpr int sampleCount = 8;
  int total = 0;
  digitalWrite(BATTERY_ADC_ENABLE_PIN, HIGH);
  delay(10);
  for (int i = 0; i < sampleCount; ++i) {
    total += analogReadMilliVolts(A0);
  }
  digitalWrite(BATTERY_ADC_ENABLE_PIN, LOW);
  const int millivolts = total * 2 / sampleCount;  // Equal resistors halve VBAT.
  if (millivolts < 2800 || millivolts > 4350) {
    return;
  }

  const int percent = batteryPercent(millivolts);
  char label[5];
  const int length = snprintf(label, sizeof(label), "%d%%", percent);
  constexpr int labelOffset = 38;
  const int x = (display.width() - labelOffset - 12 * length) / 2;
  display.drawRect(x, 29, 27, 13, TFT_BLACK);
  display.drawRect(x + 1, 30, 25, 11, TFT_BLACK);
  display.fillRect(x + 27, 33, 3, 5, TFT_BLACK);
  const int fill = (21 * percent + 50) / 100;
  if (fill) {
    display.fillRect(x + 3, 32, fill, 7, TFT_BLACK);
  }
  drawText(x + labelOffset, 28, label, 2, 48);
}

void drawDepartures(size_t stopIndex, int top, int rowLimit, time_t now,
                    const std::vector<Departure> &departures, bool ok) {
  const auto &stop = STOPS[stopIndex];
  display.fillRect(24, top, 752, 34, TFT_BLACK);
  drawText(36, top + 5, stop.label, 3, 520, false, true);
#ifndef HIDE_WALKING_TIME
  char walk[32];
  snprintf(walk, sizeof(walk), "%u min zu Fuß", stop.walkMinutes);
  drawText(764, top + 9, walk, 2, 195, true, true);
#endif
  if (!ok) {
    drawText(36, top + 41, "Daten gerade nicht verfügbar", 3, 728);
    return;
  }

  int count = 0;
  for (const auto &departure : departures) {
    const time_t seconds = departure.at - now;
    if (seconds < static_cast<time_t>(stop.minimumWalkMinutes) * 60) {
      continue;
    }
    const int y = top + 41 + 32 * count;
    if (count) {
      display.drawFastHLine(34, y - 5, 732, TFT_BLACK);
    }
    drawText(36, y, departure.line.c_str(), 3, 90);
    const auto &pattern = headsignPatterns[stopIndex];
    const auto destination = pattern ? std::regex_replace(departure.destination, *pattern, "")
                                     : departure.destination;
    drawText(126, y, destination.c_str(), 3, 374);
    drawText(615, y + 4, departure.live ? "Live" : "Plan", 2, 48, true);

    char label[24];
    if (SHOW_COUNTDOWNS) {
      const auto minutes = static_cast<long>((seconds + 59) / 60);
      if (seconds) {
        snprintf(label, sizeof(label), "in %ld min", minutes);
      } else {
        strcpy(label, "jetzt");
      }
      if (seconds < static_cast<time_t>(stop.walkMinutes) * 60) {
        display.fillTriangle(534, y + 1, 521, y + 23, 547, y + 23, TFT_BLACK);
        display.fillRect(533, y + 8, 3, 8, TFT_WHITE);
        display.fillRect(533, y + 18, 3, 3, TFT_WHITE);
      }
    } else {
      struct tm local;
      localtime_r(&departure.at, &local);
      strftime(label, sizeof(label), "%H:%M", &local);
    }
    display.drawString(label, 764, y - 1, 4);
    if (++count == rowLimit) {
      break;
    }
  }
  if (!count) {
    drawText(36, top + 41, "Keine kommenden Abfahrten", 3, 728);
  }
}

}

void initDisplay() {
  for (size_t i = 0; i < STOP_COUNT; ++i) {
    if (STOPS[i].headsignRegex && *STOPS[i].headsignRegex) {
      try {
        headsignPatterns[i].emplace(STOPS[i].headsignRegex);
      } catch (const std::regex_error &error) {
        Serial.printf("%s: invalid headsign regex: %s\n", STOPS[i].label, error.what());
      }
    }
  }
  pinMode(BATTERY_ADC_ENABLE_PIN, OUTPUT);
  digitalWrite(BATTERY_ADC_ENABLE_PIN, LOW);
  if (!display.begin()) {
    Serial.println(display.lastResult().message);
    for (;;) {
      delay(1000);
    }
  }
  constexpr uint8_t CP437_ATTRIBUTE = 1;
  display.setAttribute(CP437_ATTRIBUTE, 1);
  display.setTextColor(TFT_BLACK, TFT_WHITE);
  display.setTextDatum(TR_DATUM);
}

void refreshBoard(bool connected) {
  StopDepartures departures[STOP_COUNT];
  const time_t now = time(nullptr);
  const bool clockReady = now >= CLOCK_SET;
  constexpr int height = (480 - 68) / STOP_COUNT;
  constexpr int rows = std::min({8, (height - 41) / 32, int(12 / STOP_COUNT)});
  if (clockReady) {
    loadDepartures(connected, rows, departures);
  }

  display.fillScreen(TFT_WHITE);
  drawText(24, 20, "Abfahrten", 4, 350);
  drawBatteryLevel();
  if (!clockReady) {
    drawText(24, 105, "Uhrzeit fehlt", 3, 752);
  } else {
    const time_t displayTime = time(nullptr);
    struct tm local;
    localtime_r(&displayTime, &local);
    char stamp[32];
    strftime(stamp, sizeof(stamp), "%d.%m.%Y %H:%M", &local);
    drawText(776, 28, stamp, 2, 350, true);

    for (size_t i = 0; i < STOP_COUNT; ++i) {
      drawDepartures(i, 68 + i * height, rows, displayTime, departures[i].rows, departures[i].available);
    }
  }
  static bool seedFrame = true;
  // The glass can retain an image across power loss even though GFX2's cache is empty.
  const auto result = seedFrame
      ? display.refresh()
      : display.refreshPartial(0, 0, display.width(), display.height());
  seedFrame = !result;
  if (!result) {
    Serial.println(result.message);
  }
}
