#include "HalClock.h"

#include <Logging.h>
#include <WiFi.h>
#include <esp_sntp.h>

#include <cstdio>
#include <sys/time.h>
#include <time.h>

HalClock halClock;  // Singleton instance

#ifndef RTC_DATA_ATTR
#define RTC_DATA_ATTR
#endif

// Set when NTP could not write the RTC chip, so the chip holds an older time than the system clock;
// cleared by the next successful write. Kept, like the system clock itself, through deep sleep.
RTC_DATA_ATTR static bool rtcBehindSystem = false;

namespace {
// Keep a cold boot's seconds-since-start out of calendar and reading statistics.
constexpr time_t MIN_CLOCK_EPOCH = 1735689600;  // 2025-01-01 UTC

bool readSystemTime(struct tm& utc) {
  const time_t now = time(nullptr);
  return now >= MIN_CLOCK_EPOCH && gmtime_r(&now, &utc) && utc.tm_year <= 199;
}

bool validRtcDate(const Rtc::DateTime& dt) {
  if (dt.year < 2025 || dt.year > 2099 || dt.month < 1 || dt.month > 12 || dt.hour > 23 ||
      dt.minute > 59 || dt.second > 59) return false;
  constexpr uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const uint8_t limit = days[dt.month - 1] + (dt.month == 2 && dt.year % 4 == 0 ? 1 : 0);
  return dt.day >= 1 && dt.day <= limit;
}
}  // namespace

void HalClock::begin() {
  _available = _sdkRtc.begin();
  LOG_INF("CLK", _available ? "SDK RTC found" : "RTC not found");
  // With a clock chip, it is the time: the system clock kept through deep sleep runs on the ESP32's
  // RC oscillator, which on the Picco ran ~39 min fast across sleeps while its PCF8563 kept within seconds.
  // Without one (the X4), the retained system clock is all there is; and after a failed RTC write the
  // retained clock is the newer one, so it stays until NTP writes the chip again.
  if (!(rtcBehindSystem && hasValidTime())) syncFromRtc();
  _lastRtcSyncMs = millis();
}

bool HalClock::syncFromRtc() {
  Rtc::DateTime dt;
  if (!_available || !_sdkRtc.now(dt) || !validRtcDate(dt)) return false;
  struct tm utc = {};
  utc.tm_year = dt.year - 1900;
  utc.tm_mon = dt.month - 1;
  utc.tm_mday = dt.day;
  utc.tm_hour = dt.hour;
  utc.tm_min = dt.minute;
  utc.tm_sec = dt.second;
  setenv("TZ", "UTC0", 1);
  tzset();
  const time_t chip = mktime(&utc);
  const time_t system = time(nullptr);
  // The chip counts whole seconds: leave a system clock within 2 s of it alone rather than step it.
  if (system >= MIN_CLOCK_EPOCH && (system > chip ? system - chip : chip - system) <= 2) return true;
  const struct timeval systemTime = {chip, 0};
  settimeofday(&systemTime, nullptr);
  LOG_INF("CLK", "System time set from RTC (was %ld s off)", static_cast<long>(system - chip));
  return true;
}

void HalClock::tick() {
  if (!_available || rtcBehindSystem || millis() - _lastRtcSyncMs < RTC_RESYNC_MS) return;
  _lastRtcSyncMs = millis();
  syncFromRtc();  // light sleep also runs the system clock on the drifting RC oscillator
}

bool HalClock::hasValidTime() const {
  struct tm utc = {};
  return readSystemTime(utc);
}

bool HalClock::getTime(uint8_t& hour, uint8_t& minute) const {
  uint16_t year;
  uint8_t month, day;
  return getDateTime(year, month, day, hour, minute);
}

bool HalClock::getDateTime(uint16_t& year, uint8_t& month, uint8_t& day, uint8_t& hour, uint8_t& minute) const {
  struct tm utc = {};
  if (!readSystemTime(utc)) return false;
  year = static_cast<uint16_t>(utc.tm_year + 1900);
  month = static_cast<uint8_t>(utc.tm_mon + 1);
  day = static_cast<uint8_t>(utc.tm_mday);
  hour = static_cast<uint8_t>(utc.tm_hour);
  minute = static_cast<uint8_t>(utc.tm_min);
  return true;
}

