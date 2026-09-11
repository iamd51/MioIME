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

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <set>
#include <string>
#include <utility>

#include "rapidjson/document.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

namespace McBopomofo {
namespace {

constexpr uintmax_t kMaximumStoreSize = 16 * 1024 * 1024;
constexpr size_t kMaximumStringSize = 64 * 1024;
constexpr size_t kMaximumOverrides = 100000;

bool IsValidString(const rapidjson::Value& value) {
  return value.IsString() && value.GetStringLength() <= kMaximumStringSize;
}

bool IsValidCount(const rapidjson::Value& value) {
  return value.IsUint64() && value.GetUint64() > 0 &&
         value.GetUint64() <= std::numeric_limits<size_t>::max();
}

}  // namespace

UserOverrideModelStore::UserOverrideModelStore(
    std::filesystem::path path, bool enabled, std::chrono::seconds saveDelay,
    ReplaceFunction replaceFunction)
    : path_(std::move(path)),
      enabled_(enabled),
      saveDelay_(saveDelay),
      replaceFunction_(std::move(replaceFunction)) {
  if (!replaceFunction_) {
    replaceFunction_ = Replace;
  }
}

UserOverrideModelStore::LoadResult UserOverrideModelStore::load(
    UserOverrideModel& model) {
  if (!enabled_) {
    return {LoadStatus::kDisabled, 0, 0};
  }
  writeBlocked_ = false;

  std::error_code error;
  bool exists = std::filesystem::exists(path_, error);
  if (error) {
    return {LoadStatus::kCorrupt, 0, 0};
  }
  if (!exists) {
    return {LoadStatus::kNotFound, 0, 0};
  }
  uintmax_t fileSize = std::filesystem::file_size(path_, error);
  if (error || fileSize == 0 || fileSize > kMaximumStoreSize) {
    return {LoadStatus::kCorrupt, 0, 0};
  }

  std::ifstream input(path_, std::ios::binary);
  if (!input.is_open()) {
    return {LoadStatus::kCorrupt, 0, 0};
  }
  std::string json((std::istreambuf_iterator<char>(input)),
                   std::istreambuf_iterator<char>());

  rapidjson::Document document;
  document.Parse<rapidjson::kParseValidateEncodingFlag>(json.data(),
                                                         json.size());
  if (document.HasParseError() || !document.IsObject() ||
      !document.HasMember("schema_version") ||
      !document["schema_version"].IsUint()) {
    return {LoadStatus::kCorrupt, 0, 0};
  }
  if (document["schema_version"].GetUint() != kSchemaVersion) {
    writeBlocked_ = true;
    return {LoadStatus::kUnsupportedVersion, 0, 0};
  }
  if (!document.HasMember("observations") ||
      !document["observations"].IsArray()) {
    return {LoadStatus::kCorrupt, 0, 0};
  }

  UserOverrideModel::PersistedState state;
  std::set<std::string> seenKeys;
  size_t skippedRecords = 0;
  size_t totalOverrides = 0;
  for (const rapidjson::Value& item : document["observations"].GetArray()) {
    if (!item.IsObject() || !item.HasMember("key") ||
        !IsValidString(item["key"]) || !item.HasMember("total_count") ||
        !IsValidCount(item["total_count"]) ||
        !item.HasMember("overrides") || !item["overrides"].IsArray()) {
      ++skippedRecords;
      continue;
    }

    std::string key(item["key"].GetString(), item["key"].GetStringLength());
    if (!seenKeys.insert(key).second) {
      ++skippedRecords;
      continue;
    }

    UserOverrideModel::PersistedObservation observation;
    observation.key = std::move(key);
    std::set<std::string> seenCandidates;
    size_t validCount = 0;
    for (const rapidjson::Value& entry : item["overrides"].GetArray()) {
      if (totalOverrides >= kMaximumOverrides) {
        ++skippedRecords;
        continue;
      }
      if (!entry.IsObject() || !entry.HasMember("candidate") ||
          !IsValidString(entry["candidate"]) ||
          entry["candidate"].GetStringLength() == 0 ||
          !entry.HasMember("count") || !IsValidCount(entry["count"]) ||
          !entry.HasMember("timestamp") || !entry["timestamp"].IsNumber() ||
          !std::isfinite(entry["timestamp"].GetDouble()) ||
          entry["timestamp"].GetDouble() < 0 ||
          !entry.HasMember("force_high_score") ||
          !entry["force_high_score"].IsBool()) {
        ++skippedRecords;
        continue;
      }

      std::string candidate(entry["candidate"].GetString(),
                            entry["candidate"].GetStringLength());
      if (!seenCandidates.insert(candidate).second) {
        ++skippedRecords;
        continue;
      }
      size_t count = static_cast<size_t>(entry["count"].GetUint64());
      if (validCount > std::numeric_limits<size_t>::max() - count) {
        ++skippedRecords;
        continue;
      }
      validCount += count;
      observation.overrides.push_back(UserOverrideModel::PersistedOverride{
          std::move(candidate), count, entry["timestamp"].GetDouble(),
          entry["force_high_score"].GetBool()});
      ++totalOverrides;
    }

    if (observation.overrides.empty()) {
      ++skippedRecords;
      continue;
    }
    size_t storedCount =
        static_cast<size_t>(item["total_count"].GetUint64());
    observation.count = storedCount == validCount ? storedCount : validCount;
    if (storedCount != validCount) {
      ++skippedRecords;
    }
    state.push_back(std::move(observation));
  }

  if (!document["observations"].Empty() && state.empty()) {
    return {LoadStatus::kCorrupt, 0, skippedRecords};
  }

  size_t loaded = model.importState(state);
  return {LoadStatus::kLoaded, loaded, skippedRecords};
}

void UserOverrideModelStore::setEnabled(bool enabled) {
  enabled_ = enabled;
  if (!enabled_) {
    dirty_ = false;
  }
}

void UserOverrideModelStore::markDirty() {
  if (!enabled_ || writeBlocked_) {
    return;
  }
  if (!dirty_) {
    dirtySince_ = std::chrono::steady_clock::now();
    dirty_ = true;
  }
}

bool UserOverrideModelStore::saveIfNeeded(const UserOverrideModel& model,
                                          bool force) {
  if (!enabled_ || writeBlocked_ || !dirty_) {
    return false;
  }
  if (!force && std::chrono::steady_clock::now() - dirtySince_ < saveDelay_) {
    return false;
  }

  rapidjson::StringBuffer buffer;
  rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
  writer.StartObject();
  writer.Key("schema_version");
  writer.Uint(kSchemaVersion);
  writer.Key("observations");
  writer.StartArray();
  for (const auto& observation : model.exportState()) {
    writer.StartObject();
    writer.Key("key");
    writer.String(observation.key.data(),
                  static_cast<rapidjson::SizeType>(observation.key.size()));
    writer.Key("total_count");
    writer.Uint64(static_cast<uint64_t>(observation.count));
    writer.Key("overrides");
    writer.StartArray();
    for (const auto& entry : observation.overrides) {
      writer.StartObject();
      writer.Key("candidate");
      writer.String(entry.candidate.data(),
                    static_cast<rapidjson::SizeType>(entry.candidate.size()));
      writer.Key("count");
      writer.Uint64(static_cast<uint64_t>(entry.count));
      writer.Key("timestamp");
      writer.Double(entry.timestamp);
      writer.Key("force_high_score");
      writer.Bool(entry.forceHighScoreOverride);
      writer.EndObject();
    }
    writer.EndArray();
    writer.EndObject();
  }
  writer.EndArray();
  writer.EndObject();

  std::string json(buffer.GetString(), buffer.GetSize());
  if (json.size() > kMaximumStoreSize || !atomicWrite(json)) {
    return false;
  }
  dirty_ = false;
  return true;
}

bool UserOverrideModelStore::atomicWrite(const std::string& data) const {
  std::error_code error;
  std::filesystem::create_directories(path_.parent_path(), error);
  if (error) {
    return false;
  }

  std::filesystem::path temporaryPath = path_;
  temporaryPath += L".tmp";
  HANDLE file = CreateFileW(temporaryPath.c_str(), GENERIC_WRITE, 0, nullptr,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }

  bool success = true;
  size_t offset = 0;
  while (offset < data.size()) {
    DWORD chunkSize = static_cast<DWORD>(std::min<size_t>(
        data.size() - offset, std::numeric_limits<DWORD>::max()));
    DWORD bytesWritten = 0;
    if (!WriteFile(file, data.data() + offset, chunkSize, &bytesWritten,
                   nullptr) ||
        bytesWritten != chunkSize) {
      success = false;
      break;
    }
    offset += bytesWritten;
  }
  if (success && !FlushFileBuffers(file)) {
    success = false;
  }
  if (!CloseHandle(file)) {
    success = false;
  }

  if (success) {
    success = replaceFunction_(temporaryPath, path_);
  }
  if (!success) {
    DeleteFileW(temporaryPath.c_str());
  }
  return success;
}

bool UserOverrideModelStore::Replace(
    const std::filesystem::path& temporaryPath,
    const std::filesystem::path& path) {
  std::error_code error;
  if (std::filesystem::exists(path, error) && !error) {
    return ReplaceFileW(path.c_str(), temporaryPath.c_str(), nullptr,
                        REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr,
                        nullptr) != FALSE;
  }
  return MoveFileExW(temporaryPath.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) !=
         FALSE;
}

}  // namespace McBopomofo
