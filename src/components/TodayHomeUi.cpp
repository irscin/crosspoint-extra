#include "TodayHomeUi.h"

#include <Arduino.h>
#include <BoardConfig.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Utf8.h>

#include <algorithm>
#include <cstdio>
#include <ctime>

#include "UITheme.h"
#include "fontIds.h"
#include "icons/blocks.h"
#include "icons/book.h"
#include "icons/folder.h"
#include "icons/library.h"
#include "icons/settings2.h"
#include "icons/stats.h"
#include "icons/todo.h"
#include "icons/transfer.h"
#include "stats/StatsFormat.h"
#include "sync/ReadingSessionLog.h"
#include "util/BookProgress.h"

namespace {
constexpr int MARGIN = 16;
constexpr int PAD = 12;
constexpr int CARD_GAP = 8;
constexpr int DATE_HEIGHT = 44;
constexpr int DOCK_HEIGHT = 52;
constexpr int ICON = 32;
constexpr int CURRENT_HEIGHT = 274;
constexpr int LIBRARY_HEIGHT = 216;
constexpr int READING_HEIGHT = 146;
constexpr int HERO_W = 130;
constexpr int HERO_H = 195;
constexpr int SMALL_W = 92;
constexpr int SMALL_H = 138;
// A little taller than the slot, so the clip hides the art's rightward nudge.
constexpr int THUMB_BLEED = 8;
constexpr int64_t CLOCK_SET = 946684800;  // 2000-01-01
constexpr auto BOLD = EpdFontFamily::BOLD;

constexpr StrId WEEKDAYS[] = {StrId::STR_WEEKDAY_SUN, StrId::STR_WEEKDAY_MON, StrId::STR_WEEKDAY_TUE,
                              StrId::STR_WEEKDAY_WED, StrId::STR_WEEKDAY_THU, StrId::STR_WEEKDAY_FRI,
                              StrId::STR_WEEKDAY_SAT};
constexpr StrId MONTHS[] = {StrId::STR_MONTH_01, StrId::STR_MONTH_02, StrId::STR_MONTH_03, StrId::STR_MONTH_04,
                            StrId::STR_MONTH_05, StrId::STR_MONTH_06, StrId::STR_MONTH_07, StrId::STR_MONTH_08,
                            StrId::STR_MONTH_09, StrId::STR_MONTH_10, StrId::STR_MONTH_11, StrId::STR_MONTH_12};

// The first three characters of a name, which may be more than three bytes.
std::string shortName(const char* name) {
  const auto* at = reinterpret_cast<const unsigned char*>(name);
  for (int i = 0; i < 3 && *at; ++i) utf8NextCodepoint(&at);
  return std::string(name, reinterpret_cast<const char*>(at) - name);
}

// The last history read, kept between visits to Home: parsing it again only pays off once it grew.
struct StatsCache {
  bool valid = false;
  size_t logSize = 0;
  int32_t day = 0;
  std::string book;
  readingStats::Summary summary;
};
StatsCache statsCache;
}  // namespace

bool TodayHomeUi::fits(const GfxRenderer& renderer) {
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true);
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int needed = metrics.topPadding + metrics.batteryBarHeight + DATE_HEIGHT + CURRENT_HEIGHT + LIBRARY_HEIGHT +
                     READING_HEIGHT + 2 * CARD_GAP + DOCK_HEIGHT;
  return safe.width >= 440 && safe.y + safe.height >= needed;
}

int TodayHomeUi::thumbHeightFor(const size_t index) { return (index == 0 ? HERO_H : SMALL_H) + THUMB_BLEED; }

void TodayHomeUi::begin(const std::vector<RecentBook>& recent, const SlotTab slot) {
  books = &recent;
  slotTab = slot;
  if (!recent.empty()) coverCache.begin();
  progress.fill(-1);
  for (size_t i = 0; i < recent.size() && i < progress.size(); ++i) progress[i] = loadBookProgress(recent[i].path);
  refreshCoverPaths();
  loadStats();
}

void TodayHomeUi::refreshCoverPaths() {
  coverCache.invalidate();
  for (size_t i = 0; i < books->size() && i < coverPaths.size(); ++i) {
    coverPaths[i] = UITheme::getCoverThumbPath((*books)[i].coverBmpPath, thumbHeightFor(i));
  }
}

