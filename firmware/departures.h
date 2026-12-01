#pragma once

#include <ArduinoJson.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <string>
#include <time.h>
#include <vector>

struct Stop {
  const char *id;
  const char *label;
  unsigned walkMinutes;
  const char *headsignRegex = nullptr;
  unsigned minimumWalkMinutes = 0;
};

struct Departure {
  time_t at;
  std::string line;
  std::string destination;
  bool live;
};

inline time_t departureTime(const char *text) {
  struct tm utc{};
  const char *end = strptime(text, "%Y-%m-%dT%H:%M:%S", &utc);
  // MOTIS sends departure timestamps in UTC.
  if (!end || strcmp(end, "Z") != 0) {
    return -1;
  }
  using namespace std::chrono;
  const auto date = year{utc.tm_year + 1900} / (utc.tm_mon + 1) / utc.tm_mday;
  if (!date.ok()) {
    return -1;
  }
  const auto at = sys_days{date} + hours{utc.tm_hour} + minutes{utc.tm_min} +
                  seconds{utc.tm_sec};
  return at.time_since_epoch().count();
}

template <typename Reader>
bool readDepartureResponse(Reader &input, JsonDocument &response) {
  JsonDocument filter;
  filter["nextPageCursor"] = true;
  auto row = filter["stopTimes"][0];
  row["place"]["departure"] = true;
  row["place"]["departureTimestampReason"] = true;
  row["cancelled"] = true;
  row["tripCancelled"] = true;
  row["pickupDropoffType"] = true;
  row["routeShortName"] = true;
  row["displayName"] = true;
  row["headsign"] = true;
  row["tripTo"]["name"] = true;
  row["realTime"] = true;

  auto error = deserializeJson(response, input, DeserializationOption::Filter(filter));
  return !error && response["stopTimes"].is<JsonArray>();
}

inline bool readDepartures(const JsonDocument &response, std::vector<Departure> &departures,
                           time_t now, size_t limit, bool scheduled = false) {
  const auto rows = response["stopTimes"].as<JsonArrayConst>();
  if (rows.isNull()) {
    return false;
  }

  departures.clear();
  for (auto item : rows) {
    if ((item["cancelled"] | false) || (item["tripCancelled"] | false) ||
        item["pickupDropoffType"] == "NOT_ALLOWED") {
      continue;
    }

    const time_t at = departureTime(item["place"]["departure"] | "");
    if (at < 0) {
      return false;
    }
    if (at < now) {
      continue;
    }
    const char *line = item["routeShortName"] | "";
    const char *destination = item["headsign"] | "";
    if (!*line) {
      line = item["displayName"] | "";
    }
    if (!*destination) {
      destination = item["tripTo"]["name"] | "";
    }
    if (!*line || !*destination) {
      return false;
    }

    const auto reason = item["place"]["departureTimestampReason"];
    const bool live = !scheduled && (item["realTime"] | false) &&
                      reason != "NO_RT_DATA" && reason != "INCONSISTENT_RT";
    departures.push_back({at, line, destination, live});
    if (departures.size() == limit) {
      break;
    }
  }
  std::stable_sort(departures.begin(), departures.end(),
                   [](const Departure &a, const Departure &b) { return a.at < b.at; });
  return true;
}
