#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Today's priorities: a short checklist read from /.crosspoint/priorities.json.
//
// Each item has an id, a title, a note and a done flag; the list holds up to
// CAPACITY items. The phone app edits it over BLE (util/TaskSync.h) and it can
// also be edited on the SD card; on its own the device only flips `done`,
// writing the file back.
//
//   {"version":1,"items":[{"id":"a1","title":"Write report","note":"","done":false}]}
//
// A done item may also carry "doneAt" (Unix seconds, when it was checked on the device), so Web
// sync (util/WebTaskSync.h) can tell a check-off from a later edit on the phone.
class PrioritiesStore {
 public:
  static constexpr size_t CAPACITY = 40;
  static constexpr size_t MAX_ID = 64;
  static constexpr size_t MAX_TITLE = 96;
  static constexpr size_t MAX_NOTE = 120;

  struct Item {
    std::string id, title, note;
    bool done = false;
    uint32_t doneAt = 0;  // 0: unknown (clock not set) or not done
  };

  // Re-read the file; a missing or unreadable file leaves an empty list.
  void load();
  const std::vector<Item>& items() const { return list; }
  // Bumped on every successful load, parse or edit, so a screen can tell the list changed.
  uint32_t revision() const { return revisionCounter; }
  void tally(int& active, int& done) const;
  // Flip one item and persist; reverts the flip and returns false if the write fails.
  // Checking an item stamps doneAt with the current time when the clock is set.
  bool setDone(size_t index, bool done);

  // Edits made by the phone (BLE task sync). Each persists and rolls back on a failed write.
  enum class EditResult { Ok, Full, NotFound, Invalid, SaveFailed };
  // Appends a task with a fresh id ("t<n>"). Title is required; both fields are clipped.
  EditResult add(const std::string& title, const std::string& note);
  EditResult setDoneById(const std::string& id, bool done);
  EditResult removeById(const std::string& id);
  // Replaces the whole list, in the given order (the app's "Send to Device"). Items keep their
  // id when it is non-empty and unique, otherwise get a fresh "t<n>". Nothing changes unless the
  // whole list is valid: at most CAPACITY items, every title non-blank.
  EditResult replaceAll(const std::vector<Item>& items);

  // JSON round trip, split from file access so it can be tested on the host.
  bool parse(const std::string& json);
  std::string serialize() const;

 private:
  uint32_t revisionCounter = 0;
  bool save();
  int indexOfId(const std::string& id) const;
  std::vector<Item> list;
};

extern PrioritiesStore PRIORITIES_STORE;