void TodayHomeUi::loadStats() {
  today = readingSessionLog::today();
  const std::string book = books->empty() ? std::string() : books->front().path;
  const size_t logSize = readingSessionLog::size();
  if (!statsCache.valid || statsCache.logSize != logSize || statsCache.day != today || statsCache.book != book) {
    const unsigned long started = millis();
    readingStats::Aggregator aggregator(today);
    statsCache.valid = readingSessionLog::forEach([&aggregator](const readingStats::Session& s) { aggregator.add(s); });
    statsCache.summary = aggregator.finish(book.c_str());
    statsCache.logSize = logSize;
    statsCache.day = today;
    statsCache.book = book;
    LOG_DBG("HOME", "Read %u bytes of history in %lu ms", static_cast<unsigned>(logSize), millis() - started);
  }
  summary = statsCache.summary;
}

bool TodayHomeUi::clockChanged() {
  if (millis() - clockCheckedMs < 1000) return false;
  clockCheckedMs = millis();
  const int64_t now = readingSessionLog::clockNow();
  return now >= CLOCK_SET && now / 60 != shownMinute;
}

void TodayHomeUi::draw(const int selected) {
  coverCache.prepare();
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true);
  const auto& metrics = UITheme::getInstance().getMetrics();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.batteryBarHeight}, nullptr);

  const int margin = std::max(MARGIN, static_cast<int>(BoardConfig::ACTIVE.cornerRadius));
  const int x = safe.x + margin;
  const int width = safe.width - 2 * margin;
  int y = metrics.topPadding + metrics.batteryBarHeight;
  drawDate(y);
  y += DATE_HEIGHT;

  dock = Area{x, safe.y + safe.height - DOCK_HEIGHT, width, DOCK_HEIGHT};
  // Whatever height is left over goes between the cards.
  const int spare = dock.y - y - CURRENT_HEIGHT - LIBRARY_HEIGHT - READING_HEIGHT - 2 * CARD_GAP;
  const int gap = CARD_GAP + std::clamp(spare / 3, 0, 10);

  covers.fill(Area{});
  current = Area{x, y, width, CURRENT_HEIGHT};
  drawCurrent(current, selected == 0 && !books->empty());
  y += CURRENT_HEIGHT + gap;
  drawLibrary(Area{x, y, width, LIBRARY_HEIGHT}, selected);
  y += LIBRARY_HEIGHT + gap;
  reading = Area{x, y, width, READING_HEIGHT};
  drawReading(reading);
  drawDock(selected);
}

void TodayHomeUi::drawDate(const int y) {
  const int64_t now = readingSessionLog::clockNow();
  if (now < CLOCK_SET) return;
  shownMinute = now / 60;
  const time_t at = static_cast<time_t>(now);
  struct tm local = {};
  localtime_r(&at, &local);

  const int margin = std::max(MARGIN, static_cast<int>(BoardConfig::ACTIVE.cornerRadius)) + 2;
  const int width = renderer.getScreenWidth() - 2 * margin;
  char clock[12];
  if (SETTINGS.clockFormat == 1) {
    const int hour = local.tm_hour % 12 == 0 ? 12 : local.tm_hour % 12;
    snprintf(clock, sizeof(clock), "%d:%02d %s", hour, local.tm_min, local.tm_hour < 12 ? "AM" : "PM");
  } else {
    snprintf(clock, sizeof(clock), "%02d:%02d", local.tm_hour, local.tm_min);
  }
  const int clockWidth = renderer.getTextWidth(NOTOSANS_14_FONT_ID, clock, BOLD);
  const char* weekday = I18N.get(WEEKDAYS[local.tm_wday]);
  const char* month = I18N.get(MONTHS[local.tm_mon]);
  char date[64];
  const auto tooWide = [&] {
    return renderer.getTextWidth(NOTOSANS_14_FONT_ID, date, BOLD) > width - clockWidth - PAD;
  };
  // Long names give way: first the month, then the weekday too.
  snprintf(date, sizeof(date), "%s, %d %s", weekday, local.tm_mday, month);
  if (tooWide()) snprintf(date, sizeof(date), "%s, %d %s", weekday, local.tm_mday, shortName(month).c_str());
  if (tooWide()) {
    snprintf(date, sizeof(date), "%s, %d %s", shortName(weekday).c_str(), local.tm_mday, shortName(month).c_str());
  }
  renderer.drawText(NOTOSANS_14_FONT_ID, margin, y, date, true, BOLD);
  renderer.drawText(NOTOSANS_14_FONT_ID, margin + width - clockWidth, y, clock, true, BOLD);
}

