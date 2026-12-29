#include <gtest/gtest.h>

#include "stats/ReadingStats.h"

using namespace readingStats;

namespace {
constexpr int64_t DAY = 86400;
constexpr int32_t TODAY = 20000;

Session session(const char* book, const int32_t day, const uint32_t seconds, const int pages = -1,
                const uint16_t progressBp = 0) {
  Session s;
  s.book = book;
  s.title = book;
  s.start = static_cast<int64_t>(day) * DAY + DAY / 2;
  s.seconds = seconds;
  s.pages = pages;
  s.progressBp = progressBp;
  return s;
}
}  // namespace

TEST(ReadingStats, EmptyHistory) {
  const Summary s = Aggregator(TODAY).finish();
  EXPECT_EQ(s.all.sessions, 0u);
  EXPECT_EQ(s.all.averageSeconds(), 0u);
  EXPECT_EQ(s.all.tenthsPerMinute(), -1);
  EXPECT_EQ(s.streakDays, 0u);
  EXPECT_TRUE(s.bookTitle.empty());
}

TEST(ReadingStats, CurrentBookIsTheLatestSession) {
  Aggregator a(TODAY);
  a.add(session("one", TODAY - 2, 600, 10, 5000));
  a.add(session("two", TODAY - 1, 300, 4, 1000));
  a.add(session("one", TODAY, 120, 2, 6000));
  const Summary s = a.finish();
  EXPECT_EQ(s.all.sessions, 3u);
  EXPECT_EQ(s.all.seconds, 1020u);
  EXPECT_EQ(s.all.pages, 16u);
  EXPECT_EQ(s.bookTitle, "one");
  EXPECT_EQ(s.bookProgressBp, 6000);
  EXPECT_EQ(s.book.sessions, 2u);
  EXPECT_EQ(s.book.seconds, 720u);
  EXPECT_EQ(s.book.averageSeconds(), 360u);
  EXPECT_EQ(s.book.tenthsPerMinute(), 10);  // 12 pages in 12 minutes
}

TEST(ReadingStats, SessionsWithoutPageCountsDoNotSlowThePace) {
  Aggregator a(TODAY);
  a.add(session("one", TODAY, 3000));  // recorded before pages were counted
  a.add(session("one", TODAY, 60, 2));
  const Summary s = a.finish();
  EXPECT_EQ(s.all.pages, 2u);
  EXPECT_EQ(s.all.tenthsPerMinute(), 20);
}

TEST(ReadingStats, DayWindows) {
  Aggregator a(TODAY);
  a.add(session("one", TODAY - 30, 1));
  a.add(session("one", TODAY - 29, 2));
  a.add(session("one", TODAY - 7, 4));
  a.add(session("one", TODAY - 6, 8));
  a.add(session("one", TODAY, 16));
  a.add(session("one", TODAY + 1, 32));  // a clock that ran ahead
  const Summary s = a.finish();
  EXPECT_EQ(s.todaySeconds, 16u);
  EXPECT_EQ(s.weekSeconds, 24u);
  EXPECT_EQ(s.monthSeconds, 30u);
  EXPECT_EQ(s.all.seconds, 63u);
}

TEST(ReadingStats, StreakHoldsUntilAWholeDayIsMissed) {
  Aggregator a(TODAY);
  for (const int back : {9, 8, 7, 6, 2, 1}) a.add(session("one", TODAY - back, 60));
  Summary s = a.finish();
  EXPECT_EQ(s.streakDays, 2u);  // yesterday and the day before; today is still open
  EXPECT_EQ(s.bestStreakDays, 4u);
  a.add(session("one", TODAY, 60));
  EXPECT_EQ(a.finish().streakDays, 3u);

  Aggregator stale(TODAY);
  stale.add(session("one", TODAY - 2, 60));
  EXPECT_EQ(stale.finish().streakDays, 0u);
}

TEST(ReadingStats, NoClock) {
  Aggregator a(0);
  a.add(session("one", TODAY, 60));
  const Summary s = a.finish();
  EXPECT_EQ(s.todaySeconds, 0u);
  EXPECT_EQ(s.streakDays, 0u);
  EXPECT_EQ(s.bestStreakDays, 1u);
  EXPECT_EQ(s.all.seconds, 60u);
}

TEST(ReadingStats, LocalDayFollowsTheOffset) {
  EXPECT_EQ(localDay(TODAY * DAY + 3600, -180), TODAY - 1);
  EXPECT_EQ(localDay(TODAY * DAY + 3600, 0), TODAY);
}

TEST(ReadingStats, FinishedBooksCountOnce) {
  Aggregator a(TODAY);
  a.add(session("one", TODAY, 60, 1, 9950));
  a.add(session("one", TODAY, 60, 1, 100));  // read again from the start
  a.add(session("two", TODAY, 60, 1, 9800));
  EXPECT_EQ(a.finish().finishedBooks, 1u);
}

TEST(ReadingStats, DescribesTheAskedBookAndEstimatesTheTimeLeft) {
  readingStats::Aggregator aggregator(100);
  readingStats::Session first;
  first.book = "/a.epub";
  first.start = 90 * 86400LL;
  first.seconds = 900;
  first.startBp = 1000;
  first.progressBp = 2000;
  first.pages = 20;
  aggregator.add(first);
  readingStats::Session other = first;
  other.book = "/b.epub";
  other.start = 100 * 86400LL;
  other.pages = 7;
  aggregator.add(other);

  const auto summary = aggregator.finish("/a.epub");
  EXPECT_EQ(summary.book.sessions, 1U);
  EXPECT_EQ(summary.bookFirstDay, 90);
  EXPECT_EQ(summary.bookLastDay, 90);
  EXPECT_EQ(summary.book.secondsLeft(2000), 7200);
  EXPECT_EQ(summary.book.secondsLeft(10000), 0);
  EXPECT_EQ(summary.todayPages, 7U);
  EXPECT_EQ(summary.weekPages, 7U);
  EXPECT_EQ(aggregator.finish("/unread.epub").book.sessions, 0U);
  EXPECT_EQ(aggregator.finish("/unread.epub").book.secondsLeft(0), -1);
}
