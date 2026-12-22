#pragma once

// ESP.restart() with an RTC_NOINIT flag that survives the reboot, so setup()
// skips the boot splash and routes straight to a destination. Used to clear
// heap fragmentation accumulated during a wifi session.

enum class HomeMenuItem;  // activities/ActivityManager.h

void silentRestart();          // home screen, on the tab Home was showing
// Home screen on a given tab: for screens that replaced Home, so there is no tab to remember.
void silentRestartToHome(HomeMenuItem tab);
void silentRestartToReader();  // currently-open EPUB (APP_STATE.openEpubPath)

// Reboots immediately after an activity releases exclusive raw storage. The
// RTC target ensures setup() lands on Home instead of resuming a reader.
void restartToHomeAfterStorageHandoff();