void TodayHomeUi::drawStat(const int centerX, const int y, const int width, const int valueFont, const char* value,
                           const char* label) const {
  renderer.drawText(valueFont, centerX - renderer.getTextWidth(valueFont, value, BOLD) / 2, y, value, true, BOLD);
  const auto text = renderer.truncatedText(SMALL_FONT_ID, label, width);
  renderer.drawText(SMALL_FONT_ID, centerX - renderer.getTextWidth(SMALL_FONT_ID, text.c_str()) / 2,
                    y + renderer.getLineHeight(valueFont) - 2, text.c_str());
}

void TodayHomeUi::drawCover(const Area& slot, const size_t index, const bool selected) {
  covers[index] = slot;
  coverCache.paint(freeink::ui::Rect{static_cast<int16_t>(slot.x), static_cast<int16_t>(slot.y),
                                     static_cast<int16_t>(slot.w), static_cast<int16_t>(slot.h)},
                   index, coverPaths[index]);
  // Button boards only: touch boards tap what they want.
  if (selected && !BoardConfig::hasTouch()) {
    renderer.drawRoundedRect(slot.x - 5, slot.y - 5, slot.w + 10, slot.h + 10, 3, 6, true);
  }
}

void TodayHomeUi::drawCurrent(const Area& card, const bool selected) {
  renderer.drawRoundedRect(card.x, card.y, card.w, card.h, 2, 12, true);
  if (books->empty()) {
    renderer.drawCenteredText(UI_12_FONT_ID, card.y + card.h / 2 - 30, tr(STR_NO_OPEN_BOOK), true, BOLD);
    renderer.drawCenteredText(UI_10_FONT_ID, card.y + card.h / 2 + 4, tr(STR_START_READING));
    return;
  }
  const RecentBook& book = books->front();
  const int upper = card.h - 66;  // the height above the dividing line
  drawCover(Area{card.x + PAD, card.y + (upper - HERO_H) / 2 + 3, HERO_W, HERO_H}, 0, selected);

  const int textX = card.x + PAD + HERO_W + 14;
  const int textW = card.x + card.w - PAD - textX;
  int y = card.y + 8;
  for (const auto& line : renderer.wrappedText(UI_12_FONT_ID, book.title.c_str(), textW, 2, BOLD)) {
    renderer.drawText(UI_12_FONT_ID, textX, y, line.c_str(), true, BOLD);
    y += renderer.getLineHeight(UI_12_FONT_ID) - 3;
  }
  renderer.drawText(UI_10_FONT_ID, textX, y, renderer.truncatedText(UI_10_FONT_ID, book.author.c_str(), textW).c_str());
  y += renderer.getLineHeight(UI_10_FONT_ID) + 2;

  char percent[8] = "-";
  if (progress[0] >= 0) snprintf(percent, sizeof(percent), "%d%%", progress[0]);
  const int percentW = renderer.getTextWidth(SMALL_FONT_ID, percent);
  const int barW = textW - percentW - 8;
  renderer.fillRectDither(textX, y + 7, barW, 6, Color::LightGray);
  if (progress[0] > 0) renderer.fillRect(textX, y + 7, barW * std::min(progress[0], 100) / 100, 6);
  renderer.drawText(SMALL_FONT_ID, textX + textW - percentW, y, percent);

  const readingStats::Totals& totals = summary.book;
  char values[4][16] = {"-", "-", "-", "-"};
  if (totals.sessions > 0) {
    readingStats::formatDuration(values[0], sizeof(values[0]), totals.seconds);
    const int32_t left =
        progress[0] >= 0 ? totals.secondsLeft(static_cast<uint16_t>(std::min(progress[0], 100) * 100)) : -1;
    if (left >= 0) readingStats::formatDuration(values[1], sizeof(values[1]), static_cast<uint32_t>(left));
    if (totals.pagedSeconds > 0) snprintf(values[2], sizeof(values[2]), "%u", static_cast<unsigned>(totals.pages));
    readingStats::formatPace(values[3], sizeof(values[3]), totals.tenthsPerMinute());
  }
  const char* const labels[] = {tr(STR_HOME_TIME_READ), tr(STR_HOME_TIME_LEFT), tr(STR_HOME_PAGES_READ),
                                tr(STR_HOME_PACE)};
  const int rowY = card.y + upper - 92;
  for (int i = 0; i < 4; ++i) {
    drawStat(textX + textW / 4 + (i % 2) * textW / 2, rowY + (i / 2) * 45, textW / 2 - 4, UI_10_FONT_ID, values[i],
             labels[i]);
  }

  renderer.drawLine(card.x + PAD, card.y + upper + 4, card.x + card.w - PAD, card.y + upper + 4);

  char bottom[4][16] = {"-", "-", "-", "-"};
  const auto formatDay = [this](char* out, const size_t size, const int32_t day) {
    if (day <= 0) return;
    if (day == today) {
      snprintf(out, size, "%s", tr(STR_HOME_TODAY_DATE));
    } else if (day == today - 1) {
      snprintf(out, size, "%s", tr(STR_HOME_YESTERDAY));
    } else {
      const time_t at = static_cast<time_t>(day) * 86400;
      struct tm date = {};
      gmtime_r(&at, &date);
      snprintf(out, size, "%d %s", date.tm_mday, shortName(I18N.get(MONTHS[date.tm_mon])).c_str());
    }
  };
  if (totals.sessions > 0) {
    snprintf(bottom[0], sizeof(bottom[0]), "%u", static_cast<unsigned>(totals.sessions));
    readingStats::formatDuration(bottom[1], sizeof(bottom[1]), totals.averageSeconds());
    formatDay(bottom[2], sizeof(bottom[2]), summary.bookFirstDay);
    formatDay(bottom[3], sizeof(bottom[3]), summary.bookLastDay);
  }
  const char* const bottomLabels[] = {tr(STR_HOME_SESSIONS), tr(STR_HOME_AVERAGE), tr(STR_HOME_STARTED),
                                      tr(STR_HOME_LAST_READ)};
  const int columnW = (card.w - 2 * PAD) / 4;
  for (int i = 0; i < 4; ++i) {
    drawStat(card.x + PAD + i * columnW + columnW / 2, card.y + upper + 10, columnW - 4, UI_10_FONT_ID, bottom[i],
             bottomLabels[i]);
  }
}

