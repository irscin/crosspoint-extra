#pragma once

#include <vector>

#include "activities/UiListActivity.h"

// Home > To-do list: the tasks in PRIORITIES_STORE, each with a done switch, under the rows that
// open the two ways of syncing it (Web sync with Google Tasks, Phone sync over Bluetooth) on the
// builds that carry them.
class TodoActivity final : public UiListActivity {
 public:
  TodoActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("Todo", renderer, mappedInput) {}
  void onEnter() override;

 private:
#if defined(FREEINK_CAP_WEB_TASKS) && FREEINK_CAP_WEB_TASKS
  static constexpr int WEB_SYNC_ROWS = 1;
#else
  static constexpr int WEB_SYNC_ROWS = 0;
#endif
#if defined(FREEINK_CAP_BLE_TASKS) && FREEINK_CAP_BLE_TASKS
  static constexpr int PHONE_SYNC_ROWS = 1;
#else
  static constexpr int PHONE_SYNC_ROWS = 0;
#endif
  static constexpr int SYNC_ROWS = WEB_SYNC_ROWS + PHONE_SYNC_ROWS;

  int listCount() const override { return static_cast<int>(rows.size()); }
  const char* headerTitle() const override { return tr(STR_PRIORITIES); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;

  // Reads the store into the rows. The rows point into the store's strings.
  void rebuildRows();

  std::vector<freeink::ui::ListItem> rows;
};
