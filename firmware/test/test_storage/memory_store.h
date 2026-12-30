// KeyValueStore in memory, for host tests.
#pragma once

#include <cstdio>
#include <map>
#include <string>

#include "storage/key_value_store.h"

namespace lpu {

class MemoryStore : public KeyValueStore {
 public:
  bool getString(const char* key, char* out, size_t outSize) override {
    const auto found = values.find(key);
    if (found == values.end() || found->second.size() >= outSize) return false;
    snprintf(out, outSize, "%s", found->second.c_str());
    return true;
  }
  bool putString(const char* key, const char* value) override {
    ++writes;
    if (!works) return false;
    values[key] = value;
    return true;
  }
  bool remove(const char* key) override { return values.erase(key) > 0; }

  std::map<std::string, std::string> values;
  int writes = 0;
  bool works = true;
};

}  // namespace lpu
