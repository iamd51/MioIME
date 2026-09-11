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

#ifndef SRC_USEROVERRIDEMODELSTORE_H_
#define SRC_USEROVERRIDEMODELSTORE_H_

#include <chrono>
#include <filesystem>
#include <functional>
#include <string>

#include "UserOverrideModel.h"

namespace McBopomofo {

class UserOverrideModelStore {
 public:
  static constexpr unsigned kSchemaVersion = 1;

  enum class LoadStatus {
    kLoaded,
    kNotFound,
    kDisabled,
    kCorrupt,
    kUnsupportedVersion,
  };

  struct LoadResult {
    LoadStatus status = LoadStatus::kNotFound;
    size_t loadedObservations = 0;
    size_t skippedRecords = 0;
  };

  using ReplaceFunction = std::function<bool(const std::filesystem::path&,
                                             const std::filesystem::path&)>;

  explicit UserOverrideModelStore(
      std::filesystem::path path, bool enabled = true,
      std::chrono::seconds saveDelay = std::chrono::seconds(5),
      ReplaceFunction replaceFunction = ReplaceFunction());

  LoadResult load(UserOverrideModel& model);

  void setEnabled(bool enabled);
  [[nodiscard]] bool enabled() const { return enabled_; }

  void markDirty();
  [[nodiscard]] bool dirty() const { return dirty_; }

  // Returns true only when a pending state was durably saved. A failed save
  // remains dirty so a later periodic or shutdown save can retry it.
  bool saveIfNeeded(const UserOverrideModel& model, bool force = false);

  [[nodiscard]] const std::filesystem::path& path() const { return path_; }

 private:
  bool atomicWrite(const std::string& data) const;
  static bool Replace(const std::filesystem::path& temporaryPath,
                      const std::filesystem::path& path);

  std::filesystem::path path_;
  bool enabled_ = true;
  bool writeBlocked_ = false;
  bool dirty_ = false;
  std::chrono::steady_clock::time_point dirtySince_;
  std::chrono::seconds saveDelay_;
  ReplaceFunction replaceFunction_;
};

}  // namespace McBopomofo

#endif  // SRC_USEROVERRIDEMODELSTORE_H_