void TodayHomeUi::drawLibrary(const Area& card, const int selected) {
  renderer.drawRoundedRect(card.x, card.y, card.w, card.h, 2, 12, true);
  libraryHeading = Area{card.x, card.y, card.w, 42};
  renderer.drawIcon(LibraryIcon, card.x + PAD, card.y + 7, ICON);
  renderer.drawText(UI_12_FONT_ID, card.x + PAD + ICON + 8, card.y + 8, tr(STR_LIBRARY), true, BOLD);
  const char* note = tr(STR_HOME_RECENT);
  renderer.drawText(SMALL_FONT_ID, card.x + card.w - PAD - renderer.getTextWidth(SMALL_FONT_ID, note), card.y + 13,
                    note);

  const int columnW = (card.w - 2 * PAD) / (MAX_BOOKS - 1);
  for (size_t i = 1; i < books->size() && i < covers.size(); ++i) {
    const int left = card.x + PAD + static_cast<int>(i - 1) * columnW + (columnW - SMALL_W) / 2;
    const int top = card.y + 44;
    drawCover(Area{left, top, SMALL_W, SMALL_H}, i, selected == static_cast<int>(i));
    if (progress[i] < 0) {
      const char* unread = tr(STR_HOME_NOT_STARTED);
      renderer.drawText(SMALL_FONT_ID, left + (SMALL_W - renderer.getTextWidth(SMALL_FONT_ID, unread)) / 2,
                        top + SMALL_H + 8, unread);
      continue;
    }
    renderer.fillRectDither(left, top + SMALL_H + 7, SMALL_W, 5, Color::LightGray);
    renderer.fillRect(left, top + SMALL_H + 7, SMALL_W * std::min(progress[i], 100) / 100, 5);
    char percent[8];
    snprintf(percent, sizeof(percent), "%d%%", progress[i]);
    renderer.drawText(SMALL_FONT_ID, left + (SMALL_W - renderer.getTextWidth(SMALL_FONT_ID, percent)) / 2,
                      top + SMALL_H + 14, percent);
  }
}

