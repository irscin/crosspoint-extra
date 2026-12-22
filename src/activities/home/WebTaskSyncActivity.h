#pragma once

#include <string>

#include "activities/Activity.h"

// Web sync screen, opened from the "Web sync" row of the Home To-do tab (X4 builds with
// FREEINK_CAP_WEB_TASKS). Joins the saved Wi-Fi, sends the device's check-offs to the Google Tasks
// bridge and replaces the To-do list with the list it returns (see util/WebTaskSync.h).
// Like the other Wi-Fi screens it restarts the app silently on the way out, which frees the
// network heap; Home then reloads the list from the SD card.
class WebTaskSyncActivity final : public Activity {
 public:
  WebTaskSyncActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("WebTaskSync", renderer, mappedInput) {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return state == State::Syncing; }

 private:
  enum class State { Connecting, Syncing, Done, Failed };
  // The result screen keeps Wi-Fi up; leave on our own after this long untouched.
  static constexpr unsigned long RESULT_TIMEOUT_MS = 60UL * 1000UL;

  State state = State::Connecting;
  bool radioClaimed = false;
  const char* failure = nullptr;  // i18n text for State::Failed
  std::string detail;             // the script's own error message, if any
  int taskCount = 0;
  int applied = 0;
  int skipped = 0;
  unsigned long resultShownMs = 0;

  void onWifiSelectionComplete(bool connected);
  void sync();
  void fail(const char* text, std::string why = {});
};
