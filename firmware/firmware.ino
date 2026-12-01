#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Seeed_GFX.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_wifi.h>
#include <optional>
#include <regex>
#include <utility>

#include "departures.h"
#include "settings.h"
#include "timetable_cache.h"

constexpr size_t STOP_COUNT = sizeof(STOPS) / sizeof(STOPS[0]);
static_assert(STOP_COUNT >= 1 && STOP_COUNT <= 4, "Configure 1 to 4 stops.");
static_assert(REFRESH_SECONDS >= 60 && REFRESH_SECONDS <= 86400);
constexpr time_t CLOCK_SET = 1704067200;  // SNTP must replace the boot-time epoch.
constexpr char USER_AGENT[] = "fabart/0.1 (+https://github.com/pixeleng/fabart)";
constexpr int BATTERY_ADC_ENABLE_PIN = 6;
Seeed_GFX display(Seeed_Product::Seeed_ePaper_7INCH5);
std::optional<std::regex> headsignPatterns[STOP_COUNT];

class PsramAllocator : public ArduinoJson::Allocator {
  void *allocate(size_t size) override { return heap_caps_malloc(size, MALLOC_CAP_SPIRAM); }
  void deallocate(void *ptr) override { heap_caps_free(ptr); }
  void *reallocate(void *ptr, size_t size) override {
    return heap_caps_realloc(ptr, size, MALLOC_CAP_SPIRAM);
  }
};

PsramAllocator timetableAllocator;
JsonDocument cachedTimetables[STOP_COUNT];
bool timetableStorageReady = false;

struct ResponseReader {
  NetworkClient &stream;
  size_t remaining;
  unsigned long timeout;
  unsigned long started = millis();
  uint8_t bytes[1024];
  size_t offset = 0;
  size_t buffered = 0;

  bool refill() {
    while (remaining && millis() - started < timeout) {
      const int available = stream.available();
      // An empty TLS buffer can mean the next record has yet to arrive.
      if (available > 0) {
        const int received = stream.read(bytes, std::min({remaining, sizeof(bytes), size_t(available)}));
        if (received > 0) {
          buffered = received;
          offset = 0;
          remaining -= buffered;
          return true;
        }
      } else if (!stream.connected()) {
        break;
      }
      delay(1);
    }
    return false;
  }

  size_t readBytes(char *buffer, size_t length) {
    size_t count = 0;
    while (count < length && (offset < buffered || refill())) {
      const auto size = std::min(length - count, buffered - offset);
      memcpy(buffer + count, bytes + offset, size);
      offset += size;
      count += size;
    }
    return count;
  }

  int read() {
    return offset < buffered || refill() ? bytes[offset++] : -1;
  }
};

void appendQueryValue(String &url, const char *value) {
  for (auto p = value; *p; ++p) {
    const unsigned char c = *p;
    if (isalnum(c) || strchr("-._~:", c)) {
      url += static_cast<char>(c);
    } else {
      char escaped[4];
      snprintf(escaped, sizeof(escaped), "%%%02X", c);
      url += escaped;
    }
  }
}

bool fetchDepartures(const Stop &stop, int count, bool scheduled, JsonDocument &response,
                     time_t earliest = 0, const char *cursor = nullptr) {
  String url = "https://api.transitous.org/api/v6/stoptimes?withAlerts=false&n=";
  url += count;
  if (scheduled) {
    url += "&realtimeMode=OFF";
  }
  if (earliest) {
    struct tm utc;
    gmtime_r(&earliest, &utc);
    char timestamp[24];
    strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%SZ", &utc);
    url += "&time=";
    url += timestamp;
  }
  url += "&stopId=";
  appendQueryValue(url, stop.id);
  if (cursor && *cursor) {
    url += "&pageCursor=";
    appendQueryValue(url, cursor);
  }

  NetworkClientSecure tls;
  tls.useBuiltinCACertBundle();
  tls.setHandshakeTimeout(5);
  HTTPClient http;
  http.setConnectTimeout(3000);
  http.setTimeout(5000);
  http.setUserAgent(USER_AGENT);
  http.useHTTP10();  // Let ArduinoJson read the response without chunk framing.
  if (!http.begin(tls, url)) {
    return false;
  }
  const int status = http.GET();
  if (status != HTTP_CODE_OK) {
    Serial.printf("%s: HTTP %d\n", stop.label, status);
    return false;
  }

  auto *stream = http.getStreamPtr();
  if (!stream) {
    return false;
  }
  stream->setTimeout(2500);
  ResponseReader input{*stream, scheduled ? MAX_TIMETABLE_BYTES : 64 * 1024U,
                       scheduled ? 30000UL : 8000UL};
  const bool ok = readDepartureResponse(input, response);
  if (!ok) {
    Serial.printf("%s: invalid departure response\n", stop.label);
  }
  return ok;
}