void TodayHomeUi::drawReading(const Area& card) {
  renderer.drawRoundedRect(card.x, card.y, card.w, card.h, 2, 12, true);
  renderer.drawIcon(StatsIcon, card.x + PAD, card.y + 6, ICON);
  renderer.drawText(UI_12_FONT_ID, card.x + PAD + ICON + 8, card.y + 7, tr(STR_HOME_READING), true, BOLD);

  char values[8][16];
  const uint32_t spans[] = {summary.todaySeconds, summary.weekSeconds, summary.monthSeconds};
  for (int i = 0; i < 3; ++i) readingStats::formatDuration(values[i], sizeof(values[i]), spans[i]);
  const auto formatDays = [](char* out, const size_t size, const uint32_t days) {
    snprintf(out, size, "%u %s", static_cast<unsigned>(days), days == 1 ? tr(STR_HOME_DAY) : tr(STR_HOME_DAYS));
  };
  formatDays(values[3], sizeof(values[3]), summary.streakDays);
  snprintf(values[4], sizeof(values[4]), "%u", static_cast<unsigned>(summary.todayPages));
  snprintf(values[5], sizeof(values[5]), "%u", static_cast<unsigned>(summary.weekPages));
  snprintf(values[6], sizeof(values[6]), "%u", static_cast<unsigned>(summary.finishedBooks));
  formatDays(values[7], sizeof(values[7]), summary.bestStreakDays);
  // Sessions recorded before pages were counted say nothing about pages.
  if (summary.all.pagedSeconds == 0) {
    for (const int i : {4, 5}) snprintf(values[i], sizeof(values[i]), "-");
  }
  // Without a clock there is no telling which sessions were recent.
  if (today <= 0) {
    for (const int i : {0, 1, 2, 3, 4, 5}) snprintf(values[i], sizeof(values[i]), "-");
  }
  const char* const labels[] = {tr(STR_HOME_TODAY),    tr(STR_HOME_WEEK),        tr(STR_HOME_MONTH),
                                tr(STR_HOME_STREAK),   tr(STR_HOME_PAGES_TODAY), tr(STR_HOME_PAGES_WEEK),
                                tr(STR_HOME_FINISHED), tr(STR_HOME_BEST_STREAK)};
  const int columnW = (card.w - 8) / 4;
  for (int i = 0; i < 8; ++i) {
    drawStat(card.x + 4 + (i % 4) * columnW + columnW / 2, card.y + 40 + (i / 4) * 51, columnW - 2, UI_12_FONT_ID,
             values[i], labels[i]);
  }
}

void TodayHomeUi::drawDock(const int selected) {
  static constexpr const uint8_t* ICONS[] = {FolderIcon, LibraryIcon,  BlocksIcon,   TodoIcon,
                                             StatsIcon,  TransferIcon, Settings2Icon};
  const int count = menuCount();
  const int slotW = dock.w / count;
  for (int i = 0; i < count; ++i) {
    const int icon = slotTab == SlotTab::NONE && i >= 2 ? i + 1 : i;
    const uint8_t* bitmap = icon == 2 && slotTab == SlotTab::OPDS ? BookIcon : ICONS[icon];
    const int left = dock.x + i * slotW + (slotW - ICON) / 2;
    renderer.drawIcon(bitmap, left, dock.y + (dock.h - ICON) / 2, ICON);
    if (!BoardConfig::hasTouch() && selected == static_cast<int>(books->size()) + i) {
      renderer.fillRect(left, dock.y + dock.h - 7, ICON, 3);
    }
  }
}

int TodayHomeUi::itemAt(const int x, const int y) const {
  const int first = static_cast<int>(books->size());
  for (size_t i = 1; i < books->size() && i < covers.size(); ++i) {
    if (covers[i].contains(x, y)) return static_cast<int>(i);
  }
  if (!books->empty() && current.contains(x, y)) return 0;
  if (libraryHeading.contains(x, y)) return first + 1;
  if (reading.contains(x, y)) return first + (slotTab == SlotTab::NONE ? 3 : 4);
  if (dock.contains(x, y)) return first + std::min((x - dock.x) / (dock.w / menuCount()), menuCount() - 1);
  return -1;
}
