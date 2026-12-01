#pragma once

#include <LittleFS.h>
#include <esp_partition.h>

#include "departures.h"

constexpr size_t MAX_TIMETABLE_BYTES = 4 * 1024 * 1024;
constexpr char TIMETABLE_PARTITION[] = "ffat";

inline bool mountTimetableStorage() {
  if (LittleFS.begin(false, "/littlefs", 4, TIMETABLE_PARTITION)) {
    return true;
  }

  // The board's default data partition may already contain a filesystem.
  const auto *partition = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, TIMETABLE_PARTITION);
  if (!partition) {
    return false;
  }

  uint8_t bytes[1024];
  for (size_t offset = 0; offset < partition->size; offset += sizeof(bytes)) {
    const auto length = std::min(sizeof(bytes), size_t(partition->size - offset));
    if (esp_partition_read(partition, offset, bytes, length) != ESP_OK ||
        !std::all_of(bytes, bytes + length, [](uint8_t byte) { return byte == 0xff; })) {
      return false;
    }
    if (offset % (64 * sizeof(bytes)) == 0) {
      delay(1);
    }
  }
  return LittleFS.begin(true, "/littlefs", 4, TIMETABLE_PARTITION);
}

inline bool loadSavedTimetable(size_t index, const Stop &stop, JsonDocument &timetable) {
  const String path = "/plan-" + String(index) + ".json";
  auto file = LittleFS.open(path, FILE_READ);
  return file && file.size() <= MAX_TIMETABLE_BYTES &&
         !deserializeJson(timetable, file) &&
         timetable["cacheStopId"] == stop.id &&
         timetable["stopTimes"].is<JsonArray>();
}

inline bool saveTimetable(size_t index, const Stop &stop, JsonDocument &timetable) {
  timetable["cacheStopId"] = stop.id;
  const auto size = measureJson(timetable);
  if (timetable.overflowed() || size > MAX_TIMETABLE_BYTES) {
    return false;
  }

  const String path = "/plan-" + String(index) + ".json";
  const String pending = path + ".tmp";
  auto file = LittleFS.open(pending, FILE_WRITE);
  if (!file) {
    return false;
  }
  const auto written = serializeJson(timetable, file);
  file.flush();
  const bool complete = written == size && !file.getWriteError();
  file.close();
  if (complete) {
    auto saved = LittleFS.open(pending, FILE_READ);
    const bool sizeMatches = saved && saved.size() == size;
    saved.close();
    if (sizeMatches && LittleFS.rename(pending, path)) {
      return true;
    }
  }
  LittleFS.remove(pending);
  return false;
}
