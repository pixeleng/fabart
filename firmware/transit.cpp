#include "transit.h"
#include "board_display.h"

#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <esp_heap_caps.h>
#include <optional>
#include <utility>
#include "timetable_cache.h"

namespace {
constexpr char USER_AGENT[] = "fabart/0.1 (+https://github.com/pixeleng/fabart)";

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
      const auto firstPageSize = departures.size();
      for (auto &row : extra) {
        departures.push_back(std::move(row));
      }
      std::inplace_merge(departures.begin(), departures.begin() + firstPageSize,
                         departures.end(),
                         [](const Departure &a, const Departure &b) { return a.at < b.at; });
    }
  }
  return true;
}

}

bool hasTimetable() {
  return std::any_of(std::begin(cachedTimetables), std::end(cachedTimetables),
      [](const JsonDocument &plan) { return plan["stopTimes"].is<JsonArrayConst>(); });
}

time_t latestTimetable() {
  time_t newest = 0;
  for (const auto &timetable : cachedTimetables) {
    const auto captured = timetable["capturedAt"].as<int64_t>();
    if (captured >= CLOCK_SET) {
      newest = std::max(newest, static_cast<time_t>(captured));
    }
  }
  return newest;
}

void initTimetables() {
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

void loadDepartures(bool connected, int rows, StopDepartures (&departures)[STOP_COUNT]) {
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
        timetable["capturedAt"] = static_cast<int64_t>(time(nullptr));
        if (timetableStorageReady && !saveTimetable(i, stop, timetable)) {
          Serial.printf("%s: failed to save timetable\n", stop.label);
        }
        cachedTimetables[i] = std::move(timetable);
      }
    }
    const auto now = time(nullptr);
    const auto earliest = now + static_cast<time_t>(stop.minimumWalkMinutes) * 60;
    departures[i].available = (connected && fetchLiveDepartures(stop, rows, earliest, departures[i].rows)) ||
                   (readDepartures(cachedTimetables[i], departures[i].rows, earliest, rows, true) &&
                    !departures[i].rows.empty());
  }
}
