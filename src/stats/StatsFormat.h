#pragma once

#include <cstdint>
#include <cstdio>

// How reading statistics are written on screen.
namespace readingStats {

inline void formatDuration(char* out, const size_t size, const uint32_t seconds) {
  const unsigned minutes = seconds / 60;
  if (seconds > 0 && minutes == 0) {
    snprintf(out, size, "<1 min");
  } else if (minutes < 60) {
    snprintf(out, size, "%u min", minutes);
  } else {
    snprintf(out, size, "%uh %um", minutes / 60, minutes % 60);
  }
}

inline void formatPace(char* out, const size_t size, const int tenths) {
  if (tenths < 0) {
    snprintf(out, size, "-");
  } else {
    snprintf(out, size, "%d.%d", tenths / 10, tenths % 10);
  }
}

}  // namespace readingStats