bool fetchLiveDepartures(const Stop &stop, int rows, time_t earliest,
                         std::vector<Departure> &departures) {
  JsonDocument firstPage;
  if (!fetchDepartures(stop, rows, false, firstPage, earliest) ||
      !readDepartures(firstPage, departures, earliest, rows)) {
    return false;
  }

  const char *cursor = firstPage["nextPageCursor"] | "";
  const auto missing = rows - departures.size();
  // shortcut: request at most one extra page, even if several pages have few usable rows.
  if (missing && *cursor) {
    JsonDocument nextPage;
    std::vector<Departure> extra;
    if (fetchDepartures(stop, rows, false, nextPage, earliest, cursor) &&
        readDepartures(nextPage, extra, earliest, missing)) {
      for (auto &row : extra) {
        departures.push_back(std::move(row));
      }
    }
  }
  return true;
}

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

void refreshBoard() {
  const bool connected = WiFi.status() == WL_CONNECTED;
  if (connected) {
    const unsigned long started = millis();
    while (time(nullptr) < CLOCK_SET && millis() - started < 6000) {
      delay(100);
    }
  }

  std::vector<Departure> departures[STOP_COUNT];
  bool available[STOP_COUNT]{};
  const time_t now = time(nullptr);
  const bool clockReady = now >= CLOCK_SET;
  constexpr int height = (480 - 68) / STOP_COUNT;
  constexpr int rows = std::min({8, (height - 41) / 32, int(12 / STOP_COUNT)});
  if (clockReady) {
    static std::optional<unsigned long> lastTimetableFetch;
    const bool fetchTimetables = connected && psramFound() &&
        (!lastTimetableFetch || millis() - *lastTimetableFetch >= 3600000UL);
    if (fetchTimetables) {
      lastTimetableFetch = millis();
    }
    for (size_t i = 0; i < STOP_COUNT; ++i) {
      const auto &stop = STOPS[i];
      if (fetchTimetables) {
        JsonDocument timetable(&timetableAllocator);
        if (fetchDepartures(stop, 1024, true, timetable)) {
          if (timetableStorageReady && !saveTimetable(i, stop, timetable)) {
            Serial.printf("%s: failed to save timetable\n", stop.label);
          }
          cachedTimetables[i] = std::move(timetable);
        }
      }
      const auto now = time(nullptr);
      const auto earliest = now + static_cast<time_t>(stop.minimumWalkMinutes) * 60;
      available[i] = (connected && fetchLiveDepartures(stop, rows, earliest, departures[i])) ||
                     (readDepartures(cachedTimetables[i], departures[i], earliest, rows, true) &&
                      !departures[i].empty());
    }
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
      drawDepartures(i, 68 + i * height, rows, displayTime, departures[i], available[i]);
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

void setup() {
  Serial.begin(115200);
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

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
#ifdef WIFI_COUNTRY
  const auto countryError = esp_wifi_set_country_code(WIFI_COUNTRY, false);
  if (countryError != ESP_OK) {
    Serial.printf("Wi-Fi country: %s\n", esp_err_to_name(countryError));
  }
#endif
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  configTzTime(TIME_ZONE, "pool.ntp.org");
  const unsigned long started = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - started < 8000) {
    delay(100);
  }
  if (psramFound()) {
    timetableStorageReady = mountTimetableStorage();
    if (!timetableStorageReady) {
      Serial.println("Timetable flash storage unavailable");
    } else {
      for (size_t i = 0; i < STOP_COUNT; ++i) {
        JsonDocument timetable(&timetableAllocator);
        if (loadSavedTimetable(i, STOPS[i], timetable)) {
          cachedTimetables[i] = std::move(timetable);
        }
      }
    }
  }
}

void loop() {
  const unsigned long started = millis();
  refreshBoard();
  while (millis() - started < REFRESH_SECONDS * 1000UL) {
    delay(100);
  }
}