bool HalClock::formatTime(char* buf, size_t bufSize, uint8_t utcOffsetQuarterHoursBiased, bool use12Hour) const {
  if (bufSize < (use12Hour ? 9u : 6u)) return false;
  uint8_t h, m;
  if (!getTime(h, m)) return false;

  // Apply UTC offset: convert biased value to signed quarter-hours.
  // Clamp against corrupted persisted values so display time can't drift outside [-12:00, +14:00].
  if (utcOffsetQuarterHoursBiased > 104) utcOffsetQuarterHoursBiased = 104;
  int offsetQuarterHours = static_cast<int>(utcOffsetQuarterHoursBiased) - 48;
  int totalMinutes = static_cast<int>(h) * 60 + static_cast<int>(m) + offsetQuarterHours * 15;

  // Wrap around 24 hours
  totalMinutes = ((totalMinutes % 1440) + 1440) % 1440;

  const int hour24 = totalMinutes / 60;
  const int min = totalMinutes % 60;
  if (use12Hour) {
    const bool pm = hour24 >= 12;
    int hour12 = hour24 % 12;
    if (hour12 == 0) hour12 = 12;
    snprintf(buf, bufSize, "%d:%02d %s", hour12, min, pm ? "PM" : "AM");
  } else {
    snprintf(buf, bufSize, "%02d:%02d", hour24, min);
  }
  return true;
}

bool HalClock::syncFromNTP() {
  if (WiFi.status() != WL_CONNECTED) {
    LOG_ERR("CLK", "WiFi not connected, cannot sync NTP");
    return false;
  }

  // SNTP gets the servers as IP addresses, resolved here first. Given host names, SNTP keeps a DNS
  // query in flight; the first HTTPS lookup after a join (NetworkManager::hostByName) clears the DNS
  // cache from the calling task without the lwIP core lock, which fires that query's callback there,
  // and SNTP's retry allocates a UDP pcb unlocked: "udp_new_ip_type ... Required to lock TCPIP core"
  // (plugin request right after a join, 11/10/2026). With IP literals SNTP never queries DNS.
  // sntp_setservername keeps the pointers, so the text lives in static storage.
  static char servers[2][46];  // room for an IPv6 address
  const char* const names[2] = {"pool.ntp.org", "time.nist.gov"};
  int resolved = 0;
  for (const char* name : names) {
    IPAddress ip;
    if (WiFi.hostByName(name, ip) == 1 && ip != IPAddress(static_cast<uint32_t>(0))) {
      snprintf(servers[resolved], sizeof(servers[resolved]), "%s", ip.toString().c_str());
      ++resolved;
    } else {
      LOG_ERR("CLK", "Could not resolve %s", name);
    }
  }
  if (resolved == 0) {
    LOG_ERR("CLK", "No NTP server resolved");
    return false;
  }

  LOG_INF("CLK", "Starting NTP sync...");
  configTzTime("UTC0", servers[0], resolved > 1 ? servers[1] : nullptr);

  // Wait for SNTP sync to complete (up to 5 seconds)
  constexpr int maxAttempts = 50;
  for (int i = 0; i < maxAttempts; i++) {
    if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
      struct tm timeinfo = {};
      // Use the same epoch floor as the HTTPS callers. SNTP success must
      // establish usable system time even on boards without an external RTC.
      if (!readSystemTime(timeinfo)) {
        LOG_ERR("CLK", "NTP completed with invalid system time");
        return false;
      }
      LOG_INF("CLK", "System time synced from NTP");
      if (!_available) return true;

      Rtc::DateTime dt;
      dt.year = static_cast<uint16_t>(timeinfo.tm_year + 1900);
      dt.month = static_cast<uint8_t>(timeinfo.tm_mon + 1);
      dt.day = static_cast<uint8_t>(timeinfo.tm_mday);
      dt.hour = static_cast<uint8_t>(timeinfo.tm_hour);
      dt.minute = static_cast<uint8_t>(timeinfo.tm_min);
      dt.second = static_cast<uint8_t>(timeinfo.tm_sec);
      dt.weekday = static_cast<uint8_t>(timeinfo.tm_wday);
      rtcBehindSystem = !_sdkRtc.set(dt);
      _lastRtcSyncMs = millis();
      if (!rtcBehindSystem) {
        LOG_INF("CLK", "RTC set to %04u-%02u-%02u %02u:%02u:%02u UTC", dt.year, dt.month, dt.day, dt.hour, dt.minute,
                dt.second);
      } else {
        LOG_ERR("CLK", "RTC write failed; system time remains synced");
      }
      return true;
    }
    delay(100);
  }

  LOG_ERR("CLK", "NTP sync timed out");
  return false;
}
