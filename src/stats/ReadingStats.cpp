#include "ReadingStats.h"

#include <algorithm>

namespace readingStats {
namespace {
constexpr uint16_t FINISHED_BP = 9900;

// FNV-1a: paths are long, and only need telling apart.
uint64_t hashOf(const char* text) {
  uint64_t hash = 14695981039346656037ULL;
  for (; *text; ++text) hash = (hash ^ static_cast<unsigned char>(*text)) * 1099511628211ULL;
  return hash;
}

void count(Totals& totals, const Session& session) {
  totals.sessions++;
  totals.seconds += session.seconds;
  if (session.pages >= 0) {
    totals.pages += static_cast<uint32_t>(session.pages);
    totals.pagedSeconds += session.seconds;
  }
  if (session.progressBp > session.startBp) {
    totals.gainedBp += session.progressBp - session.startBp;
    totals.gainSeconds += session.seconds;
  }
}
}  // namespace

int32_t localDay(const int64_t unixTime, const int tzMinutes) {
  return static_cast<int32_t>((unixTime + static_cast<int64_t>(tzMinutes) * 60) / 86400);
}

void Aggregator::add(const Session& session) {
  count(summary.all, session);

  const uint64_t key = hashOf(session.book);
  auto found = std::find_if(books.begin(), books.end(), [key](const Book& book) { return book.key == key; });
  if (found == books.end()) found = books.insert(books.end(), Book{key, {}, 0, 0, 0});
  count(found->totals, session);
  found->furthestBp = std::max(found->furthestBp, session.progressBp);
  latest = static_cast<size_t>(found - books.begin());
  summary.bookTitle = session.title;
  summary.bookProgressBp = session.progressBp;

  const int32_t day = localDay(session.start, session.tzMinutes);
  if (found->firstDay == 0 || day < found->firstDay) found->firstDay = day;
  found->lastDay = std::max(found->lastDay, day);
  const auto at = std::lower_bound(days.begin(), days.end(), day);
  if (at == days.end() || *at != day) days.insert(at, day);

  // A session dated after today was stamped by a clock that ran ahead: it counts in the totals only.
  if (today > 0 && day <= today) {
    const uint32_t pages = session.pages > 0 ? static_cast<uint32_t>(session.pages) : 0;
    if (day == today) {
      summary.todaySeconds += session.seconds;
      summary.todayPages += pages;
    }
    if (today - day < 7) {
      summary.weekSeconds += session.seconds;
      summary.weekPages += pages;
    }
    if (today - day < 30) summary.monthSeconds += session.seconds;
  }
}

Summary Aggregator::finish(const char* book) const {
  Summary result = summary;
  size_t shown = latest;
  if (book) {
    const uint64_t key = hashOf(book);
    shown = static_cast<size_t>(
        std::find_if(books.begin(), books.end(), [key](const Book& entry) { return entry.key == key; }) -
        books.begin());
  }
  if (shown < books.size()) {
    result.book = books[shown].totals;
    result.bookFirstDay = books[shown].firstDay;
    result.bookLastDay = books[shown].lastDay;
  }
  result.finishedBooks = static_cast<uint32_t>(
      std::count_if(books.begin(), books.end(), [](const Book& book) { return book.furthestBp >= FINISHED_BP; }));

  uint32_t run = 0;
  for (size_t i = 0; i < days.size(); ++i) {
    run = i > 0 && days[i] == days[i - 1] + 1 ? run + 1 : 1;
    result.bestStreakDays = std::max(result.bestStreakDays, run);
    if (today > 0 && (days[i] == today || days[i] == today - 1)) result.streakDays = run;
  }
  return result;
}

}  // namespace readingStats
