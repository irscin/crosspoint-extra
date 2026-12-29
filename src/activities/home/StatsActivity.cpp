#include "StatsActivity.h"

#include <I18n.h>

#include <cstdio>

#include "activities/ActivityManager.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "stats/StatsFormat.h"
#include "sync/ReadingSessionLog.h"

using readingStats::formatDuration;
using readingStats::formatPace;

namespace {
constexpr int MARGIN = 14;
constexpr int GAP = 12;

void formatCount(char* out, const size_t size, const uint32_t value) {
  snprintf(out, size, "%u", static_cast<unsigned>(value));
}
}  // namespace

void StatsActivity::onEnter() {
  Activity::onEnter();
  const int32_t today = readingSessionLog::today();
  clockSet = today > 0;
  readingStats::Aggregator aggregator(today);
  readable = readingSessionLog::forEach([&aggregator](const readingStats::Session& s) { aggregator.add(s); });
  summary = aggregator.finish();
  requestUpdate();
}

void StatsActivity::loop() {
  int x = 0;
  int y = 0;
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) ||
      mappedInput.wasReleased(MappedInputManager::Button::Confirm) || mappedInput.wasScreenTapped(x, y)) {
    activityManager.goHome(HomeMenuItem::STATS);
  }
}

void StatsActivity::drawCard(const int x, const int y, const int width, const int height, const char* title,
                             const Cell* top, const int topCount, const Cell* bottom, const int bottomCount) const {
  renderer.drawRect(x, y, width, height);
  const int titleHeight = renderer.getLineHeight(UI_12_FONT_ID) + 10;
  const auto heading = renderer.truncatedText(UI_12_FONT_ID, title, width - 2 * GAP, EpdFontFamily::BOLD);
  renderer.drawText(UI_12_FONT_ID,
                    x + (width - renderer.getTextWidth(UI_12_FONT_ID, heading.c_str(), EpdFontFamily::BOLD)) / 2, y + 5,
                    heading.c_str(), true, EpdFontFamily::BOLD);
  renderer.drawLine(x, y + titleHeight, x + width - 1, y + titleHeight);

  const int valueHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int cellHeight = valueHeight + renderer.getLineHeight(UI_10_FONT_ID);
  const int rowHeight = (height - titleHeight) / 2;
  const auto drawRow = [&](const Cell* cells, const int count, const int rowY) {
    for (int i = 0; i < count; ++i) {
      const int cellWidth = width / count;
      const int cellX = x + i * cellWidth;
      const int textY = rowY + (rowHeight - cellHeight) / 2;
      renderer.drawText(
          UI_12_FONT_ID,
          cellX + (cellWidth - renderer.getTextWidth(UI_12_FONT_ID, cells[i].value, EpdFontFamily::BOLD)) / 2, textY,
          cells[i].value, true, EpdFontFamily::BOLD);
      const auto label = renderer.truncatedText(UI_10_FONT_ID, cells[i].label, cellWidth - 4);
      renderer.drawText(UI_10_FONT_ID, cellX + (cellWidth - renderer.getTextWidth(UI_10_FONT_ID, label.c_str())) / 2,
                        textY + valueHeight, label.c_str());
    }
  };
  drawRow(top, topCount, y + titleHeight);
  drawRow(bottom, bottomCount, y + titleHeight + rowHeight);
}

void StatsActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, screenWidth, metrics.headerHeight}, tr(STR_STATS_TITLE));

  if (!readable || summary.all.sessions == 0) {
    renderer.drawCenteredText(UI_12_FONT_ID, screenHeight / 3,
                              readable ? tr(STR_STATS_EMPTY) : tr(STR_STATS_UNREADABLE), true, EpdFontFamily::BOLD);
  } else {
    Cell book[5];
    Cell all[5];
    const auto fill = [](Cell* cells, const readingStats::Totals& totals) {
      formatCount(cells[0].value, sizeof(cells[0].value), totals.sessions);
      cells[0].label = tr(STR_STATS_SESSIONS);
      formatDuration(cells[1].value, sizeof(cells[1].value), totals.seconds);
      cells[1].label = tr(STR_STATS_TIME);
      formatCount(cells[2].value, sizeof(cells[2].value), totals.pages);
      // Sessions recorded before pages were counted say nothing about pages.
      if (totals.pagedSeconds == 0) snprintf(cells[2].value, sizeof(cells[2].value), "-");
      cells[2].label = tr(STR_STATS_PAGES);
      formatDuration(cells[3].value, sizeof(cells[3].value), totals.averageSeconds());
      cells[3].label = tr(STR_STATS_AVERAGE);
      formatPace(cells[4].value, sizeof(cells[4].value), totals.tenthsPerMinute());
      cells[4].label = tr(STR_STATS_PACE);
    };
    fill(book, summary.book);
    fill(all, summary.all);
    // The latest book also shows how far in it is; all books, how many were finished.
    Cell bookRow[3] = {book[3], book[4], {}};
    snprintf(bookRow[2].value, sizeof(bookRow[2].value), "%u%%", summary.bookProgressBp / 100U);
    bookRow[2].label = tr(STR_STATS_PROGRESS);
    Cell allRow[3] = {all[3], all[4], {}};
    formatCount(allRow[2].value, sizeof(allRow[2].value), summary.finishedBooks);
    allRow[2].label = tr(STR_STATS_FINISHED);

    Cell days[3];
    const uint32_t spans[] = {summary.todaySeconds, summary.weekSeconds, summary.monthSeconds};
    const char* const spanLabels[] = {tr(STR_STATS_TODAY), tr(STR_STATS_WEEK), tr(STR_STATS_MONTH)};
    for (int i = 0; i < 3; ++i) {
      formatDuration(days[i].value, sizeof(days[i].value), spans[i]);
      if (!clockSet) snprintf(days[i].value, sizeof(days[i].value), "-");
      days[i].label = spanLabels[i];
    }
    Cell streaks[2];
    formatCount(streaks[0].value, sizeof(streaks[0].value), summary.streakDays);
    if (!clockSet) snprintf(streaks[0].value, sizeof(streaks[0].value), "-");
    streaks[0].label = tr(STR_STATS_STREAK);
    formatCount(streaks[1].value, sizeof(streaks[1].value), summary.bestStreakDays);
    streaks[1].label = tr(STR_STATS_BEST_STREAK);

    const int top = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
    const int bottom = screenHeight - metrics.buttonHintsHeight;
    const bool wide = screenWidth > screenHeight;
    const int rows = wide ? 2 : 3;
    int cardHeight = (bottom - top - (rows - 1) * GAP) / rows;
    if (cardHeight > 200) cardHeight = 200;
    const int fullWidth = screenWidth - 2 * MARGIN;
    const int bookWidth = wide ? (fullWidth - GAP) / 2 : fullWidth;

    const char* bookTitle = summary.bookTitle.empty() ? tr(STR_STATS_LAST_BOOK) : summary.bookTitle.c_str();
    drawCard(MARGIN, top, bookWidth, cardHeight, bookTitle, book, 3, bookRow, 3);
    const int allX = wide ? MARGIN + bookWidth + GAP : MARGIN;
    const int allY = wide ? top : top + cardHeight + GAP;
    drawCard(allX, allY, bookWidth, cardHeight, tr(STR_STATS_ALL_BOOKS), all, 3, allRow, 3);
    drawCard(MARGIN, allY + cardHeight + GAP, fullWidth, cardHeight, tr(STR_STATS_RECENT), days, 3, streaks, 2);
  }

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
