#include "TodoActivity.h"

#include <I18n.h>
#include <Memory.h>

#include "PrioritiesStore.h"
#include "activities/ActivityManager.h"
#include "components/UITheme.h"
#if defined(FREEINK_CAP_BLE_TASKS) && FREEINK_CAP_BLE_TASKS
#include "PhoneSyncActivity.h"
#endif
#if defined(FREEINK_CAP_WEB_TASKS) && FREEINK_CAP_WEB_TASKS
#include "WebTaskSyncActivity.h"
#endif

namespace fui = freeink::ui;

void TodoActivity::onEnter() {
  UiListActivity::onEnter();
  PRIORITIES_STORE.load();
  rebuildRows();
}

void TodoActivity::rebuildRows() {
  rows.clear();
  const auto& items = PRIORITIES_STORE.items();
  rows.reserve(SYNC_ROWS + items.size() + 1);
  const auto add = [this](const char* label) -> fui::ListItem& {
    fui::ListItem item;
    item.label = label;
    item.actionValue = static_cast<int16_t>(rows.size());
    rows.push_back(item);
    return rows.back();
  };
  if constexpr (WEB_SYNC_ROWS > 0) add(tr(STR_WEB_SYNC));
  if constexpr (PHONE_SYNC_ROWS > 0) add(tr(STR_PHONE_SYNC));
  for (const auto& task : items) {
    auto& row = add(task.title.c_str());
    if (!task.note.empty()) row.subtitle = task.note.c_str();
    BaseTheme::setCheckboxRow(row, task.done);
  }
  if (items.empty()) add(tr(STR_NO_PRIORITIES)).enabled = false;
}

void TodoActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
#if defined(FREEINK_CAP_WEB_TASKS) && FREEINK_CAP_WEB_TASKS
  if (index < WEB_SYNC_ROWS) {
    app.clearTapFlash();
    activityManager.goToWebTaskSync();
    return;
  }
#endif
#if defined(FREEINK_CAP_BLE_TASKS) && FREEINK_CAP_BLE_TASKS
  if (index >= WEB_SYNC_ROWS && index < SYNC_ROWS) {
    app.clearTapFlash();
    startActivityForResult(makeUniqueNoThrow<PhoneSyncActivity>(renderer, mappedInput),
                           [this](const ActivityResult& result) {
                             if (result.isCancelled) return;
                             // The phone edited the list: show its rows, not the ones from before.
                             RenderLock lock(*this);
                             rebuildRows();
                             nav.selected = 0;
                             nav.followOnBuild = true;
                           });
    return;
  }
#endif
  const int task = index - SYNC_ROWS;
  if (task < 0 || task >= static_cast<int>(PRIORITIES_STORE.items().size())) return;
  {
    RenderLock lock(*this);
    PRIORITIES_STORE.setDone(static_cast<size_t>(task), !PRIORITIES_STORE.items()[task].done);
    rebuildRows();
  }
  requestUpdate();
}

void TodoActivity::onBackButton() { activityManager.goHome(HomeMenuItem::TODO); }

void TodoActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  fui::ListProps props;
  props.items = rows.data();
  props.count = static_cast<uint16_t>(rows.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  syncListViewport(screen, props);
  screen.list(props);
}
