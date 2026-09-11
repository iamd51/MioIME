// Copyright (c) 2026 and onwards The McBopomofo Authors.
//
// Permission is hereby granted, free of charge, to any person
// obtaining a copy of this software and associated documentation
// files (the "Software"), to deal in the Software without
// restriction, including without limitation the rights to use,
// copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following
// conditions:
//
// The above copyright notice and this permission notice shall be
// included in all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
// EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
// OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
// NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
// HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
// WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
// FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
// OTHER DEALINGS IN THE SOFTWARE.

#include "UserOverrideModelStore.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "gtest/gtest.h"

namespace McBopomofo {
namespace {

constexpr double kFakeNow = 1657772432;
constexpr double kHalfLife = 5400.0;

class UserOverrideModelStoreTest : public ::testing::Test {
 protected:
  void SetUp() override {
    static std::atomic<unsigned> sequence = 0;
    directory_ = std::filesystem::temp_directory_path() /
                 ("MioIME-UserOverrideModelStoreTest-" +
                  std::to_string(++sequence));
    std::filesystem::create_directories(directory_);
    path_ = directory_ / "user-overrides.json";
  }

  void TearDown() override {
    std::error_code error;
    std::filesystem::remove_all(directory_, error);
  }

  void Write(const std::string& contents) const {
    std::ofstream output(path_, std::ios::binary | std::ios::trunc);
    output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
  }

  [[nodiscard]] std::string Read() const {
    std::ifstream input(path_, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input),
                       std::istreambuf_iterator<char>());
  }

  void Save(UserOverrideModel& model) const {
    UserOverrideModelStore store(path_);
    store.markDirty();
    ASSERT_TRUE(store.saveIfNeeded(model, true));
  }

