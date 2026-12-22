#include <HalStorage.h>
#include <gtest/gtest.h>

#include "PrioritiesStore.h"
#include "WebTaskSync.h"

using namespace webtasks;

namespace {
PrioritiesStore::Item item(const std::string& id, bool done, uint32_t doneAt = 0) {
  PrioritiesStore::Item it;
  it.id = id;
  it.title = "T";
  it.done = done;
  it.doneAt = doneAt;
  return it;
}

Config config() {
  Config c;
  c.url = "https://script.google.com/macros/s/ABC/exec";
  c.key = "k&y";
  c.list = "X4 list";
  return c;
}
}  // namespace

TEST(WebTaskSync, ParsesConfigAndRejectsUnsafeOnes) {
  Config c;
  ASSERT_TRUE(parseConfig(R"({"url":"https://script.google.com/macros/s/A/exec","key":"s","list":"X4"})", c));
  EXPECT_EQ(c.key, "s");
  EXPECT_EQ(c.list, "X4");
  EXPECT_TRUE(parseConfig(R"({"url":"https://x/exec","key":"s"})", c));
  EXPECT_TRUE(c.list.empty());
  EXPECT_FALSE(parseConfig(R"({"url":"http://x/exec","key":"s"})", c));     // not https
  EXPECT_FALSE(parseConfig(R"({"url":"https://x/exec"})", c));              // no key
  EXPECT_FALSE(parseConfig(R"({"url":"https://x/exec?a=1","key":"s"})", c));  // query would clash
  EXPECT_FALSE(parseConfig("nope", c));
}

TEST(WebTaskSync, PendingCheckOffsAreDoneGoogleTasksOnly) {
  const std::vector<PrioritiesStore::Item> items = {
      item("g:abc", true, 100), item("g:open", false), item("t1", true, 50), item("g:noTime", true, 0),
      item("g:bad.id", true, 70)};
  const auto pending = pendingCheckOffs(items, 999);
  ASSERT_EQ(pending.size(), 2u);
  EXPECT_EQ(pending[0].id, "abc");
  EXPECT_EQ(pending[0].at, 100u);
  EXPECT_EQ(pending[1].id, "noTime");
  EXPECT_EQ(pending[1].at, 999u);  // unknown check time: the last sync
}

TEST(WebTaskSync, BuildsEncodedUrl) {
  size_t next = 0;
  EXPECT_EQ(buildUrl(config(), {}, 0, next), "https://script.google.com/macros/s/ABC/exec?key=k%26y&list=X4%20list");
  EXPECT_EQ(next, 0u);
  const std::vector<CheckOff> checks = {{"a1", 10}, {"b-2", 20}};
  EXPECT_EQ(buildUrl(config(), checks, 0, next),
            "https://script.google.com/macros/s/ABC/exec?key=k%26y&list=X4%20list&done=a1.10,b-2.20");
  EXPECT_EQ(next, 2u);
  Config noList = config();
  noList.list.clear();
  EXPECT_EQ(buildUrl(noList, {}, 0, next), "https://script.google.com/macros/s/ABC/exec?key=k%26y");
  EXPECT_EQ(percentEncode("é"), "%C3%A9");
}

TEST(WebTaskSync, SplitsCheckOffsAcrossRequests) {
  std::vector<CheckOff> checks;
  for (int i = 0; i < 80; ++i) checks.push_back({std::string(30, 'a' + (i % 26)), 1765800000u});
  size_t begin = 0;
  size_t requests = 0;
  size_t sent = 0;
  while (begin < checks.size()) {
    size_t next = begin;
    const std::string url = buildUrl(config(), checks, begin, next);
    EXPECT_LE(url.size(), MAX_URL);
    ASSERT_GT(next, begin);
    sent += next - begin;
    begin = next;
    ++requests;
  }
  EXPECT_EQ(sent, checks.size());
  EXPECT_GT(requests, 1u);
}

TEST(WebTaskSync, ParsesReplyIntoPrefixedItems) {
  Reply reply;
  ASSERT_EQ(parseReply(R"({"ok":true,"now":1765800000,"applied":2,"skipped":1,"items":[
    {"id":"abc","title":"Buy milk","notes":"2 l"},
    {"id":"blank","title":"   "},
    {"id":"bad id","title":"Spaces in id"},
    {"id":"x_9","title":"- Subtask"}]})",
                       reply),
            ReplyStatus::Ok);
  EXPECT_EQ(reply.now, 1765800000u);
  EXPECT_EQ(reply.applied, 2);
  EXPECT_EQ(reply.skipped, 1);
  ASSERT_EQ(reply.items.size(), 2u);
  EXPECT_EQ(reply.items[0].id, "g:abc");
  EXPECT_EQ(reply.items[0].note, "2 l");
  EXPECT_FALSE(reply.items[0].done);
  EXPECT_EQ(reply.items[1].id, "g:x_9");

  // The reply is accepted by the store as-is.
  PrioritiesStore store;
  EXPECT_EQ(store.replaceAll(reply.items), PrioritiesStore::EditResult::Ok);
  EXPECT_EQ(store.items()[0].id, "g:abc");
}

TEST(WebTaskSync, ReportsScriptErrorsAndForeignPages) {
  Reply reply;
  EXPECT_EQ(parseReply(R"({"ok":false,"error":"Wrong key"})", reply), ReplyStatus::ScriptError);
  EXPECT_EQ(reply.error, "Wrong key");
  EXPECT_EQ(parseReply("<!DOCTYPE html><html>Sign in</html>", reply), ReplyStatus::NotJson);
  EXPECT_EQ(parseReply(R"({"ok":true})", reply), ReplyStatus::NotJson);
}

TEST(WebTaskSync, CapsItemsAtStoreCapacity) {
  std::string json = R"({"ok":true,"items":[)";
  for (int i = 0; i < 50; ++i) json += std::string(i ? "," : "") + R"({"id":"i)" + std::to_string(i) + R"(","title":"T"})";
  json += "]}";
  Reply reply;
  ASSERT_EQ(parseReply(json, reply), ReplyStatus::Ok);
  EXPECT_EQ(reply.items.size(), PrioritiesStore::CAPACITY);
}

TEST(WebTaskSync, PrintablePrefixIsShortAscii) {
  EXPECT_EQ(printablePrefix("<!DOCTYPE html>\n\n  <html lang=\"en\">", 20), "<!DOCTYPE html> <htm");
  EXPECT_EQ(printablePrefix("\xC3\xA9t\xC3\xA9", 10), "t");
  EXPECT_EQ(printablePrefix("", 10), "");
}
