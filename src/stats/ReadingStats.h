#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Totals over the reading session history (ReadingSessionLog), one session at a time and with no
// I/O, so the Stats screen never holds the history itself in memory.
namespace readingStats {

struct Session {
  const char* book = "";  // identifies the book: its path, or its document id without one
  const char* title = "";
  int64_t start = 0;  // Unix time
  uint32_t seconds = 0;
  int tzMinutes = 0;
  uint16_t startBp = 0;     // whole-book progress when the session began, 0..10000
  uint16_t progressBp = 0;  // and when it ended
  int pages = -1;           // -1 in sessions recorded before pages were counted
};

struct Totals {
  uint32_t sessions = 0;
  uint32_t seconds = 0;
  uint32_t pages = 0;
  uint32_t pagedSeconds = 0;  // time of the sessions that counted pages
  uint32_t gainedBp = 0;      // progress made, and the time it took
  uint32_t gainSeconds = 0;

  uint32_t averageSeconds() const { return sessions ? seconds / sessions : 0; }
  // Tenths of a page per minute, or -1 with no page counts to go by.
  int tenthsPerMinute() const {
    return pagedSeconds ? static_cast<int>((static_cast<uint64_t>(pages) * 600 + pagedSeconds / 2) / pagedSeconds) : -1;
  }
  // Reading time still ahead at this progress, or -1 until 10 minutes have covered 1% of the book.
  int32_t secondsLeft(const uint16_t progressBp) const {
    if (gainSeconds < 600 || gainedBp < 100) return -1;
    const uint32_t ahead = progressBp < 10000 ? 10000U - progressBp : 0;
    return static_cast<int32_t>(static_cast<uint64_t>(ahead) * gainSeconds / gainedBp);
  }
};

struct Summary {
  Totals all;
  Totals book;  // the book of the latest session
  std::string bookTitle;
  uint16_t bookProgressBp = 0;
  int32_t bookFirstDay = 0;  // localDay() of the book's first and last session; 0 without one
  int32_t bookLastDay = 0;
  uint32_t todayPages = 0;
  uint32_t weekPages = 0;
  uint32_t todaySeconds = 0;
  uint32_t weekSeconds = 0;   // the last 7 days, today included
  uint32_t monthSeconds = 0;  // the last 30 days, today included
  uint32_t streakDays = 0;    // days in a row up to today, or up to yesterday while today is unread
  uint32_t bestStreakDays = 0;
  uint32_t finishedBooks = 0;
};

// The calendar day, counted from 1970-01-01, that a moment falls on at this UTC offset.
int32_t localDay(int64_t unixTime, int tzMinutes);

class Aggregator {
 public:
  // today: localDay() of now, or 0 while no clock is set.
  explicit Aggregator(const int32_t today) : today(today) {}
  // Sessions in the order they were recorded.
  void add(const Session& session);
  // book, when given, is the Session::book the per-book fields describe instead of the latest one's;
  // bookTitle and bookProgressBp stay those of the latest session.
  Summary finish(const char* book = nullptr) const;

 private:
  struct Book {
    uint64_t key;
    Totals totals;
    uint16_t furthestBp;
    int32_t firstDay;
    int32_t lastDay;
  };

  int32_t today;
  std::vector<Book> books;
  std::vector<int32_t> days;  // sorted, without repeats
  size_t latest = 0;
  Summary summary;
};

}  // namespace readingStats