  std::filesystem::path directory_;
  std::filesystem::path path_;
};

TEST_F(UserOverrideModelStoreTest, ObserveSaveLoadSuggest) {
  UserOverrideModel first(500, kHalfLife);
  first.observe("context", "候選", kFakeNow, true);
  Save(first);

  UserOverrideModel second(500, kHalfLife);
  UserOverrideModelStore store(path_);
  auto result = store.load(second);
  EXPECT_EQ(result.status, UserOverrideModelStore::LoadStatus::kLoaded);
  EXPECT_EQ(result.loadedObservations, 1u);
  auto suggestion = second.suggest("context", kFakeNow + 1);
  EXPECT_EQ(suggestion.candidate, "候選");
  EXPECT_TRUE(suggestion.forceHighScoreOverride);
}

TEST_F(UserOverrideModelStoreTest, DoesNotApplyToDifferentContext) {
  UserOverrideModel first(500, kHalfLife);
  first.observe("previous-a-head", "甲", kFakeNow);
  Save(first);

  UserOverrideModel second(500, kHalfLife);
  UserOverrideModelStore(path_).load(second);
  EXPECT_TRUE(second.suggest("previous-b-head", kFakeNow).empty());
  EXPECT_EQ(second.suggest("previous-a-head", kFakeNow).candidate, "甲");
}

TEST_F(UserOverrideModelStoreTest, DecayContinuesAcrossRestart) {
  UserOverrideModel first(500, kHalfLife);
  first.observe("key", "value", kFakeNow);
  Save(first);

  UserOverrideModel second(500, kHalfLife);
  UserOverrideModelStore(path_).load(second);
  EXPECT_EQ(second.suggest("key", kFakeNow + kHalfLife * 20).candidate,
            "value");
  EXPECT_TRUE(
      second.suggest("key", kFakeNow + kHalfLife * 21).empty());
}

TEST_F(UserOverrideModelStoreTest, ExpiredEntryDoesNotBecomeFreshOnLoad) {
  UserOverrideModel first(500, kHalfLife);
  first.observe("expired", "old", kFakeNow);
  Save(first);

  UserOverrideModel second(500, kHalfLife);
  UserOverrideModelStore(path_).load(second);
  EXPECT_TRUE(
      second.suggest("expired", kFakeNow + kHalfLife * 100).empty());
}

TEST_F(UserOverrideModelStoreTest, RestoreHonorsCapacityAndLruOrder) {
  UserOverrideModel first(3, kHalfLife);
  first.observe("a", "A", kFakeNow);
  first.observe("b", "B", kFakeNow + 1);
  first.observe("c", "C", kFakeNow + 2);
  Save(first);

  UserOverrideModel second(2, kHalfLife);
  auto result = UserOverrideModelStore(path_).load(second);
  EXPECT_EQ(result.loadedObservations, 2u);
  EXPECT_TRUE(second.suggest("a", kFakeNow + 3).empty());
  EXPECT_EQ(second.suggest("b", kFakeNow + 3).candidate, "B");
  EXPECT_EQ(second.suggest("c", kFakeNow + 3).candidate, "C");

  second.observe("d", "D", kFakeNow + 4);
  EXPECT_TRUE(second.suggest("b", kFakeNow + 4).empty());
  EXPECT_EQ(second.suggest("c", kFakeNow + 4).candidate, "C");
}

TEST_F(UserOverrideModelStoreTest, EmptyStoreLoadsSuccessfully) {
  UserOverrideModel empty(500, kHalfLife);
  Save(empty);

  UserOverrideModel restored(500, kHalfLife);
  auto result = UserOverrideModelStore(path_).load(restored);
  EXPECT_EQ(result.status, UserOverrideModelStore::LoadStatus::kLoaded);
  EXPECT_EQ(result.loadedObservations, 0u);
}

TEST_F(UserOverrideModelStoreTest, CorruptStoreIsIgnored) {
  Write("{not-json");
  UserOverrideModel model(500, kHalfLife);
  model.observe("runtime", "safe", kFakeNow);

  auto result = UserOverrideModelStore(path_).load(model);
  EXPECT_EQ(result.status, UserOverrideModelStore::LoadStatus::kCorrupt);
  EXPECT_EQ(model.suggest("runtime", kFakeNow).candidate, "safe");
}

TEST_F(UserOverrideModelStoreTest, PartiallyInvalidRecordsAreSkipped) {
  Write(R"json({"schema_version":1,"observations":[
    {"key":"valid","total_count":1,"overrides":[
      {"candidate":"好","count":1,"timestamp":1657772432,"force_high_score":false}]},
    {"key":42,"total_count":1,"overrides":[]},
    {"key":"partially-valid","total_count":2,"overrides":[
      {"candidate":"可","count":1,"timestamp":1657772432,"force_high_score":true},
      {"candidate":"bad","count":1,"timestamp":"invalid","force_high_score":false}]}
  ]})json");

  UserOverrideModel model(500, kHalfLife);
  auto result = UserOverrideModelStore(path_).load(model);
  EXPECT_EQ(result.status, UserOverrideModelStore::LoadStatus::kLoaded);
  EXPECT_EQ(result.loadedObservations, 2u);
  EXPECT_GE(result.skippedRecords, 2u);
  EXPECT_EQ(model.suggest("valid", kFakeNow).candidate, "好");
  auto partial = model.suggest("partially-valid", kFakeNow);
  EXPECT_EQ(partial.candidate, "可");
  EXPECT_TRUE(partial.forceHighScoreOverride);
}

TEST_F(UserOverrideModelStoreTest, FutureSchemaVersionIsIgnored) {
  Write(R"json({"schema_version":999,"observations":[]})json");
  std::string futureStore = Read();
  UserOverrideModel model(500, kHalfLife);
  model.observe("runtime", "safe", kFakeNow);

  UserOverrideModelStore store(path_);
  auto result = store.load(model);
  EXPECT_EQ(result.status,
            UserOverrideModelStore::LoadStatus::kUnsupportedVersion);
  EXPECT_EQ(model.suggest("runtime", kFakeNow).candidate, "safe");

  model.observe("new-runtime", "new", kFakeNow + 1);
  store.markDirty();
  EXPECT_FALSE(store.dirty());
  EXPECT_FALSE(store.saveIfNeeded(model, true));
  EXPECT_EQ(Read(), futureStore);
}

