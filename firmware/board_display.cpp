#include "board_display.h"

#include <Seeed_GFX.h>
#include <optional>
#include <regex>
#include <utility>
#include "controls.h"
#include "transit.h"
#include "wifi_connection.h"

namespace {
constexpr int MAX_DEPARTURE_ROWS = 8;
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

void drawWifiStatus() {
  constexpr int x = 553;
  constexpr int y = 41;
  const auto drawArcRow = [x](int row, int inner, int outer) {
    if (inner == 0) {
      display.drawFastHLine(x - outer, row, 2 * outer + 1, TFT_BLACK);
    } else {
      const int width = outer - inner + 1;
      display.drawFastHLine(x - outer, row, width, TFT_BLACK);
      display.drawFastHLine(x + inner, row, width, TFT_BLACK);
    }
  };
  constexpr int innerArc[][2] = {{0, 3}, {0, 5}, {3, 6}, {5, 7}};
  constexpr int outerArc[][2] = {{0, 4}, {0, 7}, {4, 9}, {7, 11}, {9, 12}, {10, 12}};
  display.fillCircle(x, y, 2, TFT_BLACK);
  for (int i = 0; i < 4; ++i) {
    drawArcRow(y - 8 + i, innerArc[i][0], innerArc[i][1]);
  }
  if (wifiState != WifiState::Connecting) {
    for (int i = 0; i < 6; ++i) {
      drawArcRow(y - 15 + i, outerArc[i][0], outerArc[i][1]);
    }
  }
  if (wifiState == WifiState::Offline || wifiState == WifiState::Scanning) {
    for (int offset = -2; offset <= 2; ++offset) {
      display.drawLine(x - 11, y - 17 + offset, x + 10, y + 4 + offset,
                       abs(offset) == 2 ? TFT_WHITE : TFT_BLACK);
    }
  }
  if (wifiState == WifiState::Connecting) {
    drawText(776, 47, WIFI_SSID, 1, 288, true);
  }
}

void drawDepartures(size_t stopIndex, int top, int rowLimit, time_t now,
                    const std::vector<Departure> &departures, bool ok) {
  const auto &stop = STOPS[stopIndex];
  display.fillRect(24, top, 752, 34, TFT_BLACK);
  drawText(36, top + 5, stop.label, 3, 475, false, true);
  if (boardSettings.walkingTime) {
    char walk[32];
    snprintf(walk, sizeof(walk), "%u min zu Fuß", stop.walkMinutes);
    drawText(764, top + 9, walk, 2, 195, true, true);
  }
  if (!ok) {
    drawText(36, top + 41, "Daten gerade nicht verfügbar", 3, 728);
    return;
  }

  const auto earliest = now + static_cast<time_t>(stop.minimumWalkMinutes) * 60;
  const auto first = std::lower_bound(departures.begin(), departures.end(), earliest,
      [](const Departure &departure, time_t at) { return departure.at < at; });
  const int count = std::min(rowLimit, int(departures.end() - first));
  if (!count) {
    drawText(36, top + 41, "Keine kommenden Abfahrten", 3, 728);
    return;
  }
  const bool sameSource = std::all_of(first, first + count,
      [first](const Departure &departure) { return departure.live == first->live; });
  if (sameSource) {
    drawText(580, top + 9, first->live ? "Live" : "Plan", 2, 48, true, true);
  }

  constexpr int timeFont = 4;
  constexpr int badgeExtraWidth = 42;
  constexpr int columnGap = 8;
  constexpr int destinationX = 126;
  constexpr int sourceWidth = 48;
  const bool countdowns = boardSettings.countdowns;
  const int timeRight = countdowns ? 757 : 764;
  const auto walkingSeconds = static_cast<time_t>(stop.walkMinutes) * 60;
  struct TimeLabel {
    char text[24];
    int left;
    bool tight;
  };
  TimeLabel labels[MAX_DEPARTURE_ROWS];
  int timeColumnLeft = timeRight;
  if (countdowns) {
    timeColumnLeft -= display.textWidth("9 min", timeFont) + badgeExtraWidth;
  }
  for (int i = 0; i < count; ++i) {
    auto &label = labels[i];
    const time_t seconds = first[i].at - now;
    label.tight = countdowns && seconds < walkingSeconds;
    if (countdowns) {
      if (seconds) {
        const auto minutes = static_cast<long>((seconds + 59) / 60);
        snprintf(label.text, sizeof(label.text), "%ld min", minutes);
      } else {
        strcpy(label.text, "jetzt");
      }
    } else {
      struct tm local;
      localtime_r(&first[i].at, &local);
      strftime(label.text, sizeof(label.text), "%H:%M", &local);
    }

    label.left = timeRight - display.textWidth(label.text, timeFont);
    if (label.tight) {
      label.left -= badgeExtraWidth;
    }
    timeColumnLeft = std::min(timeColumnLeft, label.left);
  }

  const int sourceRight = timeColumnLeft - columnGap;
  const int destinationRight = sameSource ? sourceRight : sourceRight - sourceWidth - columnGap;
  for (int i = 0; i < count; ++i) {
    const auto &departure = first[i];
    const auto &label = labels[i];
    const int y = top + 41 + 32 * i;
    if (i) {
      display.drawFastHLine(34, y - 5, 732, TFT_BLACK);
    }
    drawText(36, y, departure.line.c_str(), 3, 90);
    const auto &pattern = headsignPatterns[stopIndex];
    const auto destination = pattern ? std::regex_replace(departure.destination, *pattern, "")
                                     : departure.destination;
    drawText(destinationX, y, destination.c_str(), 3, destinationRight - destinationX);
    if (!sameSource) {
      drawText(sourceRight, y + 4, departure.live ? "Live" : "Plan", 2, sourceWidth, true);
    }
    if (label.tight) {
      const int iconX = label.left + 20;
      display.fillRect(label.left, y - 2, timeRight + 8 - label.left, 28, TFT_BLACK);
      display.fillTriangle(iconX, y + 1, iconX - 13, y + 23, iconX + 13, y + 23, TFT_WHITE);
      display.fillRect(iconX - 1, y + 8, 3, 8, TFT_BLACK);
      display.fillRect(iconX - 1, y + 18, 3, 3, TFT_BLACK);
      display.setTextColor(TFT_WHITE, TFT_BLACK);
    }
    display.drawString(label.text, timeRight, y - 1, timeFont);
    if (label.tight) {
      display.setTextColor(TFT_BLACK, TFT_WHITE);
    }
  }
}

constexpr int SETTINGS_VALUES_Y = 152;
constexpr int SETTINGS_VALUES_WIDTH = 752;
constexpr int SETTINGS_VALUES_HEIGHT = 244;

void drawSettingsValues() {
  display.fillRect(24, SETTINGS_VALUES_Y, SETTINGS_VALUES_WIDTH, SETTINGS_VALUES_HEIGHT, TFT_WHITE);
  const auto &date = clockEditor.date;
  char stamp[24];
  snprintf(stamp, sizeof(stamp), "%02d.%02d.%04d %02d:%02d",
           date.tm_mday, date.tm_mon + 1, date.tm_year + 1900, date.tm_hour, date.tm_min);
  constexpr int offsets[] = {0, 3, 6, 11, 14};
  constexpr int sizes[] = {2, 2, 4, 2, 2};
  drawText(24, 154, stamp, 4, 752);
  const auto field = clockEditor.field;
  if (field <= ClockEditor::Minute) {
    display.fillRect(24 + 24 * offsets[field], 187, 24 * sizes[field] - 4, 3, TFT_BLACK);
  }

  char refresh[24];
  char fullRefresh[24] = "Aus";
  const auto formatInterval = [](char *label, size_t size, uint32_t seconds) {
    if (seconds % 3600 == 0) {
      snprintf(label, size, "%lu h", static_cast<unsigned long>(seconds / 3600));
    } else {
      snprintf(label, size, "%lu min", static_cast<unsigned long>(seconds / 60));
    }
  };
  formatInterval(refresh, sizeof(refresh), draftSettings.refreshSeconds);
  if (draftSettings.fullRefreshSeconds) {
    formatInterval(fullRefresh, sizeof(fullRefresh), draftSettings.fullRefreshSeconds);
  }
  const char *labels[] = {"WLAN-Ländercode", "Zeitzone", "Anzeige aktualisieren",
                          "Vollaktualisierung", "Abfahrtsanzeige", "Gehzeit"};
  const char *values[] = {draftSettings.country ? COUNTRY_CODES[draftSettings.country] : "Automatisch",
                         findTimeZone(draftSettings.timeZone)->label, refresh, fullRefresh,
                         draftSettings.countdowns ? "Minuten" : "Uhrzeit",
                         draftSettings.walkingTime ? "Anzeigen" : "Ausblenden"};
  for (size_t i = 0; i < std::size(labels); ++i) {
    const int y = 206 + 26 * i;
    drawText(24, y, labels[i], 2, 375);
    const bool selected = field == ClockEditor::Country + i;
    if (selected) {
      display.fillRect(384, y - 2, 392, 20, TFT_BLACK);
    }
    drawText(392, y, values[i], 2, 384, false, selected);
  }
  if (clockEditor.error) {
    drawText(24, 382, clockEditor.error, 2, 752);
  }
}

void presentFrame(bool settingsValuesOnly) {
  static bool seedFrame = true;
  static int presentedPage = 0;
  static unsigned long lastFullRefresh = 0;
  const int page = clockEditor.active() ? 1 : 0;
  const unsigned long fullRefreshMs = boardSettings.fullRefreshSeconds * 1000UL;
  // The glass can retain an image across power loss even though GFX2's cache is empty.
  const bool fullRefresh = seedFrame || page != presentedPage ||
      (fullRefreshMs && !page && millis() - lastFullRefresh >= fullRefreshMs);
  const auto result = fullRefresh ? display.refresh() :
      settingsValuesOnly ? display.refreshPartial(24, SETTINGS_VALUES_Y, SETTINGS_VALUES_WIDTH,
                                                  SETTINGS_VALUES_HEIGHT) :
      display.refreshPartial(0, 0, display.width(), display.height());
  seedFrame = !result;
  if (!result) {
    Serial.println(result.message);
  } else if (fullRefresh) {
    lastFullRefresh = millis();
    presentedPage = page;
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

void refreshBoard(bool connected, bool settingsValuesOnly) {
  if (settingsValuesOnly) {
    drawSettingsValues();
    presentFrame(true);
    return;
  }
  StopDepartures departures[STOP_COUNT];
  const time_t now = time(nullptr);
  const bool clockReady = now >= CLOCK_SET;
  constexpr int height = (480 - 68) / STOP_COUNT;
  constexpr int rows = std::min({MAX_DEPARTURE_ROWS, (height - 41) / 32, int(12 / STOP_COUNT)});
  if (clockReady && !clockEditor.active()) {
    loadDepartures(connected, rows, departures);
  }

  display.fillScreen(TFT_WHITE);
  drawText(24, 20, "Abfahrten", 4, 350);
  drawBatteryLevel();
  drawWifiStatus();
  if (clockEditor.active()) {
    drawText(24, 105, "Einstellungen", 3, 752);
    drawSettingsValues();
    drawText(24, 410, "KEY1 -   KEY2 +   KEY3 Weiter", 2, 752);
    drawText(24, 436, "KEY3 halten: Speichern", 2, 752);
  } else if (!clockReady) {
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
  presentFrame(false);
}