TEST_F(UserOverrideModelStoreTest, UnicodeRoundTripsLosslessly) {
  UserOverrideModel first(500, kHalfLife);
  first.observe("注音-前文", "繁體中文", kFakeNow);
  first.observe("emoji-context", "字🙂詞", kFakeNow + 1);
  first.observe("punctuation-context", "「Mio，IME！」", kFakeNow + 2);
  Save(first);

  UserOverrideModel second(500, kHalfLife);
  UserOverrideModelStore(path_).load(second);
  EXPECT_EQ(second.suggest("注音-前文", kFakeNow + 3).candidate,
            "繁體中文");
  EXPECT_EQ(second.suggest("emoji-context", kFakeNow + 3).candidate,
            "字🙂詞");
  EXPECT_EQ(second.suggest("punctuation-context", kFakeNow + 3).candidate,
            "「Mio，IME！」");
}

TEST_F(UserOverrideModelStoreTest, DisabledStoreNeitherLoadsNorWrites) {
  UserOverrideModel persisted(500, kHalfLife);
  persisted.observe("persisted", "old", kFakeNow);
  Save(persisted);
  std::string original = Read();

  UserOverrideModel runtime(500, kHalfLife);
  runtime.observe("runtime", "short-term", kFakeNow);
  UserOverrideModelStore disabled(path_, false);
  runtime.setOnChange([&disabled]() { disabled.markDirty(); });
  auto result = disabled.load(runtime);
  EXPECT_EQ(result.status, UserOverrideModelStore::LoadStatus::kDisabled);
  EXPECT_TRUE(runtime.suggest("persisted", kFakeNow).empty());
  EXPECT_EQ(runtime.suggest("runtime", kFakeNow).candidate, "short-term");

  runtime.observe("new-runtime", "new", kFakeNow + 1);
  EXPECT_FALSE(disabled.dirty());
  EXPECT_FALSE(disabled.saveIfNeeded(runtime, true));
  EXPECT_EQ(Read(), original);
}

TEST_F(UserOverrideModelStoreTest, ReloadPreservesSuggestionSemantics) {
  UserOverrideModel first(500, kHalfLife);
  for (int i = 0; i < 5; ++i) {
    first.observe("key", "older", kFakeNow + kHalfLife * i, false);
  }
  first.observe("key", "newer", kFakeNow + kHalfLife * 5, true);
  first.observe("key", "newer", kFakeNow + kHalfLife * 5.25, true);
  Save(first);

  UserOverrideModel second(500, kHalfLife);
  UserOverrideModelStore(path_).load(second);
  for (double generation : {7.0, 20.0, 22.0, 26.0}) {
    auto before = first.suggest("key", kFakeNow + kHalfLife * generation);
    auto after = second.suggest("key", kFakeNow + kHalfLife * generation);
    EXPECT_EQ(after.candidate, before.candidate);
    EXPECT_EQ(after.forceHighScoreOverride, before.forceHighScoreOverride);
  }
}

TEST_F(UserOverrideModelStoreTest, AtomicSaveFailurePreservesPreviousStore) {
  UserOverrideModel originalModel(500, kHalfLife);
  originalModel.observe("old-key", "old-value", kFakeNow);
  Save(originalModel);
  std::string originalFile = Read();

  UserOverrideModel changedModel(500, kHalfLife);
  changedModel.observe("new-key", "new-value", kFakeNow + 1);
  UserOverrideModelStore failingStore(
      path_, true, std::chrono::seconds(0),
      [](const std::filesystem::path&, const std::filesystem::path&) {
        return false;
      });
  failingStore.markDirty();
  EXPECT_FALSE(failingStore.saveIfNeeded(changedModel, true));
  EXPECT_TRUE(failingStore.dirty());
  EXPECT_EQ(Read(), originalFile);
  EXPECT_FALSE(std::filesystem::exists(path_.wstring() + L".tmp"));

  UserOverrideModel restored(500, kHalfLife);
  EXPECT_EQ(UserOverrideModelStore(path_).load(restored).status,
            UserOverrideModelStore::LoadStatus::kLoaded);
  EXPECT_EQ(restored.suggest("old-key", kFakeNow + 2).candidate,
            "old-value");
  EXPECT_TRUE(restored.suggest("new-key", kFakeNow + 2).empty());
}

}  // namespace
}  // namespace McBopomofo
